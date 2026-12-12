#include "application.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "file_system.h"
#include "motion_events.h"
#include "motion_register.h"
#include "nvs_flash.h"
#include "pins.h"
#include "sr602.h"
#include "time_service.h"

static const char *TAG = "application";

static esp_err_t initialize_nvs(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_LOGW(TAG, "Erasing incompatible NVS contents");
        err = nvs_flash_erase();
        if (err != ESP_OK)
        {
            return err;
        }
        err = nvs_flash_init();
    }
    return err;
}

esp_err_t application_start(void)
{
    esp_err_t err = initialize_nvs();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "NVS initialization failed: %s", esp_err_to_name(err));
        return err;
    }

    err = file_system_init();
    if (err != ESP_OK)
    {
        return err;
    }

    err = motion_events_init();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Motion event dispatcher initialization failed: %s", esp_err_to_name(err));
        return err;
    }

    err = time_service_init();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Time service initialization failed: %s", esp_err_to_name(err));
        return err;
    }

    err = motion_register_start();
    if (err != ESP_OK)
    {
        return err;
    }

    err = time_service_start();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Time service could not start: %s", esp_err_to_name(err));
        return err;
    }

    err = sr602_init(PIN_PIR_OUT);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "SR602 initialization failed: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "SR602 warming up before event capture");
    vTaskDelay(pdMS_TO_TICKS(SR602_WARMUP_MS));

    err = sr602_event_start(PIN_PIR_OUT);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "SR602 event source failed to start: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "Application services started");
    return ESP_OK;
}
