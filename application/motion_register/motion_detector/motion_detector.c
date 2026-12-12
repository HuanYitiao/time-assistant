#include "motion_detector.h"

#include <stdbool.h>
#include <time.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "motion_events.h"
#include "register.h"
#include "time_service.h"

#define MOTION_DETECTOR_QUEUE_LENGTH 16
#define MOTION_DETECTOR_TASK_STACK_BYTES (6 * 1024)
#define MOTION_DETECTOR_CHECK_INTERVAL_MS (60 * 1000)
#define UNSYNCED_LOG_INTERVAL_US (60LL * 1000000)

static const char *TAG = "motion_detector";

static QueueHandle_t s_event_queue;
static TaskHandle_t  s_detector_task;
static int64_t       s_last_unsynced_log_us;
static int64_t       s_last_holdover_log_us;

typedef struct
{
    bool active;
} motion_event_t;

static void log_unsynchronized_event(void)
{
    int64_t now_us = esp_timer_get_time();
    if (now_us - s_last_unsynced_log_us >= UNSYNCED_LOG_INTERVAL_US)
    {
        ESP_LOGW(TAG, "Motion event ignored until network time is synchronized");
        s_last_unsynced_log_us = now_us;
    }
}

static void process_motion_event(void)
{
    time_t               utc_time;
    time_service_state_t state;
    esp_err_t            err = time_service_get_utc(&utc_time, &state);
    if (err != ESP_OK)
    {
        ESP_LOGI(TAG, "Motion detected (local time unavailable)");
        if (state == TIME_SERVICE_UNSYNCED)
        {
            log_unsynchronized_event();
        }
        else
        {
            ESP_LOGE(TAG, "Could not read system UTC: %s", esp_err_to_name(err));
        }
        return;
    }

    struct tm local_time;
    char      detected_at[32];
    if (localtime_r(&utc_time, &local_time) != NULL
        && strftime(detected_at, sizeof(detected_at), "%Y-%m-%d %H:%M:%S %Z", &local_time) > 0)
    {
        ESP_LOGI(TAG, "Motion detected at %s", detected_at);
    }
    else
    {
        ESP_LOGI(TAG, "Motion detected (local time unavailable)");
    }

    if (state == TIME_SERVICE_HOLDOVER)
    {
        int64_t now_us = esp_timer_get_time();
        if (now_us - s_last_holdover_log_us >= 60LL * 60 * 1000000)
        {
            ESP_LOGW(TAG, "Recording motion using holdover system time");
            s_last_holdover_log_us = now_us;
        }
    }

    err = motion_register_record_motion(utc_time);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Could not register motion: %s", esp_err_to_name(err));
    }
}

static void motion_event_handler(void *handler_arg, esp_event_base_t event_base, int32_t event_id,
                                 void *event_data)
{
    (void)handler_arg;
    if (event_base != TA_MOTION_EVENTS || event_id != TA_MOTION_EVENT_STATE_CHANGED
        || event_data == NULL)
    {
        return;
    }

    const ta_motion_state_event_t *event = event_data;
    if (!event->active)
    {
        return;
    }

    const motion_event_t queued_event = {.active = true};
    if (xQueueSend(s_event_queue, &queued_event, 0) != pdTRUE)
    {
        ESP_LOGE(TAG, "Motion detector queue full; event dropped");
    }
}

static void motion_detector_task(void *arg)
{
    (void)arg;
    motion_event_t event;

    while (true)
    {
        if (xQueueReceive(s_event_queue, &event,
                          pdMS_TO_TICKS(MOTION_DETECTOR_CHECK_INTERVAL_MS))
            == pdTRUE
            && event.active)
        {
            process_motion_event();
        }

        time_t               utc_time;
        time_service_state_t state;
        esp_err_t            err = time_service_get_utc(&utc_time, &state);
        if (err == ESP_OK)
        {
            err = motion_register_refresh_day(utc_time);
            if (err != ESP_OK)
            {
                ESP_LOGE(TAG, "Daily motion register update failed: %s", esp_err_to_name(err));
            }
        }
        else if (state != TIME_SERVICE_UNSYNCED)
        {
            ESP_LOGE(TAG, "Could not read system UTC: %s", esp_err_to_name(err));
        }
    }
}

esp_err_t motion_detector_start(void)
{
    if (s_event_queue != NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }

    s_event_queue = xQueueCreate(MOTION_DETECTOR_QUEUE_LENGTH, sizeof(motion_event_t));
    if (s_event_queue == NULL)
    {
        return ESP_ERR_NO_MEM;
    }

    if (xTaskCreate(motion_detector_task, "motion_detector", MOTION_DETECTOR_TASK_STACK_BYTES,
                    NULL, 5, &s_detector_task)
        != pdPASS)
    {
        vQueueDelete(s_event_queue);
        s_event_queue = NULL;
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = motion_events_subscribe(motion_event_handler, NULL);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Could not subscribe to motion events: %s", esp_err_to_name(err));
        vTaskDelete(s_detector_task);
        s_detector_task = NULL;
        vQueueDelete(s_event_queue);
        s_event_queue = NULL;
        return err;
    }

    s_last_unsynced_log_us = -UNSYNCED_LOG_INTERVAL_US;
    s_last_holdover_log_us = -60LL * 60 * 1000000;
    ESP_LOGI(TAG, "Motion detector subscriber ready");
    return ESP_OK;
}
