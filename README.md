# time-assistant

ESP32-S3 firmware built with native ESP-IDF.

- **Chip**: ESP32-S3 (N16R8: 16 MB flash, 8 MB octal PSRAM)
- **ESP-IDF**: v6.1.1

## Build
```console
source /YOUR_ROOT_DIR/.espressif/v6.1.1/esp-idf/export.sh
idf.py build
```

## Manual tests

`main/main.c` is the application. The manual tests are in `main/test/`. To run one, open
`idf.py menuconfig` -> **Time Assistant** -> **Program to run**, select it, save and flash.

### SR602 motion sensor

Logs when motion starts and stops. Wire OUT to GPIO4, + to 3V3 and - to GND.

### OLED display

Waveshare 1.3inch OLED Module (C). Shows a border, Swedish text and a counter, and switches the
panel off for 2 seconds every 10 seconds.

The module ships in SPI mode. For I2C, move the IM resistor on the back from 0 to 1, then wire:

| Module | ESP32-S3 |
|---|---|
| VCC | 3V3 |
| GND, CS, DC | GND |
| DIN | GPIO8 (SDA) |
| CLK | GPIO9 (SCL) |
| RST | GPIO18 |

If the picture is upside down, toggle **Component config -> Time Assistant display -> Rotate the
display by 180 degrees**.

### INMP441 microphone

| Module | ESP32-S3 |
|---|---|
| VDD | 3V3 (not 5 V) |
| GND, L/R | GND |
| SCK | GPIO5 |
| WS | GPIO6 |
| SD | GPIO7 |

Flash the test, then run this instead of the monitor:

```console
python tools/record_wav.py PORT
```

It prints the microphone level every second. Press BOOT on the board to record 5 seconds, which are
saved as `recording.wav`. `dropped` must stay 0.

### On-board RGB LED

The WS2812 on GPIO38 shows red, green, blue and white for one second each, then turns off. The log
names each color. The LED on our boards takes RGB order instead of the usual GRB; if colors are swapped
on another board, change `color_component_format` in `middleware/rgb_led/rgb_led.c`.

### Departures over serial

The test prints built-in sample data by default: no Wi-Fi, no API quota used.

To get real departures:

1. Fill in `middleware/wifi/wifi_credentials.h` (2.4 GHz Wi-Fi only) and `API/config/config.json`.
   Both are created by the first build and ignored by Git.
2. Run `idf.py menuconfig`, open **Time Assistant** and enable **Use live Trafiklab API**.
3. Run `idf.py -p PORT flash monitor`.

Live mode sends a request every 60 seconds while the board is powered. Disable the option and
flash again when you are done testing.

## API module

The portable API implementation is in `API/`. It provides the core configuration,
bus models and service, plus the ESP-IDF HTTP adapter. The root firmware build
registers `API/` as an extra ESP-IDF component.

Create `API/config/config.json` locally using the keys and area ID for your device.
It is ignored by Git and embedded into the firmware by the API component.