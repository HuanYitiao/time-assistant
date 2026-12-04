#include "trafiklab_bus.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"

extern const char _binary_config_config_json_start[];
extern const char _binary_config_config_json_end[];

#define DEFAULT_TIMEOUT_SECONDS 15
#define MAX_RESPONSE_BYTES (1024U * 1024U)
#define API_BASE "https://realtime-api.trafiklab.se/v1/departures/"

typedef struct {
    char *data;
    size_t length;
    size_t capacity;
    bool overflow;
} response_buffer_t;

static void set_error(char *dst, size_t size, const char *message)
{
    if (dst && size) {
        snprintf(dst, size, "%s", message ? message : "Unknown error");
    }
}

int trafiklab_bus_load_config(trafiklab_bus_config_t *config,
                              char *error_message,
                              size_t error_message_size)
{
    if (!config) {
        set_error(error_message, error_message_size, "Missing config output pointer");
        return -1;
    }

    memset(config, 0, sizeof(*config));
    size_t json_length = (size_t)(_binary_config_config_json_end -
                                  _binary_config_config_json_start);
    cJSON *root = cJSON_ParseWithLength(_binary_config_config_json_start, json_length);
    if (!root) {
        set_error(error_message, error_message_size, "Embedded config is not valid JSON");
        return -1;
    }

    cJSON *api_key = cJSON_GetObjectItemCaseSensitive(root, "api_key");
    cJSON *station = cJSON_GetObjectItemCaseSensitive(root, "home_bus_station");
    cJSON *area_id = cJSON_GetObjectItemCaseSensitive(root, "area_id");
    cJSON *timeout = cJSON_GetObjectItemCaseSensitive(root, "timeout_seconds");

    if (!cJSON_IsString(api_key) || !api_key->valuestring[0] ||
        !cJSON_IsString(area_id) || !area_id->valuestring[0]) {
        cJSON_Delete(root);
        set_error(error_message, error_message_size,
                  "Embedded config requires api_key and area_id");
        return -1;
    }

    static char embedded_api_key[256];
    static char embedded_station[128];
    static char embedded_area_id[64];

    snprintf(embedded_api_key, sizeof(embedded_api_key), "%s", api_key->valuestring);
    snprintf(embedded_station, sizeof(embedded_station), "%s",
             cJSON_IsString(station) ? station->valuestring : "");
    snprintf(embedded_area_id, sizeof(embedded_area_id), "%s", area_id->valuestring);

    config->api_key = embedded_api_key;
    config->home_bus_station = embedded_station;
    config->area_id = embedded_area_id;
    config->timeout_seconds = cJSON_IsNumber(timeout) && timeout->valueint > 0
                                   ? (unsigned)timeout->valueint
                                   : DEFAULT_TIMEOUT_SECONDS;

    cJSON_Delete(root);
    if (error_message && error_message_size) {
        error_message[0] = '\0';
    }
    return 0;
}

static esp_err_t http_event_handler(esp_http_client_event_t *event)
{
    if (event->event_id != HTTP_EVENT_ON_DATA || event->data_len <= 0) {
        return ESP_OK;
    }

    response_buffer_t *buffer = event->user_data;
    size_t needed = buffer->length + (size_t)event->data_len + 1;
    if (needed > MAX_RESPONSE_BYTES) {
        buffer->overflow = true;
        return ESP_FAIL;
    }

    if (needed > buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity : 2048;
        while (capacity < needed) {
            capacity *= 2;
        }
        if (capacity > MAX_RESPONSE_BYTES) {
            capacity = MAX_RESPONSE_BYTES;
        }

        char *resized = realloc(buffer->data, capacity);
        if (!resized) {
            return ESP_ERR_NO_MEM;
        }
        buffer->data = resized;
        buffer->capacity = capacity;
    }

    memcpy(buffer->data + buffer->length, event->data, (size_t)event->data_len);
    buffer->length += (size_t)event->data_len;
    buffer->data[buffer->length] = '\0';
    return ESP_OK;
}

int trafiklab_bus_get_departures(const trafiklab_bus_config_t *config,
                                 char **response_json,
                                 size_t *response_len,
                                 char *error_message,
                                 size_t error_message_size)
{
    if (!config || !config->api_key || !config->api_key[0] ||
        !config->area_id || !config->area_id[0] || !response_json) {
        set_error(error_message, error_message_size,
                  "Missing API key, area_id, or output pointer");
        return -1;
    }

    *response_json = NULL;
    response_buffer_t buffer = {0};
    char url[512];

    int written = snprintf(url, sizeof(url), API_BASE "%s?key=%s",
                           config->area_id, config->api_key);
    if (written < 0 || (size_t)written >= sizeof(url)) {
        set_error(error_message, error_message_size, "Request URL is too long");
        return -1;
    }

    esp_http_client_config_t http_config = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .event_handler = http_event_handler,
        .user_data = &buffer,
        .timeout_ms = (int)(config->timeout_seconds ? config->timeout_seconds
                                                   : DEFAULT_TIMEOUT_SECONDS) * 1000,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_http_client_handle_t client = esp_http_client_init(&http_config);
    if (!client) {
        set_error(error_message, error_message_size,
                  "Could not initialize HTTP client");
        return -1;
    }

    esp_err_t result = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (result != ESP_OK || status < 200 || status >= 300 ||
        buffer.overflow || !buffer.data) {
        char message[128];
        snprintf(message, sizeof(message),
                 "HTTP request failed (esp_err=%d, status=%d%s)",
                 (int)result, status, buffer.overflow ? ", response too large" : "");
        set_error(error_message, error_message_size, message);
        free(buffer.data);
        return -1;
    }

    *response_json = buffer.data;
    if (response_len) {
        *response_len = buffer.length;
    }
    if (error_message && error_message_size) {
        error_message[0] = '\0';
    }
    return 0;
}

void trafiklab_bus_free(void *ptr)
{
    free(ptr);
}
