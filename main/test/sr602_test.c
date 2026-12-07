#include "sr602_test.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "pins.h"
#include "sr602.h"

#define POLL_INTERVAL_MS 100

static const char *TAG = "sr602_test";

void sr602_test_run(void)
{
    ESP_ERROR_CHECK(sr602_init(PIN_PIR_OUT));

    ESP_LOGI(TAG, "SR602 on GPIO%d, warming up...", PIN_PIR_OUT);
    vTaskDelay(pdMS_TO_TICKS(SR602_WARMUP_MS));
    ESP_LOGI(TAG, "Ready");

    bool was_motion = false;
    while (true)
    {
        bool motion = sr602_motion_detected(PIN_PIR_OUT);
        if (motion != was_motion)
        {
            ESP_LOGI(TAG, "%s", motion ? "Motion detected" : "No motion");
            was_motion = motion;
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_INTERVAL_MS));
    }
}
