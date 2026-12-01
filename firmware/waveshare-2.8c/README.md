# moto_gauge firmware (ESP-IDF 5.3+)

Target: Waveshare ESP32-S3-Touch-LCD-2.8C (480x480, ST7701 RGB, GT911 touch).

## Build
    idf.py set-target esp32s3
    idf.py build flash monitor

## Display bring-up
Pins, timings and ST7701 init come from Waveshare's demo (see `main/board_pins.h`, `main/board.c`).

## Testing BLE without the phone app (nRF Connect)
Connect to "MotoGauge", find the custom service (4d4f544f-0001-4e6f-8a11-6d6f746f6761).
Write as UTF-8 text:
  nav   (…0002…): {"a":3,"d":"250 m","m":"Turn left","s":"onto Main St","eta":"12:45","rem":"5.2 mi"}
  music (…0003…): {"t":"Midnight City","r":"M83","p":1,"pos":42,"dur":243}
Enable notifications on cmd (…0004…) and tap the on-screen buttons.

## Maneuver icon characteristic (…0005…)
Write-only. 64x64 8-bit alpha mask in chunks: [index, count, up to 240 data bytes].
Applied when the last chunk arrives; a single byte 0xFF clears it.

## Garage door
Swipe to the third screen (nav -> music -> garage). Tap the button, then tap it again within
3 seconds: the gauge sends "garage" to the phone, and the Android app opens myQ and presses
the door (see the app's README for setup). The line under the button shows the phone's
progress: "Opening door", "Closing door", "Phone locked", "Door not found", or "No phone".
The phone's replies arrive on the nav characteristic as {"g":"text"}.

## Pairing
Writes require an encrypted, bonded link. On first connect the gauge shows a 6-digit code;
type it into the phone's pairing dialog. Only one phone can be bonded: hold the Bluetooth
icon (top of the screen) for 3 s to forget it. After "Forget" in the phone's Bluetooth
settings, also reset on the gauge. `idf.py erase-flash` also wipes the bond (forget on the phone too).
