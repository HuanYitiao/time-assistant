#include "display_test.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "display.h"
#include "esp_log.h"

static const char *TAG = "display_test";

/* The border must be visible on all four sides; a missing side means the picture is shifted. */
static lv_obj_t *create_screen(void)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_border_width(screen, 1, 0);
    lv_obj_set_style_border_color(screen, lv_color_white(), 0);

    lv_obj_t *text = lv_label_create(screen);
    lv_label_set_text(text, "Top left\nLövhagsgatan\nÅÄÖ åäö éü 0123");
    lv_obj_align(text, LV_ALIGN_TOP_LEFT, 2, 1);

    lv_obj_t *counter = lv_label_create(screen);
    lv_obj_align(counter, LV_ALIGN_BOTTOM_RIGHT, -2, -1);
    return counter;
}

void display_test_run(void)
{
    if (display_init() != ESP_OK)
    {
        ESP_LOGE(TAG, "Display failed to start");
        return;
    }

    lvgl_port_lock(0);
    lv_obj_t *counter = create_screen();
    lvgl_port_unlock();

    for (int seconds = 0;; ++seconds)
    {
        lvgl_port_lock(0);
        lv_label_set_text_fmt(counter, "%d s", seconds);
        lvgl_port_unlock();

        /* On for 8 seconds, off for 2. */
        if (seconds % 10 == 0 || seconds % 10 == 8)
        {
            bool on = seconds % 10 == 0;
            ESP_LOGI(TAG, "Display %s", on ? "on" : "off");
            ESP_ERROR_CHECK_WITHOUT_ABORT(display_set_on(on));
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
