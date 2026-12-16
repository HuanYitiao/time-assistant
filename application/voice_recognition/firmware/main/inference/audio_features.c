#include "audio_features.h"

#include <math.h>
#include <stdbool.h>

#define VOICE_PI 3.14159265358979323846
#define VOICE_POWER_FLOOR 1.0e-10f
#define VOICE_DB_FLOOR 80.0f
#define VOICE_BINS (VOICE_FFT_SIZE / 2 + 1)

/* All trigonometry is done once in initialize_tables(); the per-clip path only does
 * multiply-adds, table lookups and one log10f per mel value. */
static float  s_window[VOICE_FFT_SIZE];
static float  s_twiddle_real[VOICE_FFT_SIZE / 2];
static float  s_twiddle_imaginary[VOICE_FFT_SIZE / 2];
static float  s_dct[VOICE_MFCC_COUNT][VOICE_MEL_COUNT];
static float  s_mel_weights[VOICE_MEL_COUNT][VOICE_BINS];
static size_t s_mel_first_bin[VOICE_MEL_COUNT];
static size_t s_mel_last_bin[VOICE_MEL_COUNT]; /* exclusive */

static float s_log_mel[VOICE_FEATURE_FRAMES][VOICE_MEL_COUNT];
static float s_real[VOICE_FFT_SIZE];
static float s_imaginary[VOICE_FFT_SIZE];
static float s_power[VOICE_BINS];
static bool  s_tables_initialized;

static double hz_to_mel(double hz)
{
    return 2595.0 * log10(1.0 + hz / 700.0);
}

static double mel_to_hz(double mel)
{
    return 700.0 * (pow(10.0, mel / 2595.0) - 1.0);
}

static size_t reflect_index(int index, size_t length)
{
    while (index < 0 || (size_t)index >= length)
    {
        if (index < 0)
        {
            index = -index;
        }
        else
        {
            index = (int)(2 * length) - 2 - index;
        }
    }
    return (size_t)index;
}

static void initialize_tables(void)
{
    for (size_t i = 0; i < VOICE_FFT_SIZE; ++i)
    {
        s_window[i] = (float)(0.5 * (1.0 - cos(2.0 * VOICE_PI * (double)i / VOICE_FFT_SIZE)));
    }
    for (size_t k = 0; k < VOICE_FFT_SIZE / 2; ++k)
    {
        const double angle = -2.0 * VOICE_PI * (double)k / VOICE_FFT_SIZE;
        s_twiddle_real[k] = (float)cos(angle);
        s_twiddle_imaginary[k] = (float)sin(angle);
    }
    for (size_t c = 0; c < VOICE_MFCC_COUNT; ++c)
    {
        const double scale = c == 0 ? sqrt(1.0 / VOICE_MEL_COUNT) : sqrt(2.0 / VOICE_MEL_COUNT);
        for (size_t m = 0; m < VOICE_MEL_COUNT; ++m)
        {
            s_dct[c][m] =
                (float)(cos(VOICE_PI * ((double)m + 0.5) * (double)c / VOICE_MEL_COUNT) * scale);
        }
    }

    const double mel_step = hz_to_mel(VOICE_SAMPLE_RATE / 2.0) / (VOICE_MEL_COUNT + 1);
    for (size_t mel = 0; mel < VOICE_MEL_COUNT; ++mel)
    {
        const double lower_hz = mel_to_hz(mel_step * (double)mel);
        const double center_hz = mel_to_hz(mel_step * (double)(mel + 1));
        const double upper_hz = mel_to_hz(mel_step * (double)(mel + 2));
        size_t       first = VOICE_BINS;
        size_t       last = 0;
        for (size_t bin = 0; bin < VOICE_BINS; ++bin)
        {
            const double frequency = (double)bin * VOICE_SAMPLE_RATE / VOICE_FFT_SIZE;
            double       weight = 0.0;
            if (frequency >= lower_hz && frequency <= center_hz)
            {
                weight = (frequency - lower_hz) / (center_hz - lower_hz);
            }
            else if (frequency > center_hz && frequency <= upper_hz)
            {
                weight = (upper_hz - frequency) / (upper_hz - center_hz);
            }
            s_mel_weights[mel][bin] = (float)weight;
            if (weight > 0.0)
            {
                if (bin < first)
                {
                    first = bin;
                }
                last = bin + 1;
            }
        }
        s_mel_first_bin[mel] = first < last ? first : 0;
        s_mel_last_bin[mel] = first < last ? last : 0;
    }
    s_tables_initialized = true;
}

static void fft(float *real, float *imaginary)
{
    for (size_t i = 1, j = 0; i < VOICE_FFT_SIZE; ++i)
    {
        size_t bit = VOICE_FFT_SIZE >> 1;
        for (; j & bit; bit >>= 1)
        {
            j ^= bit;
        }
        j ^= bit;
        if (i < j)
        {
            float value = real[i];
            real[i] = real[j];
            real[j] = value;
            value = imaginary[i];
            imaginary[i] = imaginary[j];
            imaginary[j] = value;
        }
    }

    for (size_t size = 2; size <= VOICE_FFT_SIZE; size <<= 1)
    {
        const size_t half = size >> 1;
        const size_t step = VOICE_FFT_SIZE / size;
        for (size_t start = 0; start < VOICE_FFT_SIZE; start += size)
        {
            for (size_t offset = 0; offset < half; ++offset)
            {
                const float  twiddle_real = s_twiddle_real[offset * step];
                const float  twiddle_imaginary = s_twiddle_imaginary[offset * step];
                const size_t even = start + offset;
                const size_t odd = even + half;
                const float  odd_real =
                    real[odd] * twiddle_real - imaginary[odd] * twiddle_imaginary;
                const float odd_imaginary =
                    real[odd] * twiddle_imaginary + imaginary[odd] * twiddle_real;
                real[odd] = real[even] - odd_real;
                imaginary[odd] = imaginary[even] - odd_imaginary;
                real[even] += odd_real;
                imaginary[even] += odd_imaginary;
            }
        }
    }
}

int voice_extract_mfcc(const int16_t *pcm, size_t sample_count, float *features,
                       size_t feature_count)
{
    if (!pcm || !features || sample_count != VOICE_CLIP_SAMPLES
        || feature_count != VOICE_FEATURE_COUNT)
    {
        return -1;
    }

    if (!s_tables_initialized)
    {
        initialize_tables();
    }

    const float inverse_full_scale = 1.0f / 32768.0f;
    float       maximum_db = -INFINITY;

    for (size_t frame = 0; frame < VOICE_FEATURE_FRAMES; ++frame)
    {
        const int frame_start = (int)(frame * VOICE_HOP_SIZE) - VOICE_FFT_SIZE / 2;
        if (frame_start >= 0 && (size_t)frame_start + VOICE_FFT_SIZE <= sample_count)
        {
            for (size_t sample = 0; sample < VOICE_FFT_SIZE; ++sample)
            {
                s_real[sample] = (float)pcm[(size_t)frame_start + sample] * inverse_full_scale
                                 * s_window[sample];
                s_imaginary[sample] = 0.0f;
            }
        }
        else
        {
            for (size_t sample = 0; sample < VOICE_FFT_SIZE; ++sample)
            {
                const size_t source = reflect_index(frame_start + (int)sample, sample_count);
                s_real[sample] = (float)pcm[source] * inverse_full_scale * s_window[sample];
                s_imaginary[sample] = 0.0f;
            }
        }
        fft(s_real, s_imaginary);
        for (size_t bin = 0; bin < VOICE_BINS; ++bin)
        {
            s_power[bin] = s_real[bin] * s_real[bin] + s_imaginary[bin] * s_imaginary[bin];
        }
        for (size_t mel = 0; mel < VOICE_MEL_COUNT; ++mel)
        {
            float energy = 0.0f;
            for (size_t bin = s_mel_first_bin[mel]; bin < s_mel_last_bin[mel]; ++bin)
            {
                energy += s_power[bin] * s_mel_weights[mel][bin];
            }
            const float db = 10.0f * log10f(fmaxf(energy, VOICE_POWER_FLOOR));
            s_log_mel[frame][mel] = db;
            if (db > maximum_db)
            {
                maximum_db = db;
            }
        }
    }

    const float floor_db = maximum_db - VOICE_DB_FLOOR;
    for (size_t frame = 0; frame < VOICE_FEATURE_FRAMES; ++frame)
    {
        for (size_t mel = 0; mel < VOICE_MEL_COUNT; ++mel)
        {
            if (s_log_mel[frame][mel] < floor_db)
            {
                s_log_mel[frame][mel] = floor_db;
            }
        }
        for (size_t coefficient = 0; coefficient < VOICE_MFCC_COUNT; ++coefficient)
        {
            float sum = 0.0f;
            if (!(VOICE_ZERO_C0 && coefficient == 0))
            {
                for (size_t mel = 0; mel < VOICE_MEL_COUNT; ++mel)
                {
                    sum += s_log_mel[frame][mel] * s_dct[coefficient][mel];
                }
            }
            features[coefficient * VOICE_FEATURE_FRAMES + frame] = sum;
        }
    }
    return 0;
}
