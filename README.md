# time-assistant

ESP32-S3 firmware built with native ESP-IDF.

- **Chip**: ESP32-S3 (N16R8: 16 MB flash, 8 MB octal PSRAM)
- **ESP-IDF**: v6.1.1

## Build
```console
source /YOUR_ROOT_DIR/.espressif/v6.1.1/esp-idf/export.sh
idf.py build
```

## API module

The portable API implementation is in `API/`. It provides the core configuration,
bus models and service, plus the ESP-IDF HTTP adapter. The root firmware build
registers `API/` as an extra ESP-IDF component.

Create `API/config/config.json` locally using the keys and area ID for your device.
It is ignored by Git and embedded into the firmware by the API component.