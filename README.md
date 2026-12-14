# Garmin BLE Keypad + ESP32-S3
MyWhoosh, Garmin Edge 1040, LilyGO T-Dongle-S3 (ESP32-S3 ), BLE HID / Garmin Connect IQ Keypad with MyWoosh Shortcuts (eg. virtual Shifting,Screenshot etc. )

Prototype for an Garmin Edge (eg. 1040)   Connect IQ app with six configurable alphanumeric actions and a fixed Print Screen button. Each letter action A-Z has a separate short display label editable in app settings. The ESP32-S3 advertises a custom GATT command service to the Garmin and a BLE HID keyboard to Windows.

## Button mapping

Configure `Taste 1` through `Taste 6` in the Connect IQ app settings. Each has an A-Z letter to send and a separate short button label (up to 10 characters). The seventh on-screen button always sends Print Screen.

The app also includes a local configuration screen, so a sideloaded developer build does not need to be published in the Connect IQ Store to change these values. In the app, tap the BLE status at the top, choose one of the six rows, tap the left/right letter area to change the sent letter, or tap the label area to open the built-in A-Z/0-9 touch editor (max 10 characters).

## BLE command format

The Garmin writes to characteristic `f3641401-00b0-4240-ba50-05ca45bf8abc`:

* `[0x01, ASCII]` types one letter (ASCII A-Z).
* `[0x02]` presses Print Screen.

## Important keyboard detail

BLE HID transmits keyboard usages, not literal ASCII bytes to Windows. The ESP32 maps uppercase ASCII A-Z to HID letter usages with Shift. Windows applies its active keyboard layout, so Y/Z positions follow that layout. Print Screen is HID usage `0x46`.

## Build and pair

1. Build/install the Connect IQ app for `edge1040` with Garmin's Connect IQ SDK.
2. Flash `esp32/EdgeBleKeyboard/EdgeBleKeyboard.ino` to the ESP32-S3 using Arduino-ESP32 Core 4.x. The sketch uses the new BLE API (`#include <BLE.h>`); do not install a separate BLE library for these headers.
3. Pair `ESP32S3-Keyboard` with Windows as a Bluetooth keyboard.
4. Keep the ESP32 advertising; launch BLE Keypad on the Edge. It scans for the ESP32 and pairs to its custom GATT service.
5. Tap a letter or Print Screen on the Edge screen.

If Windows does not show the device, open the serial monitor at **115200 baud** and check for `Advertising ESP32S3-Keyboard`. The messages `BLE initialization failed`, `GATT server start failed`, or `BLE advertising start failed` identify which startup step failed. If advertising started but Windows still does not list the keyboard, check **Settings → Bluetooth & devices → Devices → Bluetooth devices discovery** and select **Advanced**, then scan again.

If Windows shows the device but does not pair, remove any old `ESP32S3-Keyboard` entry under **Settings → Bluetooth & devices**, then power-cycle the ESP32 and add it again as a Bluetooth keyboard. The sketch enables Just Works bonding with LE Secure Connections. First test Windows pairing with the Garmin disconnected; after it works, reconnect the Garmin so both links can be checked together.

The Connect IQ app must remain in the foreground to send commands. The first version auto-scans for the advertised name `ESP32S3-Keyboard`; if you change the name in the sketch, change `ESP_NAME` in the Monkey C app too.

This source is a prototype. Core 4.x rewrote the BLE API and its documentation warns that the API may still change, so keep the selected core version fixed for reproducible builds. The sketch still needs to be compiled in the user's Arduino IDE and tried with the actual ESP32 board and Edge 1040; simultaneous Garmin and Windows BLE connections depend on the board's Bluetooth stack and should be verified on hardware.


