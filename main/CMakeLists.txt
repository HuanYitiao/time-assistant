idf_component_register(SRCS "main.c" "test/departures_test.c" "test/sr602_test.c"
                         "test/display_test.c" "test/inmp441_test.c"
                    INCLUDE_DIRS "." "test"
                    EMBED_TXTFILES "sample_departures.json"
                    REQUIRES API display inmp441 pins sr602 wifi
                             esp_driver_gpio mbedtls nvs_flash)
