idf_component_register(SRCS "main.c" "test/departures_test.c" "test/sr602_test.c"
                    INCLUDE_DIRS "." "test"
                    EMBED_TXTFILES "sample_departures.json"
                    REQUIRES API pins sr602 wifi nvs_flash)
