#include "audio_pipeline.h"

#include <stdbool.h>

#include "esp_log.h"
#include "inmp441.h"
#include "pins.h"

#define READ_TIMEOUT_MS 1000

static const char *TAG = "voice_audio";
static bool        s_initialized;
static uint32_t    s_reported_dropped_buffers;

esp_err_t audio_pipeline_init(void)
{
    if (s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    const inmp441_config_t config = {
        .sck = PIN_MIC_SCK,
        .ws = PIN_MIC_WS,
        .sd = PIN_MIC_SD,
    };
    esp_err_t err = inmp441_init(&config);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "INMP441 initialization failed: %s", esp_err_to_name(err));
        return err;
    }

    err = inmp441_start();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "INMP441 start failed: %s", esp_err_to_name(err));
        return err;
    }
    s_initialized = true;
    return ESP_OK;
}

esp_err_t audio_pipeline_read(int16_t *pcm_out, size_t sample_count)
{
    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (!pcm_out || sample_count == 0)
    {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = inmp441_read(pcm_out, sample_count, READ_TIMEOUT_MS);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "INMP441 read failed: %s", esp_err_to_name(err));
        return err;
    }

    uint32_t dropped_buffers = inmp441_dropped_buffers();
    if (dropped_buffers != s_reported_dropped_buffers)
    {
        ESP_LOGW(TAG, "Microphone dropped %u audio buffers",
                 (unsigned)(dropped_buffers - s_reported_dropped_buffers));
        s_reported_dropped_buffers = dropped_buffers;
    }
    return ESP_OK;
}
