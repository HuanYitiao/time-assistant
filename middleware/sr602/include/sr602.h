#ifndef TA_SR602_H
#define TA_SR602_H

#include <stdbool.h>

#include "esp_err.h"
#include "soc/gpio_num.h"

/*
 * SR602 PIR motion sensor (docs/hardwares/sr602.pdf).
 *
 * The output goes high on motion and stays high until about 2.5 s after the last motion. The event
 * source reports both output edges; motion while the output stays high is not distinguishable.
 */

/* After power-on the sensor outputs high for about 2 s even when nobody is there. */
#define SR602_WARMUP_MS 3000

/** Configure the GPIO connected to the sensor's OUT pin. */
esp_err_t sr602_init(gpio_num_t pin);

/** Return true while the sensor reports motion. Not meaningful during SR602_WARMUP_MS. */
bool sr602_motion_detected(gpio_num_t pin);

/** Start publishing both-edge state changes through the middleware motion event bus. */
esp_err_t sr602_event_start(gpio_num_t pin);

#endif
