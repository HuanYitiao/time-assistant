#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "nvs_flash.h"
#include "trafiklab_bus.h"
#include "wifi.h"

static const char *TAG = "time_assistant";

static esp_err_t init_nvs(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    return err;
}

/* Trafiklab times look like "2026-12-05T15:42:00"; show only HH:MM. */
static const char *clock_part(const char *timestamp)
{
    const char *t = strchr(timestamp, 'T');
    return t ? t + 1 : timestamp;
}

static void print_departures(const trafiklab_bus_departure_list_t *list)
{
    printf("\n=== %s (%s)  updated %s ===\n", list->stop_name, list->stop_id, list->timestamp);
    printf("%-6s %-28s %-8s %-8s %-8s %s\n", "Line", "Destination", "Sched", "Expect", "Delay",
           "Platform");

    size_t shown = list->count < CONFIG_TA_MAX_DEPARTURES_PRINTED
                       ? list->count
                       : CONFIG_TA_MAX_DEPARTURES_PRINTED;
    for (size_t i = 0; i < shown; ++i)
    {
        const trafiklab_bus_departure_t *d = &list->items[i];
        char                             delay[16];

        if (d->canceled)
        {
            snprintf(delay, sizeof(delay), "CANCEL");
        }
        else
        {
            snprintf(delay, sizeof(delay), "%+dm", d->delay_seconds / 60);
        }

        printf("%-6s %-28.28s %-8.5s %-8.5s %-8s %s\n", d->line, d->destination,
               clock_part(d->scheduled), d->is_realtime ? clock_part(d->realtime) : "-", delay,
               d->platform);
    }

    if (list->count == 0)
    {
        printf("(no departures)\n");
    }
}

static void refresh_once(const trafiklab_bus_config_t *config)
{
    char   error[160] = {0};
    char  *json = NULL;
    size_t json_len = 0;

    if (trafiklab_bus_get_departures(config, &json, &json_len, error, sizeof(error)) != 0)
    {
        ESP_LOGE(TAG, "Fetch failed: %s", error);
        return;
    }

    trafiklab_bus_departure_list_t departures;
    if (trafiklab_bus_decode_departures(json, json_len, &departures, error, sizeof(error)) == 0)
    {
        print_departures(&departures);
        trafiklab_bus_departure_list_free(&departures);
    }
    else
    {
        ESP_LOGE(TAG, "Decode failed: %s", error);
    }

    trafiklab_bus_free(json);
}

/* TLS handshakes (certificate verification, RSA) need far more stack than the default
 * 3.5 KB main task, so the fetch loop runs in its own task. */
#define FETCH_TASK_STACK_BYTES (8 * 1024)

static void fetch_task(void *arg)
{
    const trafiklab_bus_config_t *config = arg;

    while (true)
    {
        refresh_once(config);
        vTaskDelay(pdMS_TO_TICKS(CONFIG_TA_REFRESH_INTERVAL_SECONDS * 1000));
    }
}

void app_main(void)
{
    ESP_ERROR_CHECK(init_nvs());

    static trafiklab_bus_config_t config;
    char                          error[160] = {0};
    if (trafiklab_bus_load_config(&config, error, sizeof(error)) != 0)
    {
        ESP_LOGE(TAG, "Config failed: %s (fill in API/config/config.json and rebuild)", error);
        return;
    }
    ESP_LOGI(TAG, "Station: %s (area_id %s)", config.home_bus_station, config.area_id);

    if (wifi_connect_blocking() != ESP_OK)
    {
        ESP_LOGE(TAG, "No network, stopping.");
        return;
    }

    if (xTaskCreate(fetch_task, "fetch", FETCH_TASK_STACK_BYTES, &config, 5, NULL) != pdPASS)
    {
        ESP_LOGE(TAG, "Could not start fetch task");
    }
}
