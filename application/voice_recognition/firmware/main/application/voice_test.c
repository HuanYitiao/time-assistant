#include "voice_test.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "voice_controller.h"

#define VOICE_TASK_STACK_BYTES 12288
#define VOICE_TASK_PRIORITY 5

static const char *TAG = "voice_test";

static esp_err_t on_action(voice_action_t action, void *context)
{
    (void)context;
    ESP_LOGI(TAG, "ACTION %d recognized", (int)action);
    return ESP_OK;
}

static void voice_task(void *arg)
{
    (void)arg;
    esp_err_t err = voice_controller_set_action_handler(on_action, NULL);
    if (err == ESP_OK)
    {
        err = voice_controller_init();
    }
    ESP_LOGI(TAG, "voice init: %s", esp_err_to_name(err));
    if (err == ESP_OK)
    {
        voice_controller_run(); /* never returns */
    }
    vTaskDelete(NULL);
}

void voice_test_run(void)
{
    if (xTaskCreate(voice_task, "voice", VOICE_TASK_STACK_BYTES, NULL, VOICE_TASK_PRIORITY, NULL)
        != pdPASS)
    {
        ESP_LOGE(TAG, "Could not create the voice task");
    }
}
