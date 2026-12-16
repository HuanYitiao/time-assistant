set(VOICE_RECOGNITION_DIR "${CMAKE_CURRENT_LIST_DIR}/firmware/main")
set(VOICE_MODEL_DIR "${VOICE_RECOGNITION_DIR}/models")

set(VOICE_RECOGNITION_SOURCES
    "${VOICE_RECOGNITION_DIR}/application/voice_controller.c"
    "${VOICE_RECOGNITION_DIR}/application/voice_test.c"
    "${VOICE_RECOGNITION_DIR}/audio/audio_pipeline.c"
    "${VOICE_RECOGNITION_DIR}/inference/audio_features.c"
    "${VOICE_RECOGNITION_DIR}/inference/voice_inference.cpp"
)
set(VOICE_RECOGNITION_DEFINITIONS)

if(EXISTS "${VOICE_MODEL_DIR}/wake_model_data.cc")
    list(APPEND VOICE_RECOGNITION_SOURCES "${VOICE_MODEL_DIR}/wake_model_data.cc")
    list(APPEND VOICE_RECOGNITION_DEFINITIONS VOICE_HAS_WAKE_MODEL)
endif()

if(EXISTS "${VOICE_MODEL_DIR}/command_model_data.cc"
   AND EXISTS "${VOICE_MODEL_DIR}/command_action_map.cc")
    list(APPEND VOICE_RECOGNITION_SOURCES
        "${VOICE_MODEL_DIR}/command_model_data.cc"
        "${VOICE_MODEL_DIR}/command_action_map.cc"
    )
    list(APPEND VOICE_RECOGNITION_DEFINITIONS VOICE_HAS_COMMAND_MODEL)
endif()

idf_component_register(
    SRCS ${VOICE_RECOGNITION_SOURCES}
    INCLUDE_DIRS
        "${VOICE_RECOGNITION_DIR}/application"
        "${VOICE_RECOGNITION_DIR}/audio"
        "${VOICE_RECOGNITION_DIR}/inference"
        "${VOICE_MODEL_DIR}"
    REQUIRES
        esp-tflite-micro
        esp_timer
        freertos
        inmp441
        log
        pins
)

if(VOICE_RECOGNITION_DEFINITIONS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ${VOICE_RECOGNITION_DEFINITIONS})
endif()
