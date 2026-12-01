# Moto Gauge (ESP32-S3)

A touch-screen motorcycle gauge that shows Google Maps turn-by-turn directions and music
info/controls from an Android phone over Bluetooth LE, plus a garage-door button.

## Hardware
- **Main gauge:** Waveshare ESP32-S3-Touch-LCD-2.8C (480x480 round, ST7701 RGB, GT911 touch)
- **Alternate gauge:** Elecrow 1.28" rotary round display
- **Power:** LM2596 buck module (12 V to 5 V) in its own printed box
- **Mount:** printed housing on a 1" (RAM B-size) ball

## Repository layout
| Folder | What |
|---|---|
| `firmware/waveshare-2.8c` | ESP-IDF firmware for the 2.8C gauge (main build) |
| `firmware/elecrow-1.28` | ESP-IDF firmware for the Elecrow 1.28" gauge, with its mount and LM2596 box |
| `android/moto_gauge_app` | Android companion app (Kotlin, no third-party libraries) |
| `cad` | STLs for the 2.8C housing, lid, ball base, visor (use `moto_gauge_visor_v2.stl`), TPU plugs and LM2596 box; `BOM.csv`; `test-prints/`; `renders/` |

## Firmware build (ESP-IDF 5.3.x)
    cd firmware/waveshare-2.8c
    idf.py set-target esp32s3
    idf.py build flash monitor

Display notes for the 2.8C: the RGB pixel clock is 16 MHz and the CPU runs at 240 MHz.
At 30 MHz the image tears and drifts. These settings live in `sdkconfig.defaults` and
`main/board_pins.h`.

See each folder's README for pairing, the BLE protocol, the garage-door flow and print settings.

## Android app
Open `android/moto_gauge_app` in Android Studio and press Run. See its README for setup and permissions.
