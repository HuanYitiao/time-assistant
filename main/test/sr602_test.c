#include "sr602_test.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_event.h"
#include "pins.h"
#include "motion_events.h"
#include "sr602.h"

static const char *TAG = "sr602_test";

static void motion_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id,
                                 void *event_data)
{
    (void)arg;
    if (event_base != TA_MOTION_EVENTS || event_id != TA_MOTION_EVENT_STATE_CHANGED
        || event_data == NULL)
    {
        return;
    }

    const ta_motion_state_event_t *event = event_data;
    ESP_LOGI(TAG, "%s%s", event->active ? "Motion detected" : "No motion",
             event->initial ? " (initial state)" : "");
}

void sr602_test_run(void)
{
    ESP_ERROR_CHECK(motion_events_init());
    ESP_ERROR_CHECK(motion_events_subscribe(motion_event_handler, NULL));
    ESP_ERROR_CHECK(sr602_init(PIN_PIR_OUT));

    ESP_LOGI(TAG, "SR602 on GPIO%d, warming up...", PIN_PIR_OUT);
    vTaskDelay(pdMS_TO_TICKS(SR602_WARMUP_MS));
    ESP_LOGI(TAG, "Ready");

    ESP_ERROR_CHECK(sr602_event_start(PIN_PIR_OUT));
    while (true)
    {
        vTaskDelay(portMAX_DELAY);
    }
}
