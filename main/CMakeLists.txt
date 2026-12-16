idf_component_register(SRCS "main.c" "test/departures_test.c" "test/sr602_test.c"
                         "test/display_test.c" "test/inmp441_test.c"
                         "test/rgb_led_test.c"
                    INCLUDE_DIRS "." "test"
                    EMBED_TXTFILES "sample_departures.json"
                    REQUIRES application display events inmp441 pins rgb_led sr602 trafiklab
                             voice_recognition wifi
                             esp_driver_gpio mbedtls nvs_flash)
