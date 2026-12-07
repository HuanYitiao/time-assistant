#include "sr602.h"

#include "driver/gpio.h"

esp_err_t sr602_init(gpio_num_t pin)
{
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_INPUT,
        /* Read "no motion" instead of noise when the sensor is not connected. */
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
    };
    return gpio_config(&config);
}

bool sr602_motion_detected(gpio_num_t pin)
{
    return gpio_get_level(pin) == 1;
}
