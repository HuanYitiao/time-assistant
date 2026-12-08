#include "inmp441_test.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "inmp441.h"
#include "mbedtls/base64.h"
#include "pins.h"

#define CHUNK_SAMPLES 256
#define READ_TIMEOUT_MS 1000

#define RECORD_SAMPLES (5 * INMP441_SAMPLE_RATE)
#define RECORD_BYTES (RECORD_SAMPLES * sizeof(int16_t))

#define BUTTON_CLICK_SAMPLES (INMP441_SAMPLE_RATE / 2)

#define BYTES_PER_LINE 57
#define BASE64_LINE_SIZE 80
#define LINES_PER_PAUSE 32

static const char *TAG = "inmp441_test";

/* Print loudest sample, average loudness and DC offset of one second of audio. */
static void print_level(const int16_t *samples, size_t count)
{
    static int64_t sum;
    static int64_t sum_of_squares;
    static int     peak;
    static size_t  total;

    for (size_t i = 0; i < count; ++i)
    {
        sum += samples[i];
        sum_of_squares += samples[i] * samples[i];
        peak = abs(samples[i]) > peak ? abs(samples[i]) : peak;
    }
    total += count;
    if (total < INMP441_SAMPLE_RATE)
    {
        return;
    }

    float offset = (float)sum / total;
    float rms = sqrtf(fmaxf((float)sum_of_squares / total - offset * offset, 0));
    printf("level %5d  peak %5d  offset %5d  dropped %u\n", (int)rms, peak, (int)offset,
           (unsigned)inmp441_dropped_buffers());

    sum = 0;
    sum_of_squares = 0;
    peak = 0;
    total = 0;
}

/* Format expected by tools/record_wav.py. The checksum catches damaged serial data. */
static void send_recording(const uint8_t *data)
{
    printf("WAV_BEGIN %d %u %08x\n", INMP441_SAMPLE_RATE, (unsigned)RECORD_BYTES,
           (unsigned)esp_rom_crc32_le(0, data, RECORD_BYTES));

    size_t line = 0;
    for (size_t sent = 0; sent < RECORD_BYTES; sent += BYTES_PER_LINE)
    {
        size_t        left = RECORD_BYTES - sent;
        size_t        length = 0;
        unsigned char text[BASE64_LINE_SIZE];
        mbedtls_base64_encode(text, sizeof(text), &length, data + sent,
                              left < BYTES_PER_LINE ? left : BYTES_PER_LINE);
        puts((const char *)text);

        /* Let the idle task run, or the watchdog prints a warning into the data. */
        if (++line % LINES_PER_PAUSE == 0)
        {
            vTaskDelay(1);
        }
    }
    printf("WAV_END\n");
}

static esp_err_t record_and_send(int16_t *recording)
{
    /* Skip the click of the button. */
    esp_err_t err = inmp441_read(recording, BUTTON_CLICK_SAMPLES, READ_TIMEOUT_MS);
    if (err != ESP_OK)
    {
        return err;
    }

    printf("Recording 5 seconds, speak now...\n");
    err = inmp441_read(recording, RECORD_SAMPLES, READ_TIMEOUT_MS);
    if (err != ESP_OK)
    {
        return err;
    }
    printf("Done, dropped %u. Sending takes about 20 seconds...\n",
           (unsigned)inmp441_dropped_buffers());

    err = inmp441_stop();
    if (err != ESP_OK)
    {
        return err;
    }
    send_recording((const uint8_t *)recording);
    return inmp441_start();
}

void inmp441_test_run(void)
{
    const gpio_config_t button_config = {
        .pin_bit_mask = 1ULL << PIN_BOOT_BUTTON,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&button_config));

    const inmp441_config_t mic_config = {
        .sck = PIN_MIC_SCK,
        .ws = PIN_MIC_WS,
        .sd = PIN_MIC_SD,
    };
    ESP_ERROR_CHECK(inmp441_init(&mic_config));
    ESP_ERROR_CHECK(inmp441_start());

    int16_t *recording = heap_caps_malloc(RECORD_BYTES, MALLOC_CAP_SPIRAM);
    if (!recording)
    {
        ESP_LOGE(TAG, "Not enough PSRAM for the recording");
        return;
    }

    printf("Press BOOT to record 5 seconds (needs tools/record_wav.py on the computer)\n");
    while (true)
    {
        static int16_t samples[CHUNK_SAMPLES];
        ESP_ERROR_CHECK(inmp441_read(samples, CHUNK_SAMPLES, READ_TIMEOUT_MS));
        print_level(samples, CHUNK_SAMPLES);

        if (gpio_get_level(PIN_BOOT_BUTTON) == 0)
        {
            ESP_ERROR_CHECK(record_and_send(recording));
        }
    }
}
