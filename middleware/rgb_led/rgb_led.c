#include "rgb_led.h"

#include "esp_check.h"
#include "led_strip.h"

#define RMT_RESOLUTION_HZ (10 * 1000 * 1000)

static const char *TAG = "rgb_led";

static led_strip_handle_t s_led;

esp_err_t rgb_led_init(gpio_num_t pin)
{
    ESP_RETURN_ON_FALSE(!s_led, ESP_ERR_INVALID_STATE, TAG, "already initialised");

    const led_strip_config_t strip_config = {
        .strip_gpio_num = pin,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
        /* The LED on our boards takes RGB, not the GRB that WS2812 normally uses. */
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_RGB,
    };
    const led_strip_rmt_config_t rmt_config = {
        .resolution_hz = RMT_RESOLUTION_HZ,
    };
    ESP_RETURN_ON_ERROR(led_strip_new_rmt_device(&strip_config, &rmt_config, &s_led), TAG,
                        "LED setup");
    return rgb_led_off();
}

esp_err_t rgb_led_set(uint8_t red, uint8_t green, uint8_t blue)
{
    ESP_RETURN_ON_FALSE(s_led, ESP_ERR_INVALID_STATE, TAG, "rgb_led_init() not called");
    ESP_RETURN_ON_ERROR(led_strip_set_pixel(s_led, 0, red, green, blue), TAG, "set color");
    return led_strip_refresh(s_led);
}

esp_err_t rgb_led_off(void)
{
    ESP_RETURN_ON_FALSE(s_led, ESP_ERR_INVALID_STATE, TAG, "rgb_led_init() not called");
    return led_strip_clear(s_led);
}
