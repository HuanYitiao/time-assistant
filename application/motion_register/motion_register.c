#include "motion_register.h"

#include <stdlib.h>
#include <time.h>

#include "esp_log.h"
#include "motion_detector.h"
#include "register.h"

#define TA_TIMEZONE "CET-1CEST,M3.5.0,M10.5.0/3"

static const char *TAG = "motion_register";
static bool        s_started;

esp_err_t motion_register_start(void)
{
    if (s_started)
    {
        return ESP_ERR_INVALID_STATE;
    }

    if (setenv("TZ", TA_TIMEZONE, 1) != 0)
    {
        ESP_LOGE(TAG, "Could not set the local timezone");
        return ESP_FAIL;
    }
    tzset();

    esp_err_t err = motion_register_store_init();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Could not initialize motion registration: %s", esp_err_to_name(err));
        return err;
    }

    err = motion_detector_start();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Could not start motion detector: %s", esp_err_to_name(err));
        return err;
    }

    s_started = true;
    return ESP_OK;
}
