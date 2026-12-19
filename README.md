# Garmin Edge 1040 BLE Keypad for MyWhoosh (v1.0.0) – ESP32-S3 dual-BLE bridge with Bluetooth HID keyboard support for Windows, iOS and Android.

> **Language / Sprache:** **English (`README.md`)** | [Deutsch (`README_DE.md`)](README_DE.md)  
> **End-User Guide (PDF):** [English (`MyWhoosh_BLE_Bridge_Summary.pdf`)](MyWhoosh_BLE_Bridge_Summary.pdf) | [Deutsch (`MyWhoosh_BLE_Bridge_Zusammenfassung_DE.pdf`)](MyWhoosh_BLE_Bridge_Zusammenfassung_DE.pdf)  
> **No-IDE Installation (PDF):** [English (`MyWhoosh_BLE_Bridge_Installation_Guide.pdf`)](MyWhoosh_BLE_Bridge_Installation_Guide.pdf) | [Deutsch (`MyWhoosh_BLE_Bridge_Installation_ohne_IDE_DE.pdf`)](MyWhoosh_BLE_Bridge_Installation_ohne_IDE_DE.pdf)  
> **Latency & Performance (PDF):** [English (`MyWhoosh_BLE_Bridge_Latency_Optimization.pdf`)](MyWhoosh_BLE_Bridge_Latency_Optimization.pdf) | [Deutsch (`MyWhoosh_BLE_Bridge_Latenz_Optimierung_DE.pdf`)](MyWhoosh_BLE_Bridge_Latenz_Optimierung_DE.pdf)

Wireless dual-BLE bridge powered by a **LILYGO T-Dongle-S3 (ESP32-S3)** connecting a **Garmin Edge 1040** (Connect IQ app **BLE Keypad**) to a host device (**Windows**, **iOS/iPadOS**, or **Android**)—for example, to control **MyWhoosh** directly from your bike computer on the handlebars.

The ESP32-S3 operates simultaneously as:
- **GATT Command Server** for the Garmin Edge (without intrusive OS-level pairing prompts on the Garmin)
- **BLE HID Keyboard** (`ESP32S3-Keyboard`, via `NimBLE-Arduino`) with bonding & encryption for Windows, iOS/iPadOS, and Android

---

## Table of Contents

- [Features](#features)
- [Project Structure](#project-structure)
- [Usage on the Garmin Edge 1040](#usage-on-the-garmin-edge-1040)
- [Controls & Indicators on the LILYGO T-Dongle-S3](#controls--indicators-on-the-lilygo-t-dongle-s3)
- [BLE Protocol](#ble-protocol)
- [Build & Installation](#build--installation)
- [Pairing & Practical Tips](#pairing--practical-tips)

---

## Features

- **6 customizable action buttons (`Key 1` – `Key 6`)** on the Edge 1040:
  - Configurable output character: `A–Z` or `0–9`
  - Custom button label (up to 10 characters)
  - Default mapping: Button 1 sends `2` with label `Wave` (MyWhoosh wave gesture); Buttons 2–6 default to `B`–`F` (`MW 2`–`MW 6`)
- **Dedicated `PRINT SCREEN` button** for platform-specific screenshots (`Win+PrintScreen` on Windows, `Cmd+Shift+3` on iOS/iPadOS, or `PrintScreen` on Android)
- **Full on-device configuration on the Edge 1040** (no Connect IQ Store re-publish required for changes):
  - *Garmin Keys (`Garmin Tasten`)*: Edit output character (`TextPicker`) and button label (built-in touch keyboard)
  - *Dongle Setup*:
    - **Host BLE** (`ON`/`OFF`): Disconnect or re-enable the HID host connection on demand (e.g., to bring back the on-screen keyboard on iOS/iPadOS while keeping the Garmin connected)
    - **MAC-Lock** (`ON`/`OFF`): Permanently lock the dongle to the MAC address of the currently connected Garmin Edge
    - **Screenshot Target OS**: Cycle between `WINDOWS`, `iOS / iPadOS`, and `ANDROID`
    - **Key Queue (`1–8`)**: Maximum buffer size for rapid consecutive key presses
- **Live status & visual feedback on the dongle**:
  - `0.96" ST7735` TFT display (`160×80`) showing firmware version, connection state, target OS, queue size, MAC-Lock status, key-press banners (900 ms), and an auto-scrolling MyWhoosh logo (starts 3 s after both devices connect)
  - `APA102` RGB LED for quick at-a-glance status recognition
  - Persistent storage of `MAC-Lock`, `Target OS`, and `Queue Length` in ESP32 flash (`Preferences`)

---

## Project Structure

```text
GarminBleKeypad/
├── platformio.ini                              # PlatformIO configuration (Env: T-Dongle-S3)
├── boards/
│   ├── dongles3.json                           # Active board definition (LilyGo T-Dongle-S3)
│   ├── dongles3-dual.json
│   └── dongles3-plus.json
├── esp32/
│   └── EdgeBleKeyboard/
│       ├── EdgeBleKeyboard.ino                 # ESP32-S3 NimBLE + ST7735 display firmware
│       └── mywhoosh_logo.h                     # 160x80 RGB565 bitmap for the TFT display
├── manifest.xml                                # Connect IQ manifest (edge1040, minApiLevel 3.1.0)
├── monkey.jungle                               # Connect IQ build configuration
├── source/
│   ├── BleKeypadApp.mc                         # BLE scanning, GATT write queue & app logic
│   ├── KeypadView.mc                           # Main view (status bar, Print Screen, 6 buttons)
│   ├── KeypadSettingsView.mc                   # Key configuration & touch label editor
│   └── DongleSettingsView.mc                   # Main settings menu & Dongle Setup view
├── resources/
│   ├── properties/properties.xml               # Default values for keys, labels & dongle settings
│   ├── settings/settings.xml                   # Garmin Connect IQ app settings
│   ├── strings/strings.xml                     # UI strings & app title
│   └── drawables/                              # Launcher icon
├── firmware/                                   # Pre-built binaries for no-IDE installation
│   ├── EdgeBleKeyboard_v1.0.0_ESP32S3_0x0.bin       # Full all-in-one image (at 0x0) for LILYGO T-Dongle-S3
│   └── GarminBleKeypad_v1.0.0_Edge1040.prg          # Pre-built Connect IQ app for Garmin Edge 1040
├── VERSION                                     # Current project version (1.0.0)
├── README.md                                   # English documentation
├── README_DE.md                                # German documentation
├── MyWhoosh_BLE_Bridge_Summary.pdf             # English end-user guide (PDF)
├── MyWhoosh_BLE_Bridge_Zusammenfassung_DE.pdf  # German end-user guide (PDF)
├── MyWhoosh_BLE_Bridge_Installation_Guide.pdf      # English no-IDE installation guide (PDF)
├── MyWhoosh_BLE_Bridge_Installation_ohne_IDE_DE.pdf # German no-IDE installation guide (PDF)
├── MyWhoosh_BLE_Bridge_Latency_Optimization.pdf    # English latency & performance overview (PDF)
└── MyWhoosh_BLE_Bridge_Latenz_Optimierung_DE.pdf   # German latency & performance overview (PDF)
```

---

## Usage on the Garmin Edge 1040

*(Note: The on-screen Connect IQ UI labels are currently in German as shown in parentheses below.)*

1. **Main Screen (`KeypadView`)**:
   - **Top Status Bar**: Displays the connection status (`BLE nicht verbunden` / disconnected, `BLE verbunden` / connected, `Host getrennt` / host disabled) and the last command status. **Tap the top status bar** (or press the physical Menu button) to open the settings menu.
   - **`PRINT SCREEN`**: Triggers the screenshot shortcut matching the selected target OS.
   - **6 Action Buttons**: Each sends its configured character (`A–Z` / `0–9`) to the ESP32-S3.
2. **Settings → `Garmin Tasten` (Garmin Keys)**:
   - Tap the desired button (`1`–`6`).
   - **Output Character (`Sendezeichen`)**: Pick a single character (`A–Z` or `0–9`) via the system text picker.
   - **Label (`Beschriftung`)**: Enter a custom label (up to 10 characters) using the built-in touch keyboard and tap `OK` to save.
3. **Settings → `Dongle Setup`**:
   - **Host BLE**: Toggles HID advertising / the host keyboard connection (`EIN` / `AUS`).
   - **MAC-Lock**: Locks or unlocks the dongle to the current Garmin Edge's MAC address.
   - **Screenshot Target OS (`Screenshot Ziel-OS`)**: Cycles through `WINDOWS`, `iOS / iPadOS`, and `ANDROID`.
   - **Key Queue (`Tasten-Queue 1–8`)**: Tap the left side (`-`) to decrease or the right side (`+`) to increase the queue size.

> **Important:** The Connect IQ app must remain in the foreground on the Edge 1040 to send BLE commands. Upon connecting, the app automatically synchronizes its saved Dongle Setup preferences to the ESP32-S3.

---

## Controls & Indicators on the LILYGO T-Dongle-S3

### Hardware Pinout (in `EdgeBleKeyboard.ino`)

| Component | Pins |
| :--- | :--- |
| **ST7735 TFT (160×80)** | `CS=4`, `DC=2`, `RST=1`, `MOSI=3`, `SCLK=5`, `BL=38` |
| **BOOT Button** | `GPIO 0` (`INPUT_PULLUP`, hardware interrupt driven) |
| **APA102 RGB LED** | `DI=40`, `CI=39` |

### BOOT Button (`GPIO 0`)

| Press Duration | Action | Behavior |
| :--- | :--- | :--- |
| **Short (`< 400 ms`)** | Toggle view | Switches manually between the status screen and the scrolling MyWhoosh logo. |
| **Medium (`400 ms` – `< 4 s`)** | Cycle Target OS | Cycles through `Windows`, `iOS`, and `Android` and saves the selection to flash. |
| **Long (`>= 4 s`, hold)** | Reset MAC-Lock | Clears the stored Garmin MAC from flash, disconnects any active Garmin, and allows all Garmin devices again. |

### RGB LED Status

| Color | Meaning |
| :--- | :--- |
| **Orange** | Waiting for connections (neither Garmin nor Host connected) |
| **Light Blue** | One device connected (either Garmin only or Host only) |
| **Green** | Both Garmin **and** Host connected — ready to use |
| **Brief Flash** | Visual confirmation on key press (`WAVE!`, `SHOT`, `KEY`) or setting change |

---

## BLE Protocol

- **Advertised Device Name:** `ESP32S3-Keyboard`
- **Command Service UUID:** `f3641400-00b0-4240-ba50-05ca45bf8abc`
- **Command Characteristic UUID:** `f3641401-00b0-4240-ba50-05ca45bf8abc` (`WRITE | WRITE_NR`)

| Command (Hex) | Parameter | Description |
| :--- | :--- | :--- |
| `0x01` | `[ASCII]` | Sends a character (`A–Z` with Shift `0x02`, `a–z`, `0–9`, or Space) via BLE HID. |
| `0x02` | – | Triggers a screenshot according to the active Target OS (see table below). |
| `0x03` | `[mode]` *(optional)* | Control MAC-Lock: `0x00` = Off, `0x01` = On (saves current Garmin MAC), `0x02`/omitted = Toggle. |
| `0x04` | `[os]` | Set Target OS: `0` = Windows, `1` = iOS/iPadOS, `2` = Android. |
| `0x05` | `[len]` | Set maximum key queue length (`1` to `8`). |
| `0x06` | `[mode]` *(optional)* | Control Host BLE: `0x00` = Off (disconnect host), `0x01` = On, `0x02`/omitted = Toggle. |

### Platform-Specific Screenshot Shortcuts (Command `0x02`)

| Target OS | Key Combination | HID Usage / Modifier |
| :--- | :--- | :--- |
| **Windows** (`0`) | `Win + Print Screen` | Usage `0x46` / Modifier `0x08` |
| **iOS / iPadOS** (`1`) | `Cmd + Shift + 3` | Usage `0x20` / Modifier `0x0A` |
| **Android** (`2`) | `Print Screen` | Usage `0x46` / Modifier `0x00` |

### Note on Keyboard Layouts

BLE HID transmits **Keyboard Usage Codes** rather than raw ASCII characters. Uppercase letters `A–Z` are sent with Shift (`0x02`); the active keyboard layout on the host OS (e.g., QWERTZ vs. QWERTY for `Y`/`Z`) determines the final character typed.

---

## Build & Installation

### Option A: Quick Installation Without an IDE (Pre-Built Binaries)

Pre-built binaries are included in [`firmware/`](firmware/)—see the step-by-step PDF guide ([English](MyWhoosh_BLE_Bridge_Installation_Guide.pdf) | [Deutsch](MyWhoosh_BLE_Bridge_Installation_ohne_IDE_DE.pdf)):

1. **Flash the LILYGO T-Dongle-S3 (directly in Chrome / Edge):**
   - Hold the tiny **`BOOT` button** on the dongle, plug it into a USB port, then release the button.
   - Open **[Espressif ESPTool-JS](https://espressif.github.io/esptool-js/)** (or [Adafruit WebSerial ESPTool](https://adafruit.github.io/Adafruit_WebSerial_ESPTool/)) in Chrome/Edge and click `Connect`.
   - Set the flash address to **`0x0`**, select [`firmware/EdgeBleKeyboard_v1.0.0_ESP32S3_0x0.bin`](firmware/EdgeBleKeyboard_v1.0.0_ESP32S3_0x0.bin), and click `Program`. Unplug and replug the dongle once finished.
2. **Copy the Garmin Edge 1040 App:**
   - Connect your Edge 1040 via USB and copy [`firmware/GarminBleKeypad_v1.0.0_Edge1040.prg`](firmware/GarminBleKeypad_v1.0.0_Edge1040.prg) directly into **`GARMIN/APPS/`**.

---

### Option B: Build from Source (for Developers)

#### 1. ESP32-S3 Firmware (PlatformIO)

The project is configured for **PlatformIO** ([`platformio.ini`](platformio.ini), environment `T-Dongle-S3`, board [`boards/dongles3.json`](boards/dongles3.json)).

Required libraries (fetched automatically by PlatformIO):
- `adafruit/Adafruit GFX Library @ ^1.11.11`
- `adafruit/Adafruit ST7735 and ST7789 Library @ ^1.10.4`
- `h2zero/NimBLE-Arduino @ ^2.6.0`

Build, flash, and open the serial monitor:

```bash
pio run
pio run -t upload
pio device monitor -b 115200
```

> Note: [`platformio.ini`](platformio.ini) sets `build_cache_dir = C:\pio-cache` — adjust or remove this line as needed for your local setup.

#### 2. Garmin Connect IQ App (`edge1040`)

Requires the **Garmin Connect IQ SDK** (e.g., via the official Monkey C extension in VS Code).

1. Open the project in VS Code and select `edge1040` as the target device ([`manifest.xml`](manifest.xml)).
2. Build the app for your device using your personal developer key (`developer_key*`, excluded via `.gitignore`) via **Build for Device**.
3. Copy the generated `.prg` file over USB to the `GARMIN/APPS/` folder on your Edge 1040.

---

## Pairing & Practical Tips

1. **Host Pairing (Windows / iOS / Android)**:
   - Plug the LILYGO T-Dongle-S3 into any USB port or USB power adapter.
   - Open Bluetooth settings on your host device and pair with `ESP32S3-Keyboard` (Just Works bonding with LE Secure Connections; confirm the *Bluetooth Pairing Request* dialog on iOS/iPadOS).
   - **Single active host at a time:** Before switching to a different host device, disconnect Bluetooth on the previous host or turn `Host BLE` off first.
2. **Garmin Connection**:
   - Launch the **BLE Keypad** Connect IQ app on your Edge 1040.
   - The app automatically scans for `ESP32S3-Keyboard` / the Command Service UUID and connects directly.
3. **Setting up MAC-Lock safely**:
   - First make sure your own Garmin Edge is connected (ideally press any key once so the dongle uniquely identifies your Edge vs. the host).
   - Then enable **Dongle Setup → MAC-Lock**. To unlock later, toggle it off in the app or hold the physical `BOOT` button on the dongle for **4 seconds**.
4. **Troubleshooting**:
   - If `ESP32S3-Keyboard` does not appear on Windows: check the serial monitor at `115200` baud (`ESP32S3-Keyboard v1.0.0 gestartet`) and set *Bluetooth devices discovery* to **Advanced** in Windows Bluetooth settings.
   - If re-pairing fails: remove the existing `ESP32S3-Keyboard` entry in your host's Bluetooth settings, unplug and re-plug the ESP32-S3, and pair again.
