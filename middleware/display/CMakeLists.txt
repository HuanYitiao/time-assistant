idf_component_register(SRCS "display.c" "font_6x12.c"
                    INCLUDE_DIRS "include"
                    REQUIRES espressif__esp_lvgl_port lvgl__lvgl
                    PRIV_REQUIRES espressif__esp_lcd_sh1107 esp_driver_i2c esp_lcd pins)
