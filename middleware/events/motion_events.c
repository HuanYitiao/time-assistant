#include "motion_events.h"

#include "freertos/FreeRTOS.h"

#include "esp_log.h"

ESP_EVENT_DEFINE_BASE(TA_MOTION_EVENTS);

static const char *TAG = "motion_events";

esp_err_t motion_events_init(void)
{
    esp_err_t err = esp_event_loop_create_default();
    if (err == ESP_ERR_INVALID_STATE)
    {
        return ESP_OK;
    }
    return err;
}

esp_err_t motion_events_subscribe(esp_event_handler_t handler, void *handler_arg)
{
    if (handler == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    return esp_event_handler_register(TA_MOTION_EVENTS, ESP_EVENT_ANY_ID, handler, handler_arg);
}

esp_err_t motion_events_unsubscribe(esp_event_handler_t handler)
{
    if (handler == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    return esp_event_handler_unregister(TA_MOTION_EVENTS, ESP_EVENT_ANY_ID, handler);
}

esp_err_t motion_events_publish_state(bool active, bool initial)
{
    const ta_motion_state_event_t event = {
        .active = active,
        .initial = initial,
    };

    esp_err_t err = esp_event_post(TA_MOTION_EVENTS, TA_MOTION_EVENT_STATE_CHANGED, &event,
                                   sizeof(event), pdMS_TO_TICKS(100));
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to post motion state event: %s", esp_err_to_name(err));
    }
    return err;
}
