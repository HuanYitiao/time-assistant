idf_component_register(
    SRCS
        "src/trafiklab_bus.c"
        "src/trafiklab_bus_decoder.c"
    INCLUDE_DIRS "include"
    EMBED_TXTFILES "config/config.json"
    REQUIRES esp_http_client esp-tls mbedtls espressif__cjson
)
