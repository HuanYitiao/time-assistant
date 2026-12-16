#ifndef VOICE_AUDIO_FEATURES_H
#define VOICE_AUDIO_FEATURES_H

#include <stddef.h>
#include <stdint.h>

#define VOICE_SAMPLE_RATE 16000
#define VOICE_CLIP_SAMPLES 16000
#define VOICE_MFCC_COUNT 40
#define VOICE_MEL_COUNT 40
#define VOICE_FFT_SIZE 512
#define VOICE_HOP_SIZE 160
#define VOICE_FEATURE_FRAMES 101
#define VOICE_FEATURE_COUNT (VOICE_MFCC_COUNT * VOICE_FEATURE_FRAMES)

/* Coefficient 0 only carries overall loudness. It is zeroed so the models cannot use
 * volume as a shortcut. Must match `features.zero_c0` in training/config.yaml. */
#ifndef VOICE_ZERO_C0
#define VOICE_ZERO_C0 1
#endif

#ifdef __cplusplus
extern "C"
{
#endif

    int voice_extract_mfcc(const int16_t *pcm, size_t sample_count, float *features,
                           size_t feature_count);

#ifdef __cplusplus
}
#endif

#endif
