#ifndef TA_INMP441_H
#define TA_INMP441_H

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "soc/gpio_num.h"

/*
 * INMP441 I2S microphone. Delivers a continuous 16 kHz, 16-bit, mono stream, the format that
 * ESP-SR and most cloud speech services expect. L/R must be wired to GND.
 *
 * Read continuously from one task. About 120 ms of audio is buffered; if the reader falls further
 * behind, the oldest audio is lost and inmp441_dropped_buffers() increases.
 */

#define INMP441_SAMPLE_RATE 16000

/* The microphone is quiet: normal speech only reaches a few dozen out of 32767 without gain. */
#define INMP441_DEFAULT_GAIN 16

typedef struct
{
    gpio_num_t sck;
    gpio_num_t ws;
    gpio_num_t sd;
    uint16_t   gain; /* Volume multiplier. 0 selects INMP441_DEFAULT_GAIN. */
} inmp441_config_t;

/** Set up the I2S peripheral. Call once, then use inmp441_start(). */
esp_err_t inmp441_init(const inmp441_config_t *config);

/** Start recording. Blocks for about 300 ms while the microphone settles. */
esp_err_t inmp441_start(void);

/** Read exactly `count` samples, waiting for them if needed. Too loud samples are clipped. */
esp_err_t inmp441_read(int16_t *samples, size_t count, uint32_t timeout_ms);

/** Stop recording. The microphone goes to sleep. */
esp_err_t inmp441_stop(void);

/** Number of 16 ms buffers lost since inmp441_start() because they were not read in time. */
uint32_t inmp441_dropped_buffers(void);

#endif
