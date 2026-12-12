#include "wifi.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"

/* Credentials live in wifi_credentials.h (ignored by Git, see wifi_credentials.h.example). */
#include "wifi_credentials.h"

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT BIT1

static const char *TAG = "wifi";

static EventGroupHandle_t s_wifi_events;
static esp_netif_t       *s_station_netif;
static esp_event_handler_instance_t s_wifi_handler_instance;
static esp_event_handler_instance_t s_ip_handler_instance;
static int  s_retry_count;
static bool s_driver_initialized;
static bool s_handlers_registered;
static bool s_configured;
static bool s_started;

static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id,
                               void *event_data)
{
    (void)arg;

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START)
    {
        esp_err_t err = esp_wifi_connect();
        if (err != ESP_OK)
        {
            ESP_LOGE(TAG, "Could not start Wi-Fi connection: %s", esp_err_to_name(err));
            xEventGroupSetBits(s_wifi_events, WIFI_FAIL_BIT);
        }
    }
    else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED)
    {
        xEventGroupClearBits(s_wifi_events, WIFI_CONNECTED_BIT);
        if (s_retry_count < CONFIG_TA_WIFI_MAX_RETRY)
        {
            s_retry_count++;
            const wifi_event_sta_disconnected_t *event = event_data;
            ESP_LOGW(TAG, "Disconnected (reason %d), retrying (%d/%d)", event->reason,
                     s_retry_count, CONFIG_TA_WIFI_MAX_RETRY);
            if (event->reason == WIFI_REASON_NO_AP_FOUND)
            {
                ESP_LOGW(TAG, "Network not found. ESP32 only supports 2.4 GHz, not 5 GHz.");
            }
            else if (event->reason == WIFI_REASON_AUTH_FAIL
                     || event->reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT)
            {
                ESP_LOGW(TAG, "Authentication failed. Check the password.");
            }

            esp_err_t err = esp_wifi_connect();
            if (err != ESP_OK)
            {
                ESP_LOGE(TAG, "Could not retry Wi-Fi connection: %s", esp_err_to_name(err));
                xEventGroupSetBits(s_wifi_events, WIFI_FAIL_BIT);
            }
        }
        else
        {
            ESP_LOGE(TAG, "Wi-Fi retry limit reached; no IP address was obtained");
            xEventGroupSetBits(s_wifi_events, WIFI_FAIL_BIT);
        }
    }
    else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP)
    {
        const ip_event_got_ip_t *event = event_data;
        ESP_LOGI(TAG, "Got IP " IPSTR, IP2STR(&event->ip_info.ip));
        s_retry_count = 0;
        xEventGroupClearBits(s_wifi_events, WIFI_FAIL_BIT);
        xEventGroupSetBits(s_wifi_events, WIFI_CONNECTED_BIT);
    }
}

esp_err_t wifi_start(void)
{
    if (strlen(WIFI_SSID) == 0 || strcmp(WIFI_SSID, "YOUR_WIFI_NAME") == 0)
    {
        ESP_LOGE(TAG,
                 "Wi-Fi SSID is not set. Fill in middleware/wifi/wifi_credentials.h and rebuild");
        return ESP_ERR_INVALID_ARG;
    }

    if (s_wifi_events == NULL)
    {
        s_wifi_events = xEventGroupCreate();
        if (s_wifi_events == NULL)
        {
            return ESP_ERR_NO_MEM;
        }
    }

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
    {
        ESP_LOGE(TAG, "Network interface initialization failed: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
    {
        ESP_LOGE(TAG, "Default event loop initialization failed: %s", esp_err_to_name(err));
        return err;
    }

    if (s_station_netif == NULL)
    {
        s_station_netif = esp_netif_create_default_wifi_sta();
        if (s_station_netif == NULL)
        {
            ESP_LOGE(TAG, "Could not create the Wi-Fi station interface");
            return ESP_ERR_NO_MEM;
        }
    }

    if (!s_driver_initialized)
    {
        wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();
        err = esp_wifi_init(&init_config);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
        {
            ESP_LOGE(TAG, "Wi-Fi driver initialization failed: %s", esp_err_to_name(err));
            return err;
        }
        s_driver_initialized = true;
    }

    if (!s_handlers_registered)
    {
        err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                  &wifi_event_handler, NULL,
                                                  &s_wifi_handler_instance);
        if (err != ESP_OK)
        {
            ESP_LOGE(TAG, "Could not register Wi-Fi event handler: %s", esp_err_to_name(err));
            return err;
        }

        err = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                  &wifi_event_handler, NULL,
                                                  &s_ip_handler_instance);
        if (err != ESP_OK)
        {
            ESP_LOGE(TAG, "Could not register IP event handler: %s", esp_err_to_name(err));
            esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                  s_wifi_handler_instance);
            return err;
        }
        s_handlers_registered = true;
    }

    if (!s_configured)
    {
        wifi_config_t wifi_config = {0};
        strlcpy((char *)wifi_config.sta.ssid, WIFI_SSID, sizeof(wifi_config.sta.ssid));
        strlcpy((char *)wifi_config.sta.password, WIFI_PASSWORD,
                sizeof(wifi_config.sta.password));
        wifi_config.sta.threshold.authmode =
            strlen(WIFI_PASSWORD) ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;

        err = esp_wifi_set_mode(WIFI_MODE_STA);
        if (err == ESP_OK)
        {
            err = esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
        }
        if (err != ESP_OK)
        {
            ESP_LOGE(TAG, "Could not configure Wi-Fi: %s", esp_err_to_name(err));
            return err;
        }
        s_configured = true;
    }

    if (!s_started)
    {
        err = esp_wifi_start();
        if (err != ESP_OK && err != ESP_ERR_WIFI_NOT_STOPPED)
        {
            ESP_LOGE(TAG, "Could not start Wi-Fi: %s", esp_err_to_name(err));
            return err;
        }
        s_started = true;
        ESP_LOGI(TAG, "Connecting to \"%s\"...", WIFI_SSID);
    }

    return ESP_OK;
}

esp_err_t wifi_wait_for_ip(uint32_t timeout_ms)
{
    if (!s_started || s_wifi_events == NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }

    TickType_t timeout = timeout_ms == UINT32_MAX ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    EventBits_t bits = xEventGroupWaitBits(s_wifi_events, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
                                           pdFALSE, pdFALSE, timeout);
    if (bits & WIFI_CONNECTED_BIT)
    {
        return ESP_OK;
    }
    if (bits & WIFI_FAIL_BIT)
    {
        return ESP_FAIL;
    }
    return ESP_ERR_TIMEOUT;
}

esp_err_t wifi_retry_connect(void)
{
    if (!s_started || s_wifi_events == NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (wifi_is_connected())
    {
        return ESP_OK;
    }

    s_retry_count = 0;
    xEventGroupClearBits(s_wifi_events, WIFI_FAIL_BIT);
    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Could not start another Wi-Fi retry cycle: %s", esp_err_to_name(err));
    }
    return err;
}

bool wifi_is_connected(void)
{
    return s_wifi_events != NULL
           && (xEventGroupGetBits(s_wifi_events) & WIFI_CONNECTED_BIT) != 0;
}

esp_err_t wifi_connect_blocking(void)
{
    esp_err_t err = wifi_start();
    if (err != ESP_OK)
    {
        return err;
    }
    return wifi_wait_for_ip(UINT32_MAX);
}
