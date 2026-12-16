#ifndef AUDIO_PIPELINE_H
#define AUDIO_PIPELINE_H

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

esp_err_t audio_pipeline_init(void);
esp_err_t audio_pipeline_read(int16_t *pcm_out, size_t sample_count);

#endif
