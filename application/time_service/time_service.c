#include "time_service.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "cJSON.h"
#include "file_system.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "wifi.h"

#define NTP_HOSTNAME "pool.ntp.org"
#define NTP_SYNC_TIMEOUT_MS (20 * 1000)
#define WIFI_IP_TIMEOUT_MS (30 * 1000)
#define TIME_CHECK_INTERVAL_SECONDS (60 * 60)
#define TIME_SYNC_INTERVAL_SECONDS (24 * 60 * 60)
#define TIME_SERVICE_TASK_STACK_BYTES (6 * 1024)
#define TIME_STATE_PATH "time_state.json"

static const char *TAG = "time_service";
static const uint32_t s_retry_delays_seconds[] = {30, 60, 300, 3600};

static TaskHandle_t s_task;
static bool         s_started;
static bool         s_synced_this_boot;
static time_t       s_previous_sync_utc;
static bool         s_have_previous_sync;
static int64_t      s_last_sync_monotonic_us;
static portMUX_TYPE s_state_mux = portMUX_INITIALIZER_UNLOCKED;

static esp_err_t parse_last_sync(const cJSON *root, time_t *last_sync_utc)
{
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(root, "version");
    const cJSON *sync = cJSON_GetObjectItemCaseSensitive(root, "last_sync_utc");
    if (!cJSON_IsNumber(version) || version->valueint != 1 || !cJSON_IsNumber(sync)
        || !isfinite(sync->valuedouble) || sync->valuedouble < 0
        || sync->valuedouble > (double)INT64_MAX
        || floor(sync->valuedouble) != sync->valuedouble)
    {
        return ESP_ERR_INVALID_RESPONSE;
    }

    *last_sync_utc = (time_t)(int64_t)sync->valuedouble;
    return ESP_OK;
}

static esp_err_t load_last_sync(time_t *last_sync_utc)
{
    uint8_t *contents = NULL;
    size_t   contents_size = 0;
    esp_err_t err = file_system_read_file(TIME_STATE_PATH, &contents, &contents_size);
    if (err == ESP_ERR_INVALID_SIZE)
    {
        esp_err_t preserve_err = file_system_preserve_corrupt_file(TIME_STATE_PATH);
        return preserve_err == ESP_OK ? err : preserve_err;
    }
    if (err != ESP_OK)
    {
        return err;
    }

    cJSON *root = cJSON_ParseWithLength((const char *)contents, contents_size);
    free(contents);
    if (root == NULL)
    {
        err = ESP_ERR_INVALID_RESPONSE;
    }
    else
    {
        err = parse_last_sync(root, last_sync_utc);
        cJSON_Delete(root);
    }

    if (err == ESP_ERR_INVALID_RESPONSE)
    {
        esp_err_t preserve_err = file_system_preserve_corrupt_file(TIME_STATE_PATH);
        if (preserve_err != ESP_OK)
        {
            return preserve_err;
        }
    }
    return err;
}

static esp_err_t save_last_sync(time_t last_sync_utc)
{
    if (last_sync_utc < 0)
    {
        return ESP_ERR_INVALID_ARG;
    }

    cJSON *root = cJSON_CreateObject();
    if (root == NULL || !cJSON_AddNumberToObject(root, "version", 1)
        || !cJSON_AddNumberToObject(root, "last_sync_utc", (double)last_sync_utc))
    {
        cJSON_Delete(root);
        return ESP_ERR_NO_MEM;
    }

    char *contents = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (contents == NULL)
    {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = file_system_write_file(TIME_STATE_PATH, contents, strlen(contents));
    cJSON_free(contents);
    return err;
}

static void sntp_sync_callback(struct timeval *tv)
{
    (void)tv;
    if (s_task != NULL)
    {
        xTaskNotifyGive(s_task);
    }
}

static esp_err_t resolve_ntp_server(char *resolved_address, size_t address_size)
{
    const struct addrinfo hints = {
        .ai_family = AF_INET,
        .ai_socktype = SOCK_DGRAM,
    };
    struct addrinfo *addresses = NULL;
    int              result = getaddrinfo(NTP_HOSTNAME, NULL, &hints, &addresses);
    if (result != 0)
    {
        ESP_LOGE(TAG, "Could not resolve NTP host %s (getaddrinfo error %d)", NTP_HOSTNAME,
                 result);
        return ESP_FAIL;
    }

    const struct sockaddr_in *address = (const struct sockaddr_in *)addresses->ai_addr;
    const char               *converted =
        inet_ntop(AF_INET, &address->sin_addr, resolved_address, address_size);
    freeaddrinfo(addresses);
    if (converted == NULL)
    {
        ESP_LOGE(TAG, "Could not format the resolved NTP address");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Resolved %s to %s", NTP_HOSTNAME, resolved_address);
    return ESP_OK;
}

static esp_err_t synchronize_once(time_t *sync_time_utc)
{
    char ntp_address[INET_ADDRSTRLEN];
    esp_err_t err = resolve_ntp_server(ntp_address, sizeof(ntp_address));
    if (err != ESP_OK)
    {
        return err;
    }

    ulTaskNotifyTake(pdTRUE, 0);
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(ntp_address);
    config.sync_cb = sntp_sync_callback;
    config.wait_for_sync = false;

    err = esp_netif_sntp_init(&config);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Could not initialize SNTP: %s", esp_err_to_name(err));
        return err;
    }

    uint32_t notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(NTP_SYNC_TIMEOUT_MS));
    esp_netif_sntp_deinit();
    if (notified == 0)
    {
        ESP_LOGW(TAG, "SNTP response timed out after %d ms", NTP_SYNC_TIMEOUT_MS);
        return ESP_ERR_TIMEOUT;
    }

    struct timeval now;
    if (gettimeofday(&now, NULL) != 0 || now.tv_sec <= 0)
    {
        ESP_LOGE(TAG, "SNTP callback arrived, but system UTC could not be read");
        return ESP_FAIL;
    }
    *sync_time_utc = now.tv_sec;
    return ESP_OK;
}

static void set_sync_monotonic_time(int64_t monotonic_time_us)
{
    portENTER_CRITICAL(&s_state_mux);
    s_synced_this_boot = true;
    s_last_sync_monotonic_us = monotonic_time_us;
    portEXIT_CRITICAL(&s_state_mux);
}

static uint32_t retry_delay_seconds(uint32_t retry_index)
{
    const uint32_t last_index =
        (uint32_t)(sizeof(s_retry_delays_seconds) / sizeof(s_retry_delays_seconds[0])) - 1;
    return s_retry_delays_seconds[retry_index < last_index ? retry_index : last_index];
}

static void time_service_task(void *arg)
{
    (void)arg;
    uint32_t retry_index = 0;
    int64_t  last_sync_monotonic_us = 0;
    int64_t  next_attempt_monotonic_us = 0;
    bool     retry_wifi = false;

    while (true)
    {
        int64_t now_monotonic_us = esp_timer_get_time();
        int64_t wait_until_attempt_us = next_attempt_monotonic_us - now_monotonic_us;

        if (wait_until_attempt_us > 0)
        {
            int64_t wait_check_us = (int64_t)TIME_CHECK_INTERVAL_SECONDS * 1000000;
            if (wait_until_attempt_us > wait_check_us)
            {
                wait_until_attempt_us = wait_check_us;
            }
            vTaskDelay(pdMS_TO_TICKS((uint32_t)(wait_until_attempt_us / 1000)));
            continue;
        }

        if (retry_wifi)
        {
            esp_err_t retry_err = wifi_retry_connect();
            if (retry_err != ESP_OK && retry_err != ESP_ERR_INVALID_STATE)
            {
                ESP_LOGW(TAG, "Could not start Wi-Fi retry cycle: %s", esp_err_to_name(retry_err));
            }
            retry_wifi = false;
        }

        esp_err_t err = wifi_start();
        if (err == ESP_OK)
        {
            err = wifi_wait_for_ip(WIFI_IP_TIMEOUT_MS);
            if (err == ESP_ERR_TIMEOUT)
            {
                ESP_LOGW(TAG, "DHCP/IP acquisition timed out after %d ms", WIFI_IP_TIMEOUT_MS);
            }
        }
        if (err != ESP_OK)
        {
            ESP_LOGW(TAG, "Wi-Fi connection attempt failed: %s", esp_err_to_name(err));
            retry_wifi = true;
        }

        time_t synchronized_utc = 0;
        if (err == ESP_OK)
        {
            err = synchronize_once(&synchronized_utc);
        }

        now_monotonic_us = esp_timer_get_time();
        if (err == ESP_OK)
        {
            if (s_have_previous_sync && synchronized_utc < s_previous_sync_utc)
            {
                ESP_LOGW(TAG,
                         "SNTP time moved backwards: new=%" PRId64 " previous=%" PRId64,
                         (int64_t)synchronized_utc, (int64_t)s_previous_sync_utc);
            }

            s_previous_sync_utc = synchronized_utc;
            s_have_previous_sync = true;
            set_sync_monotonic_time(now_monotonic_us);

            esp_err_t persist_err = save_last_sync(synchronized_utc);
            if (persist_err != ESP_OK)
            {
                ESP_LOGE(TAG, "Could not persist last SNTP time: %s", esp_err_to_name(persist_err));
            }

            ESP_LOGI(TAG, "UTC synchronized: %lld", (long long)synchronized_utc);
            retry_index = 0;
            last_sync_monotonic_us = now_monotonic_us;
            next_attempt_monotonic_us =
                last_sync_monotonic_us + (int64_t)TIME_SYNC_INTERVAL_SECONDS * 1000000;
        }
        else
        {
            uint32_t delay_seconds = retry_delay_seconds(retry_index);
            if (retry_index < (sizeof(s_retry_delays_seconds) / sizeof(s_retry_delays_seconds[0])))
            {
                retry_index++;
            }
            next_attempt_monotonic_us =
                now_monotonic_us + (int64_t)delay_seconds * 1000000;
            ESP_LOGW(TAG, "Next time synchronization attempt in %" PRIu32 " seconds",
                     delay_seconds);
        }
    }
}

esp_err_t time_service_init(void)
{
    if (s_task != NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }

    time_t saved_sync_utc = 0;
    esp_err_t err = load_last_sync(&saved_sync_utc);
    if (err == ESP_OK)
    {
        s_previous_sync_utc = saved_sync_utc;
        s_have_previous_sync = true;
    }
    else if (err != ESP_ERR_NOT_FOUND)
    {
        ESP_LOGW(TAG, "Could not load previous sync diagnostics: %s", esp_err_to_name(err));
    }

    return ESP_OK;
}

esp_err_t time_service_start(void)
{
    if (s_started)
    {
        return ESP_ERR_INVALID_STATE;
    }

    if (xTaskCreate(time_service_task, "time_service", TIME_SERVICE_TASK_STACK_BYTES, NULL, 5,
                    &s_task)
        != pdPASS)
    {
        ESP_LOGE(TAG, "Could not create time service task");
        return ESP_ERR_NO_MEM;
    }
    s_started = true;
    return ESP_OK;
}

esp_err_t time_service_get_utc(time_t *utc_time, time_service_state_t *state)
{
    if (utc_time == NULL || state == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    bool    synced;
    int64_t last_sync_us;
    portENTER_CRITICAL(&s_state_mux);
    synced = s_synced_this_boot;
    last_sync_us = s_last_sync_monotonic_us;
    portEXIT_CRITICAL(&s_state_mux);

    if (!synced)
    {
        *state = TIME_SERVICE_UNSYNCED;
        return ESP_ERR_INVALID_STATE;
    }

    int64_t sync_age_us = esp_timer_get_time() - last_sync_us;
    *state = sync_age_us >= (int64_t)TIME_SYNC_INTERVAL_SECONDS * 1000000
                 ? TIME_SERVICE_HOLDOVER
                 : TIME_SERVICE_SYNCED;

    if (time(utc_time) == (time_t)-1 || *utc_time <= 0)
    {
        return ESP_FAIL;
    }
    return ESP_OK;
}
