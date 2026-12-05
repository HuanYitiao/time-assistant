#ifndef TRAFIKLAB_BUS_H
#define TRAFIKLAB_BUS_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define TRAFIKLAB_TEXT_MAX 128
#define TRAFIKLAB_TIME_MAX 32

    typedef struct
    {
        const char *api_key;
        const char *home_bus_station;
        const char *area_id;
        unsigned    timeout_seconds;
    } trafiklab_bus_config_t;

    typedef struct
    {
        char scheduled[TRAFIKLAB_TIME_MAX];
        char realtime[TRAFIKLAB_TIME_MAX];
        int  delay_seconds;
        bool canceled;
        bool is_realtime;
        char line[24];
        char direction[TRAFIKLAB_TEXT_MAX];
        char origin[TRAFIKLAB_TEXT_MAX];
        char destination[TRAFIKLAB_TEXT_MAX];
        char platform[24];
        char stop_name[TRAFIKLAB_TEXT_MAX];
    } trafiklab_bus_departure_t;

    typedef struct
    {
        char                       stop_name[TRAFIKLAB_TEXT_MAX];
        char                       stop_id[32];
        char                       timestamp[TRAFIKLAB_TIME_MAX];
        trafiklab_bus_departure_t *items;
        size_t                     count;
    } trafiklab_bus_departure_list_t;

    int trafiklab_bus_load_config(trafiklab_bus_config_t *config, char *error_message,
                                  size_t error_message_size);

    int trafiklab_bus_get_departures(const trafiklab_bus_config_t *config, char **response_json,
                                     size_t *response_len, char *error_message,
                                     size_t error_message_size);

    int trafiklab_bus_decode_departures(const char *json, size_t json_len,
                                        trafiklab_bus_departure_list_t *out, char *error_message,
                                        size_t error_message_size);

    void trafiklab_bus_free(void *ptr);
    void trafiklab_bus_departure_list_free(trafiklab_bus_departure_list_t *list);

#ifdef __cplusplus
}
#endif

#endif
