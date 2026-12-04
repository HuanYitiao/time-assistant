set(TRAFIKLAB_CONFIG_TEMPLATE "${CMAKE_CURRENT_LIST_DIR}/config/config.json.example")
set(TRAFIKLAB_CONFIG_FILE "${CMAKE_CURRENT_LIST_DIR}/config/config.json")

if(NOT EXISTS "${TRAFIKLAB_CONFIG_FILE}")
    configure_file(
        "${TRAFIKLAB_CONFIG_TEMPLATE}"
        "${TRAFIKLAB_CONFIG_FILE}"
        COPYONLY
    )
endif()

idf_component_register(
    SRCS
        "src/trafiklab_bus.c"
        "src/trafiklab_bus_decoder.c"
    INCLUDE_DIRS "include"
    EMBED_TXTFILES "config/config.json"
    REQUIRES esp_http_client esp-tls mbedtls espressif__cjson
)
