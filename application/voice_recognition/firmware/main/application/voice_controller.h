#ifndef VOICE_CONTROLLER_H
#define VOICE_CONTROLLER_H

#include "action_types.h"
#include "esp_err.h"

typedef enum
{
    VOICE_STATE_STANDBY = 0,
    VOICE_STATE_COMMAND
} voice_state_t;

typedef esp_err_t (*voice_action_handler_t)(voice_action_t action, void *context);

esp_err_t voice_controller_init(void);
esp_err_t voice_controller_set_action_handler(voice_action_handler_t handler, void *context);
void      voice_controller_run(void);

#endif
