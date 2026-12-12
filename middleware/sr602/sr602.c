#include "sr602.h"

#include <inttypes.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "motion_events.h"

#define SR602_EVENT_QUEUE_LENGTH 16
#define SR602_EVENT_TASK_STACK_BYTES 3072

typedef struct
{
    bool active;
    bool initial;
} sr602_state_event_t;

static const char *TAG = "sr602";

static QueueHandle_t s_event_queue;
static TaskHandle_t  s_event_task;
static portMUX_TYPE  s_dropped_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t      s_dropped_events;

static void sr602_event_task(void *arg)
{
    (void)arg;
    bool                have_state = false;
    bool                last_state = false;
    sr602_state_event_t event;

    while (true)
    {
        if (xQueueReceive(s_event_queue, &event, pdMS_TO_TICKS(1000)) == pdTRUE)
        {
            if (!have_state || event.active != last_state)
            {
                if (motion_events_publish_state(event.active, event.initial) == ESP_OK)
                {
                    have_state = true;
                    last_state = event.active;
                }
            }
        }

        portENTER_CRITICAL(&s_dropped_mux);
        uint32_t dropped = s_dropped_events;
        s_dropped_events = 0;
        portEXIT_CRITICAL(&s_dropped_mux);
        if (dropped > 0)
        {
            ESP_LOGE(TAG, "Dropped %" PRIu32 " GPIO edge event(s): queue full", dropped);
        }
    }
}

static void sr602_gpio_isr(void *arg)
{
    const gpio_num_t          pin = (gpio_num_t)(intptr_t)arg;
    const sr602_state_event_t event = {
        .active = gpio_get_level(pin) == 1,
        .initial = false,
    };
    BaseType_t higher_priority_task_woken = pdFALSE;

    if (xQueueSendFromISR(s_event_queue, &event, &higher_priority_task_woken) != pdTRUE)
    {
        portENTER_CRITICAL_ISR(&s_dropped_mux);
        s_dropped_events++;
        portEXIT_CRITICAL_ISR(&s_dropped_mux);
    }

    if (higher_priority_task_woken == pdTRUE)
    {
        portYIELD_FROM_ISR();
    }
}

esp_err_t sr602_init(gpio_num_t pin)
{
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_INPUT,
        .intr_type = GPIO_INTR_DISABLE,
        /* Read "no motion" instead of noise when the sensor is not connected. */
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
    };
    return gpio_config(&config);
}

bool sr602_motion_detected(gpio_num_t pin)
{
    return gpio_get_level(pin) == 1;
}

esp_err_t sr602_event_start(gpio_num_t pin)
{
    if (s_event_queue != NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }

    s_event_queue = xQueueCreate(SR602_EVENT_QUEUE_LENGTH, sizeof(sr602_state_event_t));
    if (s_event_queue == NULL)
    {
        return ESP_ERR_NO_MEM;
    }

    if (xTaskCreate(sr602_event_task, "sr602_events", SR602_EVENT_TASK_STACK_BYTES, NULL, 5,
                    &s_event_task)
        != pdPASS)
    {
        vQueueDelete(s_event_queue);
        s_event_queue = NULL;
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
    {
        vTaskDelete(s_event_task);
        s_event_task = NULL;
        vQueueDelete(s_event_queue);
        s_event_queue = NULL;
        return err;
    }

    err = gpio_isr_handler_add(pin, sr602_gpio_isr, (void *)(intptr_t)pin);
    if (err != ESP_OK)
    {
        vTaskDelete(s_event_task);
        s_event_task = NULL;
        vQueueDelete(s_event_queue);
        s_event_queue = NULL;
        return err;
    }

    err = gpio_set_intr_type(pin, GPIO_INTR_ANYEDGE);
    if (err != ESP_OK)
    {
        gpio_isr_handler_remove(pin);
        vTaskDelete(s_event_task);
        s_event_task = NULL;
        vQueueDelete(s_event_queue);
        s_event_queue = NULL;
        return err;
    }

    const sr602_state_event_t initial = {
        .active = sr602_motion_detected(pin),
        .initial = true,
    };
    if (xQueueSend(s_event_queue, &initial, 0) != pdTRUE)
    {
        ESP_LOGE(TAG, "Could not queue initial sensor state");
    }

    ESP_LOGI(TAG, "SR602 edge events enabled on GPIO%d", pin);
    return ESP_OK;
}
