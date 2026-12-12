#ifndef TA_MOTION_EVENTS_H
#define TA_MOTION_EVENTS_H

#include <stdbool.h>

#include "esp_err.h"
#include "esp_event.h"

ESP_EVENT_DECLARE_BASE(TA_MOTION_EVENTS);

typedef enum
{
    TA_MOTION_EVENT_STATE_CHANGED = 0,
} ta_motion_event_id_t;

typedef struct
{
    bool active;
    bool initial;
} ta_motion_state_event_t;

esp_err_t motion_events_init(void);
esp_err_t motion_events_subscribe(esp_event_handler_t handler, void *handler_arg);
esp_err_t motion_events_unsubscribe(esp_event_handler_t handler);
esp_err_t motion_events_publish_state(bool active, bool initial);

#endif
