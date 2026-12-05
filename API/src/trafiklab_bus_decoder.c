#include "trafiklab_bus.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"

static void set_error(char *dst, size_t size, const char *message)
{
    if (dst && size) {
        snprintf(dst, size, "%s", message);
    }
}

static cJSON *get_object(cJSON *object, const char *key)
{
    return cJSON_IsObject(object) ? cJSON_GetObjectItemCaseSensitive(object, key) : NULL;
}

static const char *get_string(cJSON *object, const char *key)
{
    cJSON *value = get_object(object, key);
    return cJSON_IsString(value) && value->valuestring ? value->valuestring : "";
}

static int get_number(cJSON *object, const char *key)
{
    cJSON *value = get_object(object, key);
    return cJSON_IsNumber(value) ? value->valueint : 0;
}

static bool get_bool(cJSON *object, const char *key)
{
    cJSON *value = get_object(object, key);
    return cJSON_IsTrue(value);
}

static void copy_text(char *dst, size_t size, const char *src)
{
    if (size) {
        snprintf(dst, size, "%s", src ? src : "");
    }
}

void trafiklab_bus_departure_list_free(trafiklab_bus_departure_list_t *list)
{
    if (!list) {
        return;
    }
    free(list->items);
    memset(list, 0, sizeof(*list));
}

int trafiklab_bus_decode_departures(const char *json,
                                    size_t json_len,
                                    trafiklab_bus_departure_list_t *out,
                                    char *error_message,
                                    size_t error_message_size)
{
    if (!json || !out) {
        set_error(error_message, error_message_size, "Invalid argument");
        return -1;
    }

    memset(out, 0, sizeof(*out));
    cJSON *root = cJSON_ParseWithLength(json, json_len);
    if (!root) {
        set_error(error_message, error_message_size,
                  "Trafiklab response is not valid JSON");
        return -1;
    }

    copy_text(out->timestamp, sizeof(out->timestamp), get_string(root, "timestamp"));

    cJSON *stops = get_object(root, "stops");
    if (cJSON_IsArray(stops) && cJSON_GetArraySize(stops) > 0) {
        cJSON *stop = cJSON_GetArrayItem(stops, 0);
        copy_text(out->stop_name, sizeof(out->stop_name), get_string(stop, "name"));
        copy_text(out->stop_id, sizeof(out->stop_id), get_string(stop, "id"));
    }

    cJSON *departures = get_object(root, "departures");
    if (!cJSON_IsArray(departures)) {
        cJSON_Delete(root);
        set_error(error_message, error_message_size,
                  "Response has no departures array");
        return -1;
    }

    int count = cJSON_GetArraySize(departures);
    if (count > 0) {
        out->items = calloc((size_t)count, sizeof(*out->items));
        if (!out->items) {
            cJSON_Delete(root);
            set_error(error_message, error_message_size, "Out of memory");
            return -1;
        }
    }

    for (int i = 0; i < count; ++i) {
        cJSON *departure = cJSON_GetArrayItem(departures, i);
        cJSON *route = get_object(departure, "route");
        cJSON *platform = get_object(departure, "realtime_platform");
        trafiklab_bus_departure_t *item = &out->items[out->count++];

        copy_text(item->scheduled, sizeof(item->scheduled), get_string(departure, "scheduled"));
        copy_text(item->realtime, sizeof(item->realtime), get_string(departure, "realtime"));
        item->delay_seconds = get_number(departure, "delay");
        item->canceled = get_bool(departure, "canceled");
        item->is_realtime = get_bool(departure, "is_realtime");
        copy_text(item->line, sizeof(item->line), get_string(route, "designation"));
        copy_text(item->direction, sizeof(item->direction), get_string(route, "direction"));
        copy_text(item->origin, sizeof(item->origin),
                  get_string(get_object(route, "origin"), "name"));
        copy_text(item->destination, sizeof(item->destination),
                  get_string(get_object(route, "destination"), "name"));
        copy_text(item->platform, sizeof(item->platform),
                  get_string(platform, "designation"));
        copy_text(item->stop_name, sizeof(item->stop_name), out->stop_name);
    }

    cJSON_Delete(root);
    if (error_message && error_message_size) {
        error_message[0] = '\0';
    }
    return 0;
}
