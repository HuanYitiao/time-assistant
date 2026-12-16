#include "voice_controller.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "audio_features.h"
#include "audio_pipeline.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "voice_inference.h"

#if defined(VOICE_HAS_COMMAND_MODEL)
#include "command_action_map.h"
#endif

#define WAKE_CONFIDENCE_THRESHOLD 0.85f
#define COMMAND_CONFIDENCE_THRESHOLD 0.70f

/* Audio is captured by a dedicated task into a ring buffer, so the microphone is always
 * drained (no dropped buffers, no gaps in the audio) however long inference takes.
 * The recognizer takes the most recent 1 s window every HOP_SAMPLES of new audio; if
 * inference is slower than the hop it simply skips ahead, but each window it analyses is
 * contiguous audio. */
#define HOP_SAMPLES (VOICE_CLIP_SAMPLES / 2)
#define CAPTURE_CHUNK_SAMPLES 1600            /* 100 ms */
#define RING_SAMPLES (VOICE_CLIP_SAMPLES * 2) /* must be a multiple of the chunk */
#define WAKE_REQUIRED_HITS 2                  /* consecutive windows above threshold */
#define COMMAND_TIMEOUT_HOPS 6                /* listen ~3 s after the wake phrase */
#define VOICE_LOG_PREDICTIONS 1               /* log every window: class, confidence, peak, time */

_Static_assert(RING_SAMPLES % CAPTURE_CHUNK_SAMPLES == 0, "ring must hold whole chunks");

static const char            *TAG = "voice_controller";
static bool                   s_initialized;
static voice_action_handler_t s_action_handler;
static void                  *s_action_context;

static int16_t           s_ring[RING_SAMPLES];
static volatile uint32_t s_total_written; /* absolute sample count, written under s_ring_lock */
static SemaphoreHandle_t s_ring_lock;
static bool              s_running;

esp_err_t voice_controller_set_action_handler(voice_action_handler_t handler, void *context)
{
    if (s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (!handler)
    {
        return ESP_ERR_INVALID_ARG;
    }
    s_action_handler = handler;
    s_action_context = context;
    return ESP_OK;
}

esp_err_t voice_controller_init(void)
{
    if (s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = audio_pipeline_init();
    if (err != ESP_OK)
    {
        return err;
    }
    err = voice_inference_init();
    if (err != ESP_OK)
    {
        return err;
    }
    s_initialized = true;
    return ESP_OK;
}

static voice_action_t action_for_command(int class_index)
{
#if defined(VOICE_HAS_COMMAND_MODEL)
    if (class_index >= 0 && (size_t)class_index < g_voice_command_action_count)
    {
        return g_voice_command_actions[class_index];
    }
#else
    (void)class_index;
#endif
    return ACTION_NONE;
}

static void capture_task(void *arg)
{
    (void)arg;
    static int16_t chunk[CAPTURE_CHUNK_SAMPLES];
    for (;;)
    {
        if (audio_pipeline_read(chunk, CAPTURE_CHUNK_SAMPLES) != ESP_OK)
        {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        xSemaphoreTake(s_ring_lock, portMAX_DELAY);
        const uint32_t position = s_total_written % RING_SAMPLES;
        memcpy(&s_ring[position], chunk, sizeof(chunk));
        s_total_written += CAPTURE_CHUNK_SAMPLES;
        xSemaphoreGive(s_ring_lock);
    }
}

/* Copies the newest VOICE_CLIP_SAMPLES samples into out and returns the absolute index
 * just past the last copied sample. Samples older than mask_before are replaced by
 * silence, which hides the wake phrase itself from the command model. */
static uint32_t copy_latest_window(int16_t *out, uint32_t mask_before)
{
    xSemaphoreTake(s_ring_lock, portMAX_DELAY);
    const uint32_t end = s_total_written;
    const uint32_t start = end - VOICE_CLIP_SAMPLES;
    const size_t   position = start % RING_SAMPLES;
    const size_t   first =
        RING_SAMPLES - position < VOICE_CLIP_SAMPLES ? RING_SAMPLES - position : VOICE_CLIP_SAMPLES;
    memcpy(out, &s_ring[position], first * sizeof(int16_t));
    memcpy(out + first, s_ring, (VOICE_CLIP_SAMPLES - first) * sizeof(int16_t));
    xSemaphoreGive(s_ring_lock);

    if ((int32_t)(mask_before - start) > 0)
    {
        size_t masked = (size_t)(mask_before - start);
        if (masked > VOICE_CLIP_SAMPLES)
        {
            masked = VOICE_CLIP_SAMPLES;
        }
        memset(out, 0, masked * sizeof(int16_t));
    }
    return end;
}

static uint32_t samples_written(void)
{
    xSemaphoreTake(s_ring_lock, portMAX_DELAY);
    const uint32_t written = s_total_written;
    xSemaphoreGive(s_ring_lock);
    return written;
}

void voice_controller_run(void)
{
    if (!s_initialized || s_running)
    {
        ESP_LOGE(TAG, "Initialize voice_controller (once) before running it");
        return;
    }
    s_running = true;

    s_ring_lock = xSemaphoreCreateMutex();
    if (!s_ring_lock || xTaskCreate(capture_task, "voice_capture", 4096, NULL, 6, NULL) != pdPASS)
    {
        ESP_LOGE(TAG, "Could not start the audio capture task");
        s_running = false;
        return;
    }

    static int16_t pcm[VOICE_CLIP_SAMPLES];
    voice_state_t  state = VOICE_STATE_STANDBY;
    int            wake_hits = 0;
    int            command_hops_left = 0;
    uint32_t       last_end = 0;
    uint32_t       mask_before = 0;

    for (;;)
    {
        const uint32_t written = samples_written();
        if (written < VOICE_CLIP_SAMPLES || (uint32_t)(written - last_end) < HOP_SAMPLES)
        {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        last_end = copy_latest_window(pcm, state == VOICE_STATE_COMMAND ? mask_before : 0);

        voice_prediction_t prediction = {0};
        voice_model_kind_t model =
            state == VOICE_STATE_STANDBY ? VOICE_MODEL_WAKE : VOICE_MODEL_COMMAND;
        const int64_t inference_start_us = esp_timer_get_time();
        esp_err_t     err = voice_inference_run(model, pcm, VOICE_CLIP_SAMPLES, &prediction);
        const int64_t inference_ms = (esp_timer_get_time() - inference_start_us) / 1000;
        if (err != ESP_OK)
        {
            ESP_LOGE(TAG, "Voice inference failed: %s", esp_err_to_name(err));
            state = VOICE_STATE_STANDBY;
            wake_hits = 0;
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

#if VOICE_LOG_PREDICTIONS
        int peak = 0;
        for (int i = 0; i < VOICE_CLIP_SAMPLES; i++)
        {
            const int value = pcm[i] < 0 ? -pcm[i] : pcm[i];
            if (value > peak)
            {
                peak = value;
            }
        }
        ESP_LOGI(TAG, "%s class=%d conf=%.2f peak=%d infer=%lld ms",
                 state == VOICE_STATE_STANDBY ? "wake" : "cmd", prediction.class_index,
                 prediction.confidence, peak, (long long)inference_ms);
#endif

        if (state == VOICE_STATE_STANDBY)
        {
            if (prediction.class_index == 0 && prediction.confidence >= WAKE_CONFIDENCE_THRESHOLD)
            {
                wake_hits++;
            }
            else
            {
                wake_hits = 0;
            }
            if (wake_hits >= WAKE_REQUIRED_HITS)
            {
                ESP_LOGI(TAG, "Wake phrase detected (%.2f)", prediction.confidence);
                wake_hits = 0;
                state = VOICE_STATE_COMMAND;
                command_hops_left = COMMAND_TIMEOUT_HOPS;
                mask_before = last_end; /* hide the audio that contained the wake phrase */
            }
        }
        else
        {
            voice_action_t action = ACTION_NONE;
            if (prediction.confidence >= COMMAND_CONFIDENCE_THRESHOLD)
            {
                action = action_for_command(prediction.class_index);
            }
            if (action != ACTION_NONE)
            {
                ESP_LOGI(TAG, "Command class %d -> action %d (%.2f)", prediction.class_index,
                         (int)action, prediction.confidence);
                if (!s_action_handler)
                {
                    ESP_LOGE(TAG, "No downstream action handler is registered");
                }
                else if ((err = s_action_handler(action, s_action_context)) != ESP_OK)
                {
                    ESP_LOGE(TAG, "Action %d dispatch failed: %s", (int)action,
                             esp_err_to_name(err));
                }
                state = VOICE_STATE_STANDBY;
            }
            else if (--command_hops_left <= 0)
            {
                ESP_LOGI(TAG, "No command heard, back to standby");
                state = VOICE_STATE_STANDBY;
            }
        }
    }
}
