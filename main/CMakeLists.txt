idf_component_register(SRCS "main.c" "test/departures_test.c"
                    INCLUDE_DIRS "." "test"
                    EMBED_TXTFILES "sample_departures.json"
                    REQUIRES API wifi nvs_flash)
