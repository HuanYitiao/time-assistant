#ifndef TA_RGB_LED_H
#define TA_RGB_LED_H

#include <stdint.h>

#include "esp_err.h"
#include "soc/gpio_num.h"

/*
 * On-board WS2812 RGB LED. Call from one task only.
 *
 * Full brightness (255) is uncomfortably bright up close; around 20-40 is usually enough.
 */

/** Set up the LED and switch it off. */
esp_err_t rgb_led_init(gpio_num_t pin);

/** Show a color. Each channel is 0-255. */
esp_err_t rgb_led_set(uint8_t red, uint8_t green, uint8_t blue);

/** Switch the LED off. */
esp_err_t rgb_led_off(void);

#endif
