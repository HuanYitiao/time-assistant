#include "inmp441.h"

#include <stdatomic.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_check.h"

#define DMA_BUFFER_COUNT 8
#define DMA_BUFFER_SAMPLES 256

/* The output is invalid for 2^18 clock cycles (256 ms at 16 kHz) after the clock starts. */
#define SETTLE_SAMPLES (INMP441_SAMPLE_RATE * 3 / 10)
#define SETTLE_TIMEOUT_MS 1000

#define READ_CHUNK_SAMPLES 128

/* High-pass filter at 16000 / (2 * pi * 2^6) = 40 Hz, below the human voice. */
#define HIGH_PASS_SHIFT 6

static const char *TAG = "inmp441";

static i2s_chan_handle_t s_channel;
static uint16_t          s_gain;
static int64_t           s_offset;
static atomic_uint       s_dropped_buffers;

static bool on_buffer_dropped(i2s_chan_handle_t channel, i2s_event_data_t *event, void *context)
{
    atomic_fetch_add(&s_dropped_buffers, 1);
    return false;
}

/* The microphone sends 24 bits at the top of a 32-bit word. For a few seconds after starting they
 * have a large offset, and later they drift slowly. Remove that first, or the gain makes it clip.
 * Amplify before cutting to 16 bits so the quiet details are kept. */
static int16_t convert_sample(int32_t raw)
{
    s_offset += (raw - s_offset) >> HIGH_PASS_SHIFT;

    int64_t sample = ((raw - s_offset) * s_gain) >> 16;
    if (sample > INT16_MAX)
    {
        return INT16_MAX;
    }
    if (sample < INT16_MIN)
    {
        return INT16_MIN;
    }
    return (int16_t)sample;
}

esp_err_t inmp441_init(const inmp441_config_t *config)
{
    ESP_RETURN_ON_FALSE(config, ESP_ERR_INVALID_ARG, TAG, "config is NULL");
    ESP_RETURN_ON_FALSE(!s_channel, ESP_ERR_INVALID_STATE, TAG, "already initialised");

    i2s_chan_config_t channel_config = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    channel_config.dma_desc_num = DMA_BUFFER_COUNT;
    channel_config.dma_frame_num = DMA_BUFFER_SAMPLES;

    i2s_chan_handle_t channel;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&channel_config, NULL, &channel), TAG, "I2S channel");

    i2s_std_config_t std_config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(INMP441_SAMPLE_RATE),
        .slot_cfg =
            I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg =
            {
                .mclk = I2S_GPIO_UNUSED,
                .bclk = config->sck,
                .ws = config->ws,
                .dout = I2S_GPIO_UNUSED,
                .din = config->sd,
            },
    };
    /* L/R on GND selects the left slot. */
    std_config.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;
    const i2s_event_callbacks_t callbacks = {.on_recv_q_ovf = on_buffer_dropped};

    esp_err_t ret = ESP_OK;
    ESP_GOTO_ON_ERROR(i2s_channel_init_std_mode(channel, &std_config), fail, TAG, "I2S mode");
    ESP_GOTO_ON_ERROR(i2s_channel_register_event_callback(channel, &callbacks, NULL), fail, TAG,
                      "I2S callback");
    /* Read silence instead of noise when the microphone is not connected. */
    ESP_GOTO_ON_ERROR(gpio_pulldown_en(config->sd), fail, TAG, "SD pull-down");

    s_gain = config->gain ? config->gain : INMP441_DEFAULT_GAIN;
    s_channel = channel;
    return ESP_OK;

fail:
    i2s_del_channel(channel);
    return ret;
}

esp_err_t inmp441_start(void)
{
    ESP_RETURN_ON_FALSE(s_channel, ESP_ERR_INVALID_STATE, TAG, "inmp441_init() not called");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(s_channel), TAG, "I2S start");

    int16_t discard[READ_CHUNK_SAMPLES];
    for (size_t done = 0; done < SETTLE_SAMPLES; done += READ_CHUNK_SAMPLES)
    {
        esp_err_t err = inmp441_read(discard, READ_CHUNK_SAMPLES, SETTLE_TIMEOUT_MS);
        if (err != ESP_OK)
        {
            i2s_channel_disable(s_channel);
            return err;
        }
    }

    atomic_store(&s_dropped_buffers, 0);
    return ESP_OK;
}

esp_err_t inmp441_read(int16_t *samples, size_t count, uint32_t timeout_ms)
{
    ESP_RETURN_ON_FALSE(s_channel, ESP_ERR_INVALID_STATE, TAG, "inmp441_init() not called");
    ESP_RETURN_ON_FALSE(samples || count == 0, ESP_ERR_INVALID_ARG, TAG, "samples is NULL");

    int32_t raw[READ_CHUNK_SAMPLES];
    while (count > 0)
    {
        size_t chunk = count < READ_CHUNK_SAMPLES ? count : READ_CHUNK_SAMPLES;
        size_t bytes_read = 0;
        ESP_RETURN_ON_ERROR(
            i2s_channel_read(s_channel, raw, chunk * sizeof(raw[0]), &bytes_read, timeout_ms), TAG,
            "I2S read");

        for (size_t i = 0; i < chunk; ++i)
        {
            samples[i] = convert_sample(raw[i]);
        }
        samples += chunk;
        count -= chunk;
    }
    return ESP_OK;
}

esp_err_t inmp441_stop(void)
{
    ESP_RETURN_ON_FALSE(s_channel, ESP_ERR_INVALID_STATE, TAG, "inmp441_init() not called");
    return i2s_channel_disable(s_channel);
}

uint32_t inmp441_dropped_buffers(void)
{
    return atomic_load(&s_dropped_buffers);
}
