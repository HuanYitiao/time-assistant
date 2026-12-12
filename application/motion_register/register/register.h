#ifndef TA_MOTION_REGISTER_STORE_H
#define TA_MOTION_REGISTER_STORE_H

#include <stdint.h>
#include <time.h>

#include "esp_err.h"

#define MOTION_REGISTER_HISTOGRAM_SLOT_COUNT 144

typedef struct
{
    uint16_t slots[MOTION_REGISTER_HISTOGRAM_SLOT_COUNT];
    uint16_t days;
    char     last_date[11];
    int64_t  last_counted;
} motion_register_histogram_t;

esp_err_t motion_register_store_init(void);
esp_err_t motion_register_record_motion(time_t utc_time);
esp_err_t motion_register_refresh_day(time_t utc_time);

#endif
