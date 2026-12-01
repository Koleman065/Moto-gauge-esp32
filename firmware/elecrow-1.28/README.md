# moto_gauge firmware - Elecrow 1.28" rotary display (ESP-IDF 5.3+)

Target: Elecrow CrowPanel 1.28" HMI ESP32 Rotary Display
(ESP32-S3R8, 240x240 round IPS, GC9A01 over SPI, CST816D touch, rotary knob with push switch).

Port of the Waveshare ESP32-S3-Touch-LCD-2.8C gauge. The Bluetooth service, the JSON
protocol and the icon transfer are byte-for-byte the same (`ble_service.c`, `protocol.c`
are unchanged), so the same Android app drives either gauge.

## Build
    idf.py set-target esp32s3
    idf.py build flash monitor

The USB-C port is the ESP32-S3's native USB. If flashing can't connect the first time
(the factory firmware is still running), hold BOOT, tap RESET, release BOOT, then flash.

## Controls
| Input                     | Action                                   |
|---------------------------|------------------------------------------|
| Turn knob clockwise       | Next track                               |
| Turn knob anticlockwise   | Previous track                           |
| Push knob                 | Play / pause                             |
| Push knob on Garage screen| Door button: push twice within 3 s       |
| Push and hold 0.7 s       | Next screen (nav -> music -> garage)     |
| Keep holding 5 s          | Forget the paired phone                  |
| Swipe left / right        | Switch screens (touch)                   |
| Music screen buttons      | Previous / play-pause / next (touch)     |
| Garage screen button      | Door button: tap twice within 3 s (touch)|

Knob actions work from either screen and flash a symbol in the middle of the display.
A red Bluetooth symbol means the command was not sent (no phone connected).
The mapping lives in the `ui_knob_*` functions in `main/ui.c`; timings are at the top of `main/main.c`.

Screens are shown in `docs/screens.png` (rendered from this code with LVGL 9.6).

## Garage door
The Garage screen sends "garage" to the phone; the Android app then opens myQ and taps the
door (see the app's README for setup). The gauge never talks to the door itself. The line
under the button shows the phone's progress: "Opening myQ", "Door pressed", "Phone locked",
"Door not found", or "No phone" if nothing is connected. The gauge does not know whether
the door is open or closed.

## Pairing
Same as before: on first connect the gauge shows a 6-digit code; type it into the phone's
pairing dialog. Only one phone can be bonded. To forget it, hold the knob in for 5 s
(or hold the Bluetooth icon at the top of the screen for 3 s). This board has its own
Bluetooth address, so the phone sees it as a new "MotoGauge" and must pair with it once.

## Board notes (`main/board_pins.h`)
- GPIO1 and GPIO2 are power-rail enables and are driven high first; without them the
  display stays dark.
- Backlight is PWM on GPIO46; auto-dim settings are at the top of `main/main.c`.
- The 5 ambient LEDs (GPIO48) and the power LED (GPIO40) are switched off.
  `board_leds_fill(r, g, b)` is there if you want to use the ring later.

## If something looks wrong on first power-up
All of these are one-line switches in `main/board_pins.h`:
| Symptom                               | Change                                |
|---------------------------------------|---------------------------------------|
| Picture upside down (mounting)        | `BOARD_ROTATE_180 1`                  |
| Text mirrored                         | `BOARD_LCD_MIRROR_X 1`                |
| Red and blue swapped                  | `BOARD_LCD_BGR 0`                     |
| Colours look like a negative          | `BOARD_LCD_INVERT 0`                  |
| Touch lands on the opposite side      | `BOARD_TOUCH_MIRROR_X` / `_Y`         |
| Knob direction reversed               | `BOARD_KNOB_REVERSE 1`                |
| Two clicks needed per track           | `BOARD_KNOB_COUNTS_PER_DETENT 2`      |

## Testing BLE without the phone app (nRF Connect)
Connect to "MotoGauge", find the custom service (4d4f544f-0001-4e6f-8a11-6d6f746f6761).
Write as UTF-8 text:
  nav   (...0002...): {"a":3,"d":"250 m","m":"Turn left","s":"onto Main St","eta":"12:45","rem":"5.2 mi"}
  music (...0003...): {"t":"Midnight City","r":"M83","p":1,"pos":42,"dur":243}
Enable notifications on cmd (...0004...) and turn or push the knob.

## Maneuver icon characteristic (...0005...)
Write-only. 64x64 8-bit alpha mask in chunks: [index, count, up to 240 data bytes].
Applied when the last chunk arrives; a single byte 0xFF clears it.
