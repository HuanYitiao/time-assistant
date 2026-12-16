#ifndef VOICE_INFERENCE_H
#define VOICE_INFERENCE_H

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum
{
    VOICE_MODEL_WAKE = 0,
    VOICE_MODEL_COMMAND
} voice_model_kind_t;

typedef struct
{
    int   class_index;
    float confidence;
} voice_prediction_t;

#ifdef __cplusplus
extern "C"
{
#endif

    esp_err_t voice_inference_init(void);
    esp_err_t voice_inference_run(voice_model_kind_t model, const int16_t *pcm, size_t sample_count,
                                  voice_prediction_t *prediction);

#ifdef __cplusplus
}
#endif

#endif
