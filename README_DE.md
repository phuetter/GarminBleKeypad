# Garmin BLE Keypad + ESP32-S3 (MyWhoosh BLE Bridge) — v1.0.0

> **Language / Sprache:** [English (`README.md`)](README.md) | **Deutsch (`README_DE.md`)**  
> **End-User Guide (PDF):** [English (`MyWhoosh_BLE_Bridge_Summary.pdf`)](MyWhoosh_BLE_Bridge_Summary.pdf) | [Deutsch (`MyWhoosh_BLE_Bridge_Zusammenfassung_DE.pdf`)](MyWhoosh_BLE_Bridge_Zusammenfassung_DE.pdf)  
> **Installation ohne IDE (PDF):** [English (`MyWhoosh_BLE_Bridge_Installation_Guide.pdf`)](MyWhoosh_BLE_Bridge_Installation_Guide.pdf) | [Deutsch (`MyWhoosh_BLE_Bridge_Installation_ohne_IDE_DE.pdf`)](MyWhoosh_BLE_Bridge_Installation_ohne_IDE_DE.pdf)  
> **Latenz & Performance (PDF):** [English (`MyWhoosh_BLE_Bridge_Latency_Optimization.pdf`)](MyWhoosh_BLE_Bridge_Latency_Optimization.pdf) | [Deutsch (`MyWhoosh_BLE_Bridge_Latenz_Optimierung_DE.pdf`)](MyWhoosh_BLE_Bridge_Latenz_Optimierung_DE.pdf)

Kabellose Dual-BLE-Bridge auf Basis eines **LILYGO T-Dongle-S3 (ESP32-S3)** zwischen einem **Garmin Edge 1040** (Connect IQ App **BLE Keypad**) und einem Host-Gerät (**Windows**, **iOS/iPadOS** oder **Android**), z. B. zur Steuerung von **MyWhoosh** direkt vom Fahrradcomputer aus.

Der ESP32-S3 arbeitet gleichzeitig als:
- **GATT-Command-Server** für den Garmin Edge (ohne störendes OS-Pairing auf Garmin-Seite)
- **BLE-HID-Tastatur** (`ESP32S3-Keyboard`, über `NimBLE-Arduino`) mit Bonding & Verschlüsselung für Windows, iOS/iPadOS und Android

---

## Inhaltsverzeichnis

- [Funktionsumfang](#funktionsumfang)
- [Projektstruktur](#projektstruktur)
- [Bedienung auf dem Garmin Edge 1040](#bedienung-auf-dem-garmin-edge-1040)
- [Bedienung & Anzeigen am LILYGO T-Dongle-S3](#bedienung--anzeigen-am-lilygo-t-dongle-s3)
- [BLE-Protokoll](#ble-protokoll)
- [Build & Installation](#build--installation)
- [Kopplung & Praxishinweise](#kopplung--praxishinweise)

---

## Funktionsumfang

- **6 frei belegbare Tasten (`Taste 1` – `Taste 6`)** auf dem Edge 1040:
  - Sendbares Zeichen: `A–Z` oder `0–9`
  - Eigene Tastenbeschriftung (bis 10 Zeichen)
  - Standardbelegung: Taste 1 sendet `2` mit Label `Wave` (MyWhoosh-Winken), Tasten 2–6 standardmäßig `B`–`F` (`MW 2`–`MW 6`)
- **Fester `PRINT SCREEN`-Button** für plattformabhängige Screenshots (`Win+Druck`, `Cmd+Shift+3` unter iOS/iPadOS oder `Druck` unter Android)
- **Konfiguration direkt auf dem Edge 1040** (kein Connect IQ Store-Re-Publish für Änderungen nötig):
  - *Garmin Tasten*: Zeichen (`TextPicker`) und Beschriftung (integrierte Touch-Tastatur) bearbeiten
  - *Dongle Setup*:
    - **Host BLE** (`EIN`/`AUS`): HID-Verbindung zum Host gezielt trennen/aktivieren (z. B. um unter iOS/iPadOS die Bildschirmtastatur wieder einzublenden, während der Garmin verbunden bleibt)
    - **MAC-Lock** (`EIN`/`AUS`): Dongle dauerhaft auf die MAC-Adresse des aktuellen Garmin Edge sperren
    - **Screenshot Ziel-OS**: Umschaltung zwischen `WINDOWS`, `iOS / iPadOS` und `ANDROID`
    - **Tasten-Queue (`1–8`)**: Maximale Puffergröße für schnelle Eingaben
- **Live-Status & Feedback am Dongle**:
  - `0,96" ST7735`-TFT-Display (`160×80`) mit Verbindungsstatus, Ziel-OS, Queue-Größe, MAC-Lock-Status, Tastendruck-Bannern (900 ms) und automatisch scrollendem MyWhoosh-Logo (3 s nach vollständiger Verbindung)
  - `APA102`-RGB-LED zur schnellen Statuserkennung
  - Persistente Speicherung von `MAC-Lock`, `Ziel-OS` und `Queue-Länge` im ESP32-Flash (`Preferences`)

---

## Projektstruktur

```text
GarminBleKeypad/
├── platformio.ini                         # PlatformIO-Konfiguration (Env: T-Dongle-S3)
├── boards/
│   ├── dongles3.json                      # Verwendete Board-Definition (LilyGo T-Dongle-S3)
│   ├── dongles3-dual.json
│   └── dongles3-plus.json
├── esp32/
│   └── EdgeBleKeyboard/
│       ├── EdgeBleKeyboard.ino            # Aktive ESP32-S3 NimBLE + Display-Firmware
│       └── mywhoosh_logo.h                # 160x80 RGB565-Bitmap für das TFT-Display
├── manifest.xml                           # Connect IQ Manifest (edge1040, minApiLevel 3.1.0)
├── monkey.jungle                          # Connect IQ Build-Konfiguration
├── source/
│   ├── BleKeypadApp.mc                    # BLE-Scanning, GATT-Write-Queue & App-Logik
│   ├── KeypadView.mc                      # Hauptansicht (Status, Print Screen, 6 Tasten)
│   ├── KeypadSettingsView.mc              # Tasten-Konfiguration & Touch-Label-Editor
│   └── DongleSettingsView.mc              # Hauptmenü & Dongle-Setup-Ansicht
├── resources/
│   ├── properties/properties.xml          # Standardwerte für Tasten & Labels
│   ├── settings/settings.xml              # Garmin-App-Einstellungen (Connect IQ)
│   ├── strings/strings.xml                # Beschriftungen
│   └── drawables/                         # Launcher-Icon
├── firmware/                              # Fertige Binaries zur Installation ohne IDE
│   ├── EdgeBleKeyboard_v1.0.0_ESP32S3_0x0.bin  # Komplett-Image (ab 0x0) für LILYGO T-Dongle-S3
│   └── GarminBleKeypad_v1.0.0_Edge1040.prg     # Fertige Connect IQ App für Garmin Edge 1040
├── VERSION                                # Aktuelle Projektversion (1.0.0)
├── README.md                              # Englische Dokumentation
├── README_DE.md                           # Deutsche Dokumentation
├── MyWhoosh_BLE_Bridge_Summary.pdf        # Englisches Benutzerhandbuch (PDF)
├── MyWhoosh_BLE_Bridge_Zusammenfassung_DE.pdf # Deutsches Benutzerhandbuch (PDF)
├── MyWhoosh_BLE_Bridge_Installation_Guide.pdf     # Englische Installationsanleitung ohne IDE (PDF)
├── MyWhoosh_BLE_Bridge_Installation_ohne_IDE_DE.pdf # Deutsche Installationsanleitung ohne IDE (PDF)
├── MyWhoosh_BLE_Bridge_Latency_Optimization.pdf   # Englische Latenz- & Performance-Übersicht (PDF)
└── MyWhoosh_BLE_Bridge_Latenz_Optimierung_DE.pdf  # Deutsche Latenz- & Performance-Übersicht (PDF)
```

---

## Bedienung auf dem Garmin Edge 1040

1. **Hauptansicht (`KeypadView`)**:
   - **Obere Statuszeile**: Zeigt den Verbindungsstatus (`BLE nicht verbunden`, `BLE verbunden`, `Host getrennt`) sowie den letzten Status-Text. Ein **Tipp auf die obere Statuszeile** (oder die Menü-Taste) öffnet das Einstellungsmenü.
   - **`PRINT SCREEN`**: Löst den für das gewählte Ziel-OS passenden Screenshot-Shortcut aus.
   - **6 Tasten-Buttons**: Senden jeweils das konfigurierte Zeichen (`A–Z` / `0–9`) an den ESP32-S3.
2. **Einstellungen → `Garmin Tasten`**:
   - Gewünschte Taste (`1`–`6`) antippen.
   - **Sendezeichen**: Über den System-Text-Picker ein Zeichen (`A–Z` oder `0–9`) wählen.
   - **Beschriftung**: Über die integrierte Touch-Tastatur einen Namen mit bis zu 10 Zeichen eingeben und mit `OK` speichern.
3. **Einstellungen → `Dongle Setup`**:
   - **Host BLE**: Schaltet das HID-Advertising/die Host-Verbindung um (`EIN`/`AUS`).
   - **MAC-Lock**: Sperrt/entsperrt den Dongle auf die aktuelle Garmin-MAC.
   - **Screenshot Ziel-OS**: Wechselt zyklisch zwischen `WINDOWS`, `iOS / iPadOS` und `ANDROID`.
   - **Tasten-Queue (1–8)**: Links tippen verringert (`-`), rechts tippen erhöht (`+`) die Queue-Größe.

> **Hinweis:** Die Connect IQ App muss auf dem Edge im Vordergrund bleiben, um BLE-Befehle senden zu können. Beim Verbindungsaufbau synchronisiert die App ihre gespeicherten Dongle-Einstellungen automatisch an den ESP32-S3.

---

## Bedienung & Anzeigen am LILYGO T-Dongle-S3

### Hardware-Belegung (in `EdgeBleKeyboard.ino`)

| Komponente | Pins |
| :--- | :--- |
| **ST7735 TFT (160×80)** | `CS=4`, `DC=2`, `RST=1`, `MOSI=3`, `SCLK=5`, `BL=38` |
| **BOOT-Taster** | `GPIO 0` (`INPUT_PULLUP`, Interrupt-gesteuert) |
| **APA102 RGB-LED** | `DI=40`, `CI=39` |

### BOOT-Taster (`GPIO 0`)

| Druckdauer | Funktion | Reaktion |
| :--- | :--- | :--- |
| **Kurz (`< 400 ms`)** | Ansicht wechseln | Schaltet manuell zwischen Status-Screen und scrollendem MyWhoosh-Logo um. |
| **Mittel (`400 ms` – `< 4 s`)** | Ziel-OS umschalten | Wechselt zyklisch zwischen `Windows`, `iOS` und `Android` und speichert die Auswahl im Flash. |
| **Lang (`>= 4 s`, gedrückt halten)** | MAC-Lock zurücksetzen | Löscht die gespeicherte Garmin-MAC aus dem Flash, trennt ggf. den aktuellen Garmin und erlaubt wieder alle Garmin-Geräte. |

### RGB-LED-Status

| Farbe | Bedeutung |
| :--- | :--- |
| **Orange** | Warten auf Verbindungen (weder Garmin noch Host verbunden) |
| **Hellblau** | Ein Gerät verbunden (nur Garmin oder nur Host) |
| **Grün** | Garmin **und** Host verbunden |
| **Kurzes Aufleuchten** | Visuelles Feedback bei Tastendruck (`WAVE!`, `SHOT`, `KEY`) oder Einstellungsänderung |

---

## BLE-Protokoll

- **Gerätename (Advertising):** `ESP32S3-Keyboard`
- **Command Service UUID:** `f3641400-00b0-4240-ba50-05ca45bf8abc`
- **Command Characteristic UUID:** `f3641401-00b0-4240-ba50-05ca45bf8abc` (`WRITE | WRITE_NR`)

| Befehl (Hex) | Parameter | Funktion |
| :--- | :--- | :--- |
| `0x01` | `[ASCII]` | Sendet ein Zeichen (`A–Z` mit Shift `0x02`, `a–z`, `0–9` oder Leerzeichen) über BLE HID. |
| `0x02` | – | Löst je nach aktivem Ziel-OS einen Screenshot aus (siehe Tabelle unten). |
| `0x03` | `[mode]` *(optional)* | MAC-Lock steuern: `0x00` = Aus, `0x01` = Ein (speichert aktuelle Garmin-MAC), `0x02`/ohne Parameter = Toggle. |
| `0x04` | `[os]` | Ziel-OS setzen: `0` = Windows, `1` = iOS/iPadOS, `2` = Android. |
| `0x05` | `[len]` | Maximale Tasten-Queue-Länge setzen (`1` bis `8`). |
| `0x06` | `[mode]` *(optional)* | Host-BLE steuern: `0x00` = Aus (Host trennen), `0x01` = Ein, `0x02`/ohne Parameter = Toggle. |

### Plattformabhängige Screenshot-Shortcuts (Befehl `0x02`)

| Ziel-OS | Tastenkombination | HID Usage / Modifier |
| :--- | :--- | :--- |
| **Windows** (`0`) | `Win + Druck` | Usage `0x46` / Modifier `0x08` |
| **iOS / iPadOS** (`1`) | `Cmd + Shift + 3` | Usage `0x20` / Modifier `0x0A` |
| **Android** (`2`) | `Druck` (Print Screen) | Usage `0x46` / Modifier `0x00` |

### Wichtig zu Tastaturlayouts

BLE HID überträgt **Keyboard Usage Codes** und keine rohen ASCII-Zeichen. Großbuchstaben `A–Z` werden mit Shift (`0x02`) gesendet; das aktive Tastaturlayout des Host-Systems (z. B. QWERTZ vs. QWERTY bei `Y`/`Z`) bestimmt das letztlich eingegebene Zeichen.

---

## Build & Installation

### Option A: Schnellinstallation ohne IDE (Fertige Binaries)

Im Ordner [`firmware/`](firmware/) liegen vorab gebaute Dateien bereit – siehe auch die Schritt-für-Schritt-Anleitung als PDF ([Deutsch](MyWhoosh_BLE_Bridge_Installation_ohne_IDE_DE.pdf) | [Englisch](MyWhoosh_BLE_Bridge_Installation_Guide.pdf)):

1. **LILYGO T-Dongle-S3 flashen (im Browser über Chrome / Edge):**
   - Kleine **`BOOT`-Taste** am Dongle gedrückt halten, Dongle per USB einstecken und Taste loslassen.
   - Im Browser **[Espressif ESPTool-JS](https://espressif.github.io/esptool-js/)** (oder [Adafruit WebSerial ESPTool](https://adafruit.github.io/Adafruit_WebSerial_ESPTool/)) öffnen und per `Connect` verbinden.
   - Flash-Adresse auf **`0x0`** stellen, [`firmware/EdgeBleKeyboard_v1.0.0_ESP32S3_0x0.bin`](firmware/EdgeBleKeyboard_v1.0.0_ESP32S3_0x0.bin) auswählen und mit `Program` flashen. Danach Dongle kurz abziehen und wieder einstecken.
2. **Garmin Edge 1040 App kopieren:**
   - Edge 1040 per USB anschließen und [`firmware/GarminBleKeypad_v1.0.0_Edge1040.prg`](firmware/GarminBleKeypad_v1.0.0_Edge1040.prg) direkt in den Ordner **`GARMIN/APPS/`** kopieren.

---

### Option B: Selbst kompilieren (für Entwickler)

#### 1. ESP32-S3 Firmware (PlatformIO)

Das Projekt ist für **PlatformIO** konfiguriert ([`platformio.ini`](platformio.ini), Environment `T-Dongle-S3`, Board [`boards/dongles3.json`](boards/dongles3.json)).

Verwendete Bibliotheken (werden automatisch über PlatformIO geladen):
- `adafruit/Adafruit GFX Library @ ^1.11.11`
- `adafruit/Adafruit ST7735 and ST7789 Library @ ^1.10.4`
- `h2zero/NimBLE-Arduino @ ^2.6.0`

Kompilieren, flashen und seriellen Monitor öffnen:

```bash
pio run
pio run -t upload
pio device monitor -b 115200
```

> Hinweis: In [`platformio.ini`](platformio.ini) ist `build_cache_dir = C:\pio-cache` gesetzt – bei Bedarf an die eigene Umgebung anpassen oder entfernen.

#### 2. Garmin Connect IQ App (`edge1040`)

Voraussetzung ist das **Garmin Connect IQ SDK** (z. B. über die Monkey C Extension in VS Code).

1. Projekt in VS Code öffnen und als Zielgerät `edge1040` wählen ([`manifest.xml`](manifest.xml)).
2. App mit eigenem Entwicklerschlüssel (`developer_key*`, per `.gitignore` ausgeschlossen) für das Gerät bauen (**Build for Device**).
3. Die erzeugte `.prg`-Datei per USB in den Ordner `GARMIN/APPS/` auf dem Edge 1040 kopieren.

---

## Kopplung & Praxishinweise

1. **Host-Pairing (Windows / iOS / Android)**:
   - Den LILYGO T-Dongle-S3 mit Strom versorgen.
   - Auf dem Endgerät nach Bluetooth-Geräten suchen und `ESP32S3-Keyboard` koppeln (Just Works Bonding mit LE Secure Connections; unter iOS/iPadOS die *Bluetooth-Kopplungsanforderung* bestätigen).
   - **Nur ein Host gleichzeitig:** Beim Wechsel auf ein anderes Host-Gerät Bluetooth am vorherigen Host trennen oder `Host BLE` vorab deaktivieren.
2. **Garmin-Verbindung**:
   - Auf dem Edge 1040 die Connect IQ App **BLE Keypad** starten.
   - Die App scannt automatisch nach `ESP32S3-Keyboard` bzw. der Command-Service-UUID und verbindet sich direkt.
3. **MAC-Lock sicher einrichten**:
   - Zuerst sicherstellen, dass der richtige Garmin Edge verbunden ist (und idealerweise einmal eine Taste senden, damit der Dongle ihn eindeutig vom Host unterscheidet).
   - Danach in **Dongle Setup → MAC-Lock** aktivieren. Zum Entsperren entweder erneut in der App umschalten oder die `BOOT`-Taste am Dongle **4 Sekunden** gedrückt halten.
4. **Fehlersuche**:
   - Taucht `ESP32S3-Keyboard` unter Windows nicht auf: seriellen Monitor mit `115200` Baud prüfen (`NimBLE Advertising ESP32S3-Keyboard gestartet`) und in den Windows-Bluetooth-Einstellungen unter *Bluetooth-Geräteerkennung* auf **Erweitert** umstellen.
   - Schlägt ein erneutes Pairing fehl: alten `ESP32S3-Keyboard`-Eintrag auf dem Host entfernen, ESP32-S3 neu starten und erneut koppeln.
