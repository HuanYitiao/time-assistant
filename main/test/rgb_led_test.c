#include "rgb_led_test.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "pins.h"
#include "rgb_led.h"

#define BRIGHTNESS 32
#define STEP_MS 1000

static const char *TAG = "rgb_led_test";

typedef struct
{
    const char *name;
    uint8_t     red;
    uint8_t     green;
    uint8_t     blue;
} color_t;

void rgb_led_test_run(void)
{
    ESP_ERROR_CHECK(rgb_led_init(PIN_RGB_LED));

    /* The log names the color, so a wrong color means the LED uses another color order. */
    static const color_t colors[] = {
        {"red", BRIGHTNESS, 0, 0},  {"green", 0, BRIGHTNESS, 0},
        {"blue", 0, 0, BRIGHTNESS}, {"white", BRIGHTNESS, BRIGHTNESS, BRIGHTNESS},
        {"off", 0, 0, 0},
    };

    while (true)
    {
        for (size_t i = 0; i < sizeof(colors) / sizeof(colors[0]); ++i)
        {
            ESP_LOGI(TAG, "%s", colors[i].name);
            ESP_ERROR_CHECK(rgb_led_set(colors[i].red, colors[i].green, colors[i].blue));
            vTaskDelay(pdMS_TO_TICKS(STEP_MS));
        }
    }
}
