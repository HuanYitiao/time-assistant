#ifndef TA_DISPLAY_H
#define TA_DISPLAY_H

#include <stdbool.h>

#include "esp_err.h"
#include "esp_lvgl_port.h"
#include "lvgl.h"

/*
 * Waveshare 1.3inch OLED Module (C): SH1107 over I2C, used in landscape with LVGL.
 *
 * After display_init() use LVGL as usual, but hold the lock around every lv_ call:
 *
 *     lvgl_port_lock(0);
 *     lv_label_set_text(label, "Hej");
 *     lvgl_port_unlock();
 *
 * The default theme is white on black and uses font_6x12.
 */

#define DISPLAY_WIDTH 128
#define DISPLAY_HEIGHT 64

/** 1-bit pixel font, 21 x 5 characters per screen. Covers ASCII and Latin-1, including å ä ö. */
LV_FONT_DECLARE(font_6x12);

/** Start the panel and LVGL. Returns ESP_ERR_NOT_FOUND if the display does not answer on I2C. */
esp_err_t display_init(void);

/** Switch the panel on or off. The picture is kept. Keep it off when idle to avoid OLED burn-in. */
esp_err_t display_set_on(bool on);

#endif
