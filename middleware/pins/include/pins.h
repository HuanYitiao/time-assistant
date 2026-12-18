#ifndef TA_PINS_H
#define TA_PINS_H

#include "soc/gpio_num.h"

/*
 * Every GPIO used by the project is defined here, so conflicts are easy to spot.
 * Name them PIN_<DEVICE>_<SIGNAL>, for example PIN_LCD_SCLK.
 *
 * ESP32-S3 N32R16:
 *   Free to use:    1, 2, 4-18, 21, 38-42
 *                   47-48 are 1.8V only.
 *                   39-42 double as external JTAG pins.
 *                   38 or 48 drives the RGB LED on many dev boards.
 *                   11-18 are ADC2, which is unreliable while Wi-Fi is on. Use 1-10 for analog.
 *   Do not use:     26-37 (flash and octal PSRAM)
 *   Already taken:  19, 20 (USB), 43, 44 (serial console)
 *   Boot strapping: 0, 3, 45, 46. Their level at reset affects how the chip boots.
 */

/* On-board BOOT button, low when pressed */
#define PIN_BOOT_BUTTON GPIO_NUM_0

// SR602 PIR motion sensor
#define PIN_PIR_OUT GPIO_NUM_4

// SH1107 OLED display (I2C)
#define PIN_OLED_SDA GPIO_NUM_8
#define PIN_OLED_SCL GPIO_NUM_9
#define PIN_OLED_RST GPIO_NUM_18

// INMP441 MEMS microphone (I2S)
#define PIN_MIC_SCK GPIO_NUM_5
#define PIN_MIC_WS GPIO_NUM_6
#define PIN_MIC_SD GPIO_NUM_7

// On-board WS2812 RGB LED
#define PIN_RGB_LED GPIO_NUM_38

#endif
