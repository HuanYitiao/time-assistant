#include "voice_inference.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>

#include "audio_features.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/schema/schema_generated.h"

#if defined(VOICE_HAS_WAKE_MODEL)
#include "wake_model_data.h"
#endif

#if defined(VOICE_HAS_COMMAND_MODEL)
#include "command_model_data.h"
#endif

/* The first conv block alone peaks at ~160 KB of activations (float32), so 128 KB is too
 * small. Start at 256 KB and shrink to (arena_used_bytes + margin) once the log below
 * tells you the real figure. Arenas live in PSRAM: enable CONFIG_SPIRAM in sdkconfig. */
#define TENSOR_ARENA_BYTES (256U * 1024U)

static const char *TAG = "voice_inference";

using VoiceResolver = tflite::MicroMutableOpResolver<16>;

static VoiceResolver s_resolver;
static bool          s_resolver_initialized;
static bool          s_initialized;

#if defined(VOICE_HAS_WAKE_MODEL) && defined(VOICE_HAS_COMMAND_MODEL)
static uint8_t *s_wake_tensor_arena;
static uint8_t *s_command_tensor_arena;
alignas(tflite::MicroInterpreter) static uint8_t
    s_wake_interpreter_storage[sizeof(tflite::MicroInterpreter)];
alignas(tflite::MicroInterpreter) static uint8_t
    s_command_interpreter_storage[sizeof(tflite::MicroInterpreter)];
static tflite::MicroInterpreter *s_wake_interpreter;
static tflite::MicroInterpreter *s_command_interpreter;

static esp_err_t add_resolver_ops()
{
    if (s_resolver_initialized)
    {
        return ESP_OK;
    }

    if (s_resolver.AddConv2D() != kTfLiteOk || s_resolver.AddDepthwiseConv2D() != kTfLiteOk
        || s_resolver.AddFullyConnected() != kTfLiteOk || s_resolver.AddMean() != kTfLiteOk
        || s_resolver.AddRelu() != kTfLiteOk || s_resolver.AddReshape() != kTfLiteOk
        || s_resolver.AddTranspose() != kTfLiteOk || s_resolver.AddPad() != kTfLiteOk
        || s_resolver.AddAdd() != kTfLiteOk || s_resolver.AddMul() != kTfLiteOk)
    {
        ESP_LOGE(TAG, "Could not register the TFLite Micro operators");
        return ESP_FAIL;
    }
    s_resolver_initialized = true;
    return ESP_OK;
}

static esp_err_t initialize_model(const unsigned char *model_data, size_t model_size,
                                  uint8_t *tensor_arena, size_t tensor_arena_size,
                                  uint8_t                   *interpreter_storage,
                                  tflite::MicroInterpreter **interpreter)
{
    if (!model_data || model_size == 0)
    {
        return ESP_ERR_INVALID_ARG;
    }

    const tflite::Model *model = tflite::GetModel(model_data);
    if (model->version() != TFLITE_SCHEMA_VERSION)
    {
        ESP_LOGE(TAG, "Model schema %lu does not match runtime schema %d",
                 static_cast<unsigned long>(model->version()), TFLITE_SCHEMA_VERSION);
        return ESP_ERR_INVALID_VERSION;
    }

    *interpreter = new (interpreter_storage)
        tflite::MicroInterpreter(model, s_resolver, tensor_arena, tensor_arena_size);
    if ((*interpreter)->AllocateTensors() != kTfLiteOk)
    {
        ESP_LOGE(TAG,
                 "Could not allocate model tensors: arena is %u bytes, or an operator "
                 "is missing from the resolver (run tools/list_tflite_ops.py)",
                 (unsigned)tensor_arena_size);
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "Model ready: arena used %u of %u bytes",
             (unsigned)(*interpreter)->arena_used_bytes(), (unsigned)tensor_arena_size);

    TfLiteTensor *input = (*interpreter)->input(0);
    if (!input || input->type != kTfLiteFloat32
        || input->bytes != VOICE_FEATURE_COUNT * sizeof(float))
    {
        ESP_LOGE(TAG, "Model input must be a float32 tensor with %d MFCC values",
                 VOICE_FEATURE_COUNT);
        return ESP_ERR_INVALID_SIZE;
    }

    TfLiteTensor *output = (*interpreter)->output(0);
    if (!output || output->type != kTfLiteFloat32 || output->bytes < 2 * sizeof(float))
    {
        ESP_LOGE(TAG, "Model output must contain at least two float32 class scores");
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

static esp_err_t run_model(tflite::MicroInterpreter *interpreter, const int16_t *pcm,
                           size_t sample_count, voice_prediction_t *prediction)
{
    if (!interpreter || !pcm || !prediction || sample_count != VOICE_CLIP_SAMPLES)
    {
        return ESP_ERR_INVALID_ARG;
    }

    TfLiteTensor *input = interpreter->input(0);
    if (voice_extract_mfcc(pcm, sample_count, input->data.f, VOICE_FEATURE_COUNT) != 0)
    {
        return ESP_ERR_INVALID_ARG;
    }
    const int64_t invoke_start_us = esp_timer_get_time();
    if (interpreter->Invoke() != kTfLiteOk)
    {
        ESP_LOGE(TAG, "TFLite Micro invocation failed");
        return ESP_FAIL;
    }

    ESP_LOGD(TAG, "invoke took %lld us", (long long)(esp_timer_get_time() - invoke_start_us));
    const TfLiteTensor *output = interpreter->output(0);
    const size_t        class_count = output->bytes / sizeof(float);
    const float        *scores = output->data.f;
    size_t              best_index = 0;
    float               maximum = scores[0];
    for (size_t index = 1; index < class_count; ++index)
    {
        if (scores[index] > maximum)
        {
            maximum = scores[index];
            best_index = index;
        }
    }

    float denominator = 0.0f;
    float best_exp = 0.0f;
    for (size_t index = 0; index < class_count; ++index)
    {
        float score = std::exp(scores[index] - maximum);
        denominator += score;
        if (index == best_index)
        {
            best_exp = score;
        }
    }
    prediction->class_index = static_cast<int>(best_index);
    prediction->confidence = best_exp / denominator;
    return ESP_OK;
}
#endif

esp_err_t voice_inference_init(void)
{
    if (s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

#if defined(VOICE_HAS_WAKE_MODEL) && defined(VOICE_HAS_COMMAND_MODEL)
    esp_err_t err = add_resolver_ops();
    if (err != ESP_OK)
    {
        return err;
    }
    if (!s_wake_tensor_arena)
    {
        s_wake_tensor_arena = static_cast<uint8_t *>(
            heap_caps_aligned_alloc(16, TENSOR_ARENA_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    if (!s_command_tensor_arena)
    {
        s_command_tensor_arena = static_cast<uint8_t *>(
            heap_caps_aligned_alloc(16, TENSOR_ARENA_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    if (!s_wake_tensor_arena || !s_command_tensor_arena)
    {
        ESP_LOGE(TAG, "Could not allocate tensor arenas in PSRAM (is CONFIG_SPIRAM enabled?)");
        return ESP_ERR_NO_MEM;
    }
    err = initialize_model(g_wake_model_data, g_wake_model_data_size, s_wake_tensor_arena,
                           TENSOR_ARENA_BYTES, s_wake_interpreter_storage, &s_wake_interpreter);
    if (err != ESP_OK)
    {
        return err;
    }
    err =
        initialize_model(g_command_model_data, g_command_model_data_size, s_command_tensor_arena,
                         TENSOR_ARENA_BYTES, s_command_interpreter_storage, &s_command_interpreter);
    if (err != ESP_OK)
    {
        return err;
    }
    s_initialized = true;
    return ESP_OK;
#else
    ESP_LOGE(TAG, "Export both wake and command models before enabling voice inference");
    return ESP_ERR_INVALID_STATE;
#endif
}

esp_err_t voice_inference_run(voice_model_kind_t model, const int16_t *pcm, size_t sample_count,
                              voice_prediction_t *prediction)
{
    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

#if defined(VOICE_HAS_WAKE_MODEL) && defined(VOICE_HAS_COMMAND_MODEL)
    if (model == VOICE_MODEL_WAKE)
    {
        return run_model(s_wake_interpreter, pcm, sample_count, prediction);
    }
    if (model == VOICE_MODEL_COMMAND)
    {
        return run_model(s_command_interpreter, pcm, sample_count, prediction);
    }
#else
    (void)model;
    (void)pcm;
    (void)sample_count;
    (void)prediction;
#endif
    return ESP_ERR_INVALID_ARG;
}
