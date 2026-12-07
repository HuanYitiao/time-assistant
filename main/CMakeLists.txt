# wifi_credentials.h is ignored by Git. Create it from the example on a fresh checkout (and in CI)
# so the build works; the firmware then reports that the credentials still need filling in.
set(WIFI_CREDENTIALS_FILE "${CMAKE_CURRENT_LIST_DIR}/wifi_credentials.h")
if(NOT EXISTS "${WIFI_CREDENTIALS_FILE}")
    configure_file("${CMAKE_CURRENT_LIST_DIR}/wifi_credentials.h.example"
                   "${WIFI_CREDENTIALS_FILE}" COPYONLY)
endif()

idf_component_register(SRCS "main.c" "wifi.c" "test/departures_test.c"
                    INCLUDE_DIRS "." "test"
                    EMBED_TXTFILES "sample_departures.json"
                    REQUIRES API esp_wifi esp_netif esp_event nvs_flash)
