#include "display.h"

#include <string.h>

#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_sh1107.h"
#include "pins.h"

#define I2C_SPEED_HZ 400000
#define I2C_PROBE_TIMEOUT_MS 100

/* I2C control byte: command bytes follow */
#define SH1107_COMMAND 0x00

/* The panel itself is portrait. Its memory is 16 pages of 64 bytes; one byte is 8 pixels along the
 * long side, lowest bit first. */
#define PANEL_WIDTH DISPLAY_HEIGHT
#define PANEL_HEIGHT DISPLAY_WIDTH

#define LVGL_STRIDE (DISPLAY_WIDTH / 8)
#define LVGL_PALETTE_BYTES 8

#ifdef CONFIG_TA_DISPLAY_ROTATE_180
#define ROTATE_180 true
#else
#define ROTATE_180 false
#endif

static const char *TAG = "display";

static esp_lcd_panel_handle_t s_panel;
static uint8_t                s_panel_buffer[PANEL_WIDTH * PANEL_HEIGHT / 8];

/* Turn the landscape LVGL picture (1 bit per pixel, highest bit first) into panel memory. */
static void rotate_to_panel(const uint8_t *pixels, uint8_t *panel)
{
    memset(panel, 0, PANEL_WIDTH * PANEL_HEIGHT / 8);

    for (int y = 0; y < DISPLAY_HEIGHT; ++y)
    {
        for (int x = 0; x < DISPLAY_WIDTH; ++x)
        {
            if (pixels[y * LVGL_STRIDE + x / 8] & (0x80 >> (x % 8)))
            {
                int panel_x = ROTATE_180 ? y : PANEL_WIDTH - 1 - y;
                int panel_y = ROTATE_180 ? PANEL_HEIGHT - 1 - x : x;
                panel[panel_y / 8 * PANEL_WIDTH + panel_x] |= 1 << (panel_y % 8);
            }
        }
    }
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    /* Always the whole screen: esp_lcd_sh1107 miscalculates the buffer for partial updates. */
    rotate_to_panel(pixels + LVGL_PALETTE_BYTES, s_panel_buffer);
    esp_lcd_panel_draw_bitmap(s_panel, 0, 0, PANEL_WIDTH, PANEL_HEIGHT, s_panel_buffer);
    lv_display_flush_ready(display);
}

static esp_err_t init_panel(void)
{
    const i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_OLED_SDA,
        .scl_io_num = PIN_OLED_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_config, &bus), TAG, "I2C bus");

    esp_lcd_panel_io_i2c_config_t io_config = ESP_LCD_IO_I2C_SH1107_CONFIG();
    io_config.scl_speed_hz = I2C_SPEED_HZ;
    esp_lcd_panel_io_handle_t io;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(bus, &io_config, &io), TAG, "panel IO");

    const esp_lcd_panel_dev_config_t panel_config = {
        .bits_per_pixel = 1,
        .reset_gpio_num = PIN_OLED_RST,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_sh1107(io, &panel_config, &s_panel), TAG, "panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(s_panel), TAG, "panel reset");

    /* The panel only answers once it is out of reset. */
    if (i2c_master_probe(bus, io_config.dev_addr, I2C_PROBE_TIMEOUT_MS) != ESP_OK)
    {
        ESP_LOGE(TAG, "No display at I2C address 0x%02x. Check the wiring and the IM resistor",
                 (unsigned)io_config.dev_addr);
        return ESP_ERR_NOT_FOUND;
    }

    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(s_panel), TAG, "panel init");
    /* The esp_lcd_sh1107 defaults scan 128 rows at half clock, which flickers visibly. This panel
     * has 64 rows, so scan only those, at full clock: 4 times the refresh rate. */
    static const uint8_t refresh_rate[] = {
        0xA8, PANEL_WIDTH - 1, /* multiplex ratio */
        0xD5, 0x50,            /* default oscillator frequency, no clock division */
    };
    ESP_RETURN_ON_ERROR(
        esp_lcd_panel_io_tx_param(io, SH1107_COMMAND, refresh_rate, sizeof(refresh_rate)), TAG,
        "refresh rate");

    /* Clear the random memory contents before switching on. */
    ESP_RETURN_ON_ERROR(
        esp_lcd_panel_draw_bitmap(s_panel, 0, 0, PANEL_WIDTH, PANEL_HEIGHT, s_panel_buffer), TAG,
        "clear");
    return esp_lcd_panel_disp_on_off(s_panel, true);
}

esp_err_t display_init(void)
{
    ESP_RETURN_ON_ERROR(init_panel(), TAG, "panel start");

    const lvgl_port_cfg_t port_config = ESP_LVGL_PORT_INIT_CONFIG();
    ESP_RETURN_ON_ERROR(lvgl_port_init(&port_config), TAG, "LVGL start");

    static LV_ATTRIBUTE_MEM_ALIGN uint8_t
        draw_buffer[LVGL_STRIDE * DISPLAY_HEIGHT + LVGL_PALETTE_BYTES];

    lvgl_port_lock(0);
    lv_display_t *display = lv_display_create(DISPLAY_WIDTH, DISPLAY_HEIGHT);
    if (display)
    {
        lv_display_set_color_format(display, LV_COLOR_FORMAT_I1);
        lv_display_set_buffers(display, draw_buffer, NULL, sizeof(draw_buffer),
                               LV_DISPLAY_RENDER_MODE_FULL);
        lv_display_set_flush_cb(display, flush);
        lv_display_set_theme(display, lv_theme_mono_init(display, true, &font_6x12));
        /* LVGL 9.6 does not apply a new theme to the screen that already exists. */
        lv_theme_apply(lv_display_get_screen_active(display));
    }
    lvgl_port_unlock();

    return display ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t display_set_on(bool on)
{
    ESP_RETURN_ON_FALSE(s_panel, ESP_ERR_INVALID_STATE, TAG, "display_init() not called");

    lvgl_port_lock(0);
    esp_err_t err = esp_lcd_panel_disp_on_off(s_panel, on);
    lvgl_port_unlock();
    return err;
}
