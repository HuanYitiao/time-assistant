#ifndef TA_TIME_SERVICE_H
#define TA_TIME_SERVICE_H

#include <time.h>

#include "esp_err.h"

typedef enum
{
    TIME_SERVICE_UNSYNCED,
    TIME_SERVICE_SYNCED,
    TIME_SERVICE_HOLDOVER,
} time_service_state_t;

esp_err_t time_service_init(void);
esp_err_t time_service_start(void);
esp_err_t time_service_get_utc(time_t *utc_time, time_service_state_t *state);

#endif
