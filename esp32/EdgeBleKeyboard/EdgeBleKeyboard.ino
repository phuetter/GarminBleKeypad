/*
 * MyWhoosh BLE Bridge — Firmware v1.0.0
 * Hardware: LILYGO T-Dongle-S3 (ESP32-S3 + ST7735 160x80 TFT + APA102 LED)
 * Rolle: Dual-BLE-Peripheral (NimBLE 2.6.x)
 *   1) BLE-HID-Tastatur fuer Windows / iOS / Android
 *   2) GATT-Command-Server fuer Garmin Edge 1040 (Connect IQ)
 */
#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <Preferences.h>
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <HIDTypes.h>
#include <driver/gpio.h>
#include <esp_timer.h>
#include "mywhoosh_logo.h"

#ifndef FW_VERSION
#define FW_VERSION "1.0.0"
#endif

// === Hardware-Pins (LILYGO T-Dongle-S3) ===
#define TFT_CS      4
#define TFT_DC      2
#define TFT_RST     1
#define TFT_MOSI    3
#define TFT_SCLK    5
#define TFT_BL     38

#ifndef BOOT_PIN
#define BOOT_PIN    0
#endif

#define LED_DI_PIN 40
#define LED_CI_PIN 39

#define SCREEN_W    MYWHOOSH_LOGO_WIDTH
#define SCREEN_H    MYWHOOSH_LOGO_HEIGHT
#define MAC_STR_LEN 18

// === BLE-Konstanten & Timing ===
static const char* DEVICE_NAME          = "ESP32S3-Keyboard";
static const char* COMMAND_SERVICE_UUID = "f3641400-00b0-4240-ba50-05ca45bf8abc";
static const char* COMMAND_CHAR_UUID    = "f3641401-00b0-4240-ba50-05ca45bf8abc";

#define KEY_QUEUE_MAX_LIMIT   8
#define HID_KEY_HOLD_MS      10   // Key-Down erfolgt sofort bei 0 ms; 10 ms Hold fuer sichere Spiel-Erkennung
#define HID_KEY_GAP_MS        3   // Kurze Pause fuer schnelle Mehrfach-Eingaben

// === Display, Flash & BLE-Objekte ===
static SPIClass tftSPI(FSPI);
static Adafruit_ST7735 tft(&tftSPI, TFT_CS, TFT_DC, TFT_RST);
static GFXcanvas16 canvas(SCREEN_W, SCREEN_H); // Flackerfreier Offscreen-Puffer (160x80)
static Preferences prefs;

static NimBLEServer* pServer = nullptr;
static NimBLEHIDDevice* hid = nullptr;
static NimBLECharacteristic* keyboardInput = nullptr;

// === Gemeinsamer Verbindungs- & Konfigurationsstatus (Core 0 BLE <-> Core 1 Loop) ===
enum TargetOS : uint8_t { OS_WINDOWS = 0, OS_IOS = 1, OS_ANDROID = 2 };

static portMUX_TYPE stateMux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool hostConnected      = false;
static volatile bool garminConnected    = false;
static volatile bool hostBleEnabled     = true;
static volatile bool macLockEnabled     = false;
static volatile TargetOS targetOS       = OS_WINDOWS;
static volatile uint8_t maxQueueLen     = 8;

static volatile uint16_t currentHostHandle   = BLE_HS_CONN_HANDLE_NONE;
static volatile uint16_t currentGarminHandle = BLE_HS_CONN_HANDLE_NONE;

static char savedGarminMac[MAC_STR_LEN]   = "";
static char currentGarminMac[MAC_STR_LEN] = "";
static char currentHostMac[MAC_STR_LEN]   = "";

// Verzoegerte Flash-Speicherung im Hauptloop (blockiert niemals BLE-Callbacks)
static volatile bool nvsSaveMacPending   = false;
static volatile bool nvsSaveOsPending    = false;
static volatile bool nvsSaveQueuePending = false;

static volatile bool displayNeedsUpdate = true;
static volatile bool restartAdvNeeded   = false;

// === UI- & Banner-Status ===
static bool showingLogo = false;
static uint32_t bothConnectedTimestamp = 0;
static int logoScrollX = 0;
static uint32_t lastScrollStep = 0;

static portMUX_TYPE feedbackMux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool feedbackPending = false;
static uint8_t feedbackType = 0;
static char feedbackChar = 0;
static char feedbackCustomText[24] = "";

static bool feedbackActive = false;
static uint8_t activeFeedbackType = 0;
static char activeFeedbackChar = 0;
static char activeFeedbackText[24] = "";
static uint32_t feedbackEndTime = 0;
static volatile uint32_t lastKeyActivityMs = 0;

static bool statusBannerActive = false;
static uint32_t statusBannerEndTime = 0;

// === Hilfsfunktionen ===
static inline uint32_t nowMs() {
  return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

static const char* getOsShortName(uint8_t os) {
  if (os == OS_IOS) return "iOS";
  if (os == OS_ANDROID) return "AND";
  return "WIN";
}

static const char* getOsFullName(uint8_t os) {
  if (os == OS_IOS) return "iOS (Cmd+Shift+3)";
  if (os == OS_ANDROID) return "Android (Druck)";
  return "Windows (Win+Druck)";
}

static void formatPeerMac(const NimBLEAddress& addr, char out[MAC_STR_LEN]) {
  const uint8_t* v = addr.getVal();
  snprintf(out, MAC_STR_LEN, "%02x:%02x:%02x:%02x:%02x:%02x",
           v[5], v[4], v[3], v[2], v[1], v[0]);
}

static void queueFeedback(uint8_t type, char ch, const char* customText = nullptr) {
  portENTER_CRITICAL(&feedbackMux);
  feedbackType = type;
  feedbackChar = ch;
  if (customText != nullptr) {
    snprintf(feedbackCustomText, sizeof(feedbackCustomText), "%s", customText);
  } else {
    feedbackCustomText[0] = '\0';
  }
  feedbackPending = true;
  portEXIT_CRITICAL(&feedbackMux);
}

// === BOOT-Taster per Hardware-Interrupt (IRAM- & Dual-Core-sicher) ===
static portMUX_TYPE btnMux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool btnIsDown = false;
static volatile uint32_t btnDownTime = 0;
static volatile uint32_t btnReleaseDuration = 0;
static volatile bool btnReleasedEvent = false;
static bool btnLongResetTriggered = false;

static void IRAM_ATTR onBootButtonChange() {
  uint32_t now = (uint32_t)(esp_timer_get_time() / 1000ULL);
  int level = gpio_get_level((gpio_num_t)BOOT_PIN);
  portENTER_CRITICAL_ISR(&btnMux);
  if (level == 0) {
    if (!btnIsDown && (uint32_t)(now - btnDownTime) > 25U) {
      btnIsDown = true;
      btnDownTime = now;
    }
  } else if (btnIsDown) {
    uint32_t dur = (uint32_t)(now - btnDownTime);
    btnIsDown = false;
    if (dur >= 25U) {
      btnReleaseDuration = dur;
      btnReleasedEvent = true;
    }
  }
  portEXIT_CRITICAL_ISR(&btnMux);
}

// === HID-Tastatur & Echtzeit-Sende-Queue ===
struct KeyEvent {
  uint8_t usage;
  uint8_t modifiers;
};
static QueueHandle_t hidQueue = nullptr;

static const uint8_t keyboardReportMap[] = {
  0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,
  0x85, 0x01,
  0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
  0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
  0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
  0xC0
};

struct KeyboardReport {
  uint8_t modifiers;
  uint8_t reserved;
  uint8_t keys[6];
};

static bool enqueueKey(uint8_t usage, uint8_t modifiers) {
  if (hidQueue == nullptr || !hostBleEnabled || !hostConnected) return false;
  if (uxQueueMessagesWaiting(hidQueue) >= maxQueueLen) return false;
  KeyEvent ev = { usage, modifiers };
  return xQueueSend(hidQueue, &ev, 0) == pdTRUE;
}

static void sendUsage(uint8_t usage, uint8_t modifiers) {
  if (!keyboardInput || !hostBleEnabled || !hostConnected) return;

  // Bewaehrter NimBLE-CCCD-Pfad: benachrichtigt ausschliesslich den abonnierten HID-Host
  KeyboardReport pressReport = { modifiers, 0, { usage, 0, 0, 0, 0, 0 } };
  keyboardInput->setValue((uint8_t*)&pressReport, sizeof(pressReport));
  keyboardInput->notify();

  vTaskDelay(pdMS_TO_TICKS(HID_KEY_HOLD_MS));

  if (hostBleEnabled && hostConnected) {
    KeyboardReport releaseReport = {};
    keyboardInput->setValue((uint8_t*)&releaseReport, sizeof(releaseReport));
    keyboardInput->notify();
  }

  vTaskDelay(pdMS_TO_TICKS(HID_KEY_GAP_MS));
}

static void hidSenderTask(void* param) {
  KeyEvent ev;
  for (;;) {
    if (xQueueReceive(hidQueue, &ev, portMAX_DELAY) == pdTRUE) {
      sendUsage(ev.usage, ev.modifiers);
    }
  }
}

static void triggerScreenshotForCurrentOS() {
  uint8_t os = (uint8_t)targetOS;
  if (os == OS_IOS)          enqueueKey(0x20, 0x0A); // Cmd + Shift + 3
  else if (os == OS_ANDROID) enqueueKey(0x46, 0x00); // Druck
  else                       enqueueKey(0x46, 0x08); // Win + Druck
}

static void queueAsciiKey(uint8_t ascii) {
  if (ascii >= 'A' && ascii <= 'Z')      enqueueKey(0x04 + (ascii - 'A'), 0x02);
  else if (ascii >= 'a' && ascii <= 'z') enqueueKey(0x04 + (ascii - 'a'), 0x00);
  else if (ascii >= '1' && ascii <= '9') enqueueKey(0x1E + (ascii - '1'), 0x00);
  else if (ascii == '0')                 enqueueKey(0x27, 0x00);
  else if (ascii == ' ')                 enqueueKey(0x2C, 0x00);
}

// === APA102 RGB-LED ===
static uint32_t lastLedPacked = 0xFFFFFFFFUL;

static void setRgbLed(uint8_t r, uint8_t g, uint8_t b, uint8_t brightness = 15) {
  uint32_t packed = ((uint32_t)r << 24) | ((uint32_t)g << 16) | ((uint32_t)b << 8) | (brightness & 0x1F);
  if (packed == lastLedPacked) return;
  lastLedPacked = packed;

  auto sendByte = [](uint8_t val) {
    for (int i = 7; i >= 0; i--) {
      digitalWrite(LED_DI_PIN, (val >> i) & 0x01);
      digitalWrite(LED_CI_PIN, HIGH);
      digitalWrite(LED_CI_PIN, LOW);
    }
  };
  for (int i = 0; i < 4; i++) sendByte(0x00);
  sendByte(0xE0 | (brightness & 0x1F));
  sendByte(b); sendByte(g); sendByte(r);
  for (int i = 0; i < 4; i++) sendByte(0xFF);
}

static void updateStatusLed(bool garminConn, bool hostConn) {
  if (garminConn && hostConn)      setRgbLed(0, 220, 40, 12);
  else if (garminConn || hostConn) setRgbLed(0, 160, 255, 10);
  else                             setRgbLed(255, 160, 0, 10);
}

// === TFT-Display (Flackerfrei ueber GFXcanvas16) ===
static void flushCanvas() {
  tft.startWrite();
  tft.setAddrWindow(0, 0, SCREEN_W, SCREEN_H);
  tft.writePixels(canvas.getBuffer(), SCREEN_W * SCREEN_H);
  tft.endWrite();
}

static void drawFeedbackOverlayToCanvas(uint8_t type, char ch, const char* customText, uint8_t osSnap) {
  uint16_t borderColor = ST77XX_GREEN;
  char label[28];

  if (type == 1) {
    borderColor = 0xF5C0;
    snprintf(label, sizeof(label), "WAVE! (2)");
  } else if (type == 2) {
    borderColor = ST77XX_CYAN;
    snprintf(label, sizeof(label), "SHOT [%s]", getOsShortName(osSnap));
  } else if (type == 4) {
    borderColor = ST77XX_ORANGE;
    snprintf(label, sizeof(label), "MAC LOCK: EIN");
  } else if (type == 5) {
    borderColor = ST77XX_GREEN;
    snprintf(label, sizeof(label), "MAC LOCK: AUS");
  } else if (type == 6) {
    borderColor = ST77XX_CYAN;
    snprintf(label, sizeof(label), "%s", customText != nullptr ? customText : "");
  } else {
    snprintf(label, sizeof(label), "KEY: %c", ch);
  }

  canvas.drawRect(0, 0, SCREEN_W, SCREEN_H, borderColor);
  canvas.drawRect(1, 1, SCREEN_W - 2, SCREEN_H - 2, borderColor);
  canvas.fillRoundRect(14, 56, 132, 20, 4, ST77XX_BLACK);
  canvas.drawRoundRect(14, 56, 132, 20, 4, borderColor);
  canvas.setTextSize(1);
  canvas.setTextColor(borderColor);
  int textX = 80 - ((int)strlen(label) * 3);
  canvas.setCursor(textX < 18 ? 18 : textX, 62);
  canvas.print(label);
}

static void triggerFeedbackLed(uint8_t type) {
  if (type == 1)      setRgbLed(255, 180, 0, 31);
  else if (type == 2) setRgbLed(0, 220, 255, 31);
  else if (type == 4) setRgbLed(255, 100, 0, 31);
  else if (type == 5) setRgbLed(0, 255, 120, 31);
  else if (type == 6) setRgbLed(0, 200, 255, 31);
  else                setRgbLed(0, 255, 50, 31);
}

static void drawStatusScreen() {
  bool garminConn, hostConn, hostEn, lockEn;
  uint8_t osSnap, qSnap;
  char macSnap[MAC_STR_LEN];

  portENTER_CRITICAL(&stateMux);
  garminConn = garminConnected;
  hostConn   = hostConnected;
  hostEn     = hostBleEnabled;
  lockEn     = macLockEnabled;
  osSnap     = (uint8_t)targetOS;
  qSnap      = maxQueueLen;
  memcpy(macSnap, savedGarminMac, sizeof(macSnap));
  portEXIT_CRITICAL(&stateMux);

  showingLogo = false;
  canvas.fillScreen(ST77XX_BLACK);
  canvas.drawRect(0, 0, SCREEN_W, SCREEN_H, (garminConn && hostConn) ? ST77XX_GREEN : ST77XX_BLUE);

  // Kopfzeile mit gut sichtbarer Versionsnummer rechts
  canvas.setTextSize(1);
  canvas.setTextColor(ST77XX_WHITE);
  canvas.setCursor(6, 5);
  canvas.print("MyWhoosh Bridge");
  canvas.setTextColor(ST77XX_CYAN);
  canvas.setCursor(SCREEN_W - 6 - ((int)strlen("v" FW_VERSION) * 6), 5);
  canvas.print("v" FW_VERSION);
  canvas.drawFastHLine(6, 15, 148, ST77XX_WHITE);

  canvas.setCursor(6, 20);
  canvas.setTextColor(ST77XX_WHITE);
  canvas.print("1. Garmin: ");
  canvas.setTextColor(garminConn ? ST77XX_GREEN : ST77XX_YELLOW);
  canvas.println(garminConn ? "Connected" : "Warte...");

  canvas.setCursor(6, 32);
  canvas.setTextColor(ST77XX_WHITE);
  canvas.print("2. Host:   ");
  if (!hostEn) {
    canvas.setTextColor(ST77XX_RED);
    canvas.println("AUS (Garmin)");
  } else {
    canvas.setTextColor(hostConn ? ST77XX_GREEN : ST77XX_YELLOW);
    canvas.println(hostConn ? "Connected" : "Warte...");
  }

  canvas.drawFastHLine(6, 44, 148, 0x4208);
  canvas.setCursor(6, 49);
  canvas.setTextColor(ST77XX_WHITE);
  canvas.print("OS: ");
  canvas.setTextColor(ST77XX_CYAN);
  canvas.print(getOsShortName(osSnap));
  canvas.setTextColor(ST77XX_WHITE);
  canvas.print("  |  Queue: ");
  canvas.setTextColor(ST77XX_CYAN);
  canvas.println(qSnap);

  canvas.setCursor(6, 63);
  if (lockEn && strlen(macSnap) >= 17) {
    canvas.setTextColor(ST77XX_ORANGE);
    canvas.print("MAC-Lock: EIN (");
    canvas.print(&macSnap[12]);
    canvas.println(")");
  } else {
    canvas.setTextColor(ST77XX_GREEN);
    canvas.println("MAC-Lock: AUS (Alle)");
  }

  if (feedbackActive) {
    drawFeedbackOverlayToCanvas(activeFeedbackType, activeFeedbackChar, activeFeedbackText, osSnap);
  }

  flushCanvas();
}

static void drawScrolledLogo() {
  showingLogo = true;
  int shift = logoScrollX % SCREEN_W;
  if (shift < 0) shift += SCREEN_W;
  int rightLen = SCREEN_W - shift;

  uint16_t* buf = canvas.getBuffer();
  for (int y = 0; y < SCREEN_H; y++) {
    const uint16_t* rowPtr = &mywhoosh_logo[y * SCREEN_W];
    uint16_t* dst = &buf[y * SCREEN_W];
    if (shift == 0) {
      memcpy(dst, rowPtr, SCREEN_W * sizeof(uint16_t));
    } else {
      memcpy(dst, rowPtr + rightLen, shift * sizeof(uint16_t));
      memcpy(dst + shift, rowPtr, rightLen * sizeof(uint16_t));
    }
  }

  if (feedbackActive) {
    drawFeedbackOverlayToCanvas(activeFeedbackType, activeFeedbackChar, activeFeedbackText, (uint8_t)targetOS);
  }

  flushCanvas();
}

// === Host-BLE Steuerung ===
static void setHostBleEnabled(bool enable) {
  uint16_t hostHandleToDisconnect = BLE_HS_CONN_HANDLE_NONE;

  portENTER_CRITICAL(&stateMux);
  hostBleEnabled = enable;
  if (!enable) {
    hostHandleToDisconnect = currentHostHandle;
    currentHostHandle = BLE_HS_CONN_HANDLE_NONE;
    hostConnected = false;
    currentHostMac[0] = '\0';
  }
  portEXIT_CRITICAL(&stateMux);

  if (!enable) {
    if (hidQueue != nullptr) xQueueReset(hidQueue);
    if (pServer && hostHandleToDisconnect != BLE_HS_CONN_HANDLE_NONE) {
      pServer->disconnect(hostHandleToDisconnect);
    }
    bothConnectedTimestamp = 0;
  }
  restartAdvNeeded = true;
  displayNeedsUpdate = true;
}

// === BLE-Callbacks ===
class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* srv, NimBLEConnInfo& connInfo) override {
    uint16_t handle = connInfo.getConnHandle();
    char peerMac[MAC_STR_LEN];
    formatPeerMac(connInfo.getAddress(), peerMac);

    bool rejectBondedHost = false;
    portENTER_CRITICAL(&stateMux);
    if (!hostBleEnabled && connInfo.isBonded() && strcmp(peerMac, currentGarminMac) != 0) {
      rejectBondedHost = true;
    }
    portEXIT_CRITICAL(&stateMux);

    if (rejectBondedHost) {
      srv->disconnect(handle);
      return;
    }

    // Schnelles Verbindungsintervall (7.5 ms - 15 ms) ohne kollidierende Parallel-Requests
    srv->updateConnParams(handle, 6, 12, 0, 400);

    displayNeedsUpdate = true;
    if (srv->getConnectedCount() < 2) {
      restartAdvNeeded = true;
    }
  }

  void onAuthenticationComplete(NimBLEConnInfo& connInfo) override {
    if (!connInfo.isEncrypted()) return;

    char hMac[MAC_STR_LEN];
    formatPeerMac(connInfo.getAddress(), hMac);
    uint16_t handle = connInfo.getConnHandle();

    portENTER_CRITICAL(&stateMux);
    bool hostEn = hostBleEnabled;
    if (hostEn) {
      currentHostHandle = handle;
      memcpy(currentHostMac, hMac, MAC_STR_LEN);
      hostConnected = true;
    }
    portEXIT_CRITICAL(&stateMux);

    if (!hostEn) {
      pServer->disconnect(handle);
      return;
    }

    // Falls iOS min=6 abgelehnt hat (>20 ms), Apple-konformes HID-Schnellintervall (11.25-18.75 ms) anfordern
    if (connInfo.getConnInterval() > 16) {
      pServer->updateConnParams(handle, 9, 15, 0, 400);
    }

    displayNeedsUpdate = true;
  }

  void onDisconnect(NimBLEServer* srv, NimBLEConnInfo& connInfo, int reason) override {
    uint16_t handle = connInfo.getConnHandle();
    char peerMac[MAC_STR_LEN];
    formatPeerMac(connInfo.getAddress(), peerMac);
    uint8_t remainingLinks = srv->getConnectedCount();

    bool wasHost = false;
    bool wasGarmin = false;

    portENTER_CRITICAL(&stateMux);
    if (handle == currentHostHandle || (currentHostMac[0] != '\0' && strcmp(peerMac, currentHostMac) == 0)) {
      wasHost = true;
      hostConnected = false;
      currentHostMac[0] = '\0';
      currentHostHandle = BLE_HS_CONN_HANDLE_NONE;
    }
    if (handle == currentGarminHandle || (currentGarminMac[0] != '\0' && strcmp(peerMac, currentGarminMac) == 0)) {
      wasGarmin = true;
      garminConnected = false;
      currentGarminMac[0] = '\0';
      currentGarminHandle = BLE_HS_CONN_HANDLE_NONE;
    }
    if (remainingLinks == 0) {
      hostConnected = false;
      garminConnected = false;
      currentHostMac[0] = '\0';
      currentGarminMac[0] = '\0';
      currentHostHandle = BLE_HS_CONN_HANDLE_NONE;
      currentGarminHandle = BLE_HS_CONN_HANDLE_NONE;
    }
    portEXIT_CRITICAL(&stateMux);

    if ((wasHost || remainingLinks == 0) && hidQueue != nullptr) {
      xQueueReset(hidQueue);
    }
    if (wasHost || wasGarmin || remainingLinks == 0) {
      bothConnectedTimestamp = 0;
    }

    displayNeedsUpdate = true;
    restartAdvNeeded = true;
  }
};

class HidCharacteristicCallbacks : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic* pCharacteristic, NimBLEConnInfo& connInfo, uint16_t subValue) override {
    char hMac[MAC_STR_LEN];
    formatPeerMac(connInfo.getAddress(), hMac);
    uint16_t handle = connInfo.getConnHandle();
    uint8_t connectedCount = pServer->getConnectedCount();

    bool rejectHost = false;
    bool needSecurity = false;

    portENTER_CRITICAL(&stateMux);
    if (!hostBleEnabled && subValue > 0) {
      rejectHost = true;
    } else {
      hostConnected = (subValue > 0);
      if (hostConnected) {
        memcpy(currentHostMac, hMac, MAC_STR_LEN);
        currentHostHandle = handle;
        needSecurity = !connInfo.isEncrypted();
        if (strcmp(currentGarminMac, hMac) == 0) {
          currentGarminMac[0] = '\0';
          currentGarminHandle = BLE_HS_CONN_HANDLE_NONE;
          garminConnected = (connectedCount > 1);
        }
      } else if (currentHostHandle == handle) {
        currentHostMac[0] = '\0';
        currentHostHandle = BLE_HS_CONN_HANDLE_NONE;
      }
    }
    portEXIT_CRITICAL(&stateMux);

    if (rejectHost) {
      pServer->disconnect(handle);
      return;
    }
    if (needSecurity) {
      NimBLEDevice::startSecurity(handle);
    }

    displayNeedsUpdate = true;
    if (connectedCount < 2) {
      restartAdvNeeded = true;
    }
  }
};

class GarminCommandCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* pCharacteristic, NimBLEConnInfo& connInfo) override {
    uint16_t handle = connInfo.getConnHandle();

    // Schneller Handle-Check fuer bereits verbundenen Garmin (spart String/Spinlock bei jedem Tastendruck)
    if (!(garminConnected && handle == currentGarminHandle)) {
      char peerMac[MAC_STR_LEN];
      formatPeerMac(connInfo.getAddress(), peerMac);

      bool ignoreAsHost = false;
      bool rejectByMacLock = false;

      portENTER_CRITICAL(&stateMux);
      if (handle == currentHostHandle || (currentHostMac[0] != '\0' && strcmp(peerMac, currentHostMac) == 0)) {
        ignoreAsHost = true;
      } else if (macLockEnabled && savedGarminMac[0] != '\0' && strcmp(peerMac, savedGarminMac) != 0) {
        rejectByMacLock = true;
      } else {
        memcpy(currentGarminMac, peerMac, MAC_STR_LEN);
        currentGarminHandle = handle;
        garminConnected = true;
        displayNeedsUpdate = true;
      }
      portEXIT_CRITICAL(&stateMux);

      if (ignoreAsHost) return;
      if (rejectByMacLock) {
        pServer->disconnect(handle);
        return;
      }
    }

    const NimBLEAttValue& val = pCharacteristic->getValue();
    size_t length = val.size();
    const uint8_t* value = val.data();
    if (value == nullptr || length == 0) return;

    uint8_t cmd = value[0];

    // Latenzkritische Tastenbefehle zuerst sofort an den Core-1-HID-Task uebergeben
    if (cmd == 0x01 && length >= 2) {
      uint8_t ch = value[1];
      queueAsciiKey(ch);
      lastKeyActivityMs = nowMs();
      queueFeedback((ch == '2') ? 1 : 3, (char)ch);
      return;
    }
    if (cmd == 0x02) {
      triggerScreenshotForCurrentOS();
      lastKeyActivityMs = nowMs();
      queueFeedback(2, 0);
      return;
    }

    // Konfigurationsbefehle vom Garmin (0x03..0x06)
    if (cmd == 0x03) {
      char peerMac[MAC_STR_LEN];
      formatPeerMac(connInfo.getAddress(), peerMac);
      uint8_t mode = (length >= 2) ? value[1] : 0x02;
      bool changed = false;
      bool enableLock = false;

      portENTER_CRITICAL(&stateMux);
      enableLock = (mode == 0x01) ? true : (mode == 0x00 ? false : !macLockEnabled);
      if (enableLock != macLockEnabled || (enableLock && strcmp(savedGarminMac, peerMac) != 0)) {
        changed = true;
        macLockEnabled = enableLock;
        if (enableLock) memcpy(savedGarminMac, peerMac, MAC_STR_LEN);
        else            savedGarminMac[0] = '\0';
        nvsSaveMacPending = true;
      }
      portEXIT_CRITICAL(&stateMux);

      if (changed || mode == 0x02) {
        queueFeedback(enableLock ? 4 : 5, 0);
        displayNeedsUpdate = true;
      }
    } else if (cmd == 0x04 && length >= 2 && value[1] <= (uint8_t)OS_ANDROID) {
      TargetOS newOs = (TargetOS)value[1];
      bool changed = false;

      portENTER_CRITICAL(&stateMux);
      if (targetOS != newOs) {
        targetOS = newOs;
        nvsSaveOsPending = true;
        changed = true;
      }
      portEXIT_CRITICAL(&stateMux);

      if (changed) {
        char msg[24];
        snprintf(msg, sizeof(msg), "OS: %s", getOsShortName((uint8_t)newOs));
        queueFeedback(6, 0, msg);
        displayNeedsUpdate = true;
      }
    } else if (cmd == 0x05 && length >= 2 && value[1] >= 1 && value[1] <= KEY_QUEUE_MAX_LIMIT) {
      uint8_t newLen = value[1];
      bool changed = false;

      portENTER_CRITICAL(&stateMux);
      if (maxQueueLen != newLen) {
        maxQueueLen = newLen;
        nvsSaveQueuePending = true;
        changed = true;
      }
      portEXIT_CRITICAL(&stateMux);

      if (changed) {
        char msg[24];
        snprintf(msg, sizeof(msg), "QUEUE: %u", newLen);
        queueFeedback(6, 0, msg);
        displayNeedsUpdate = true;
      }
    } else if (cmd == 0x06) {
      uint8_t mode = (length >= 2) ? value[1] : 0x02;
      bool curState = hostBleEnabled;
      bool newState = (mode == 0x01) ? true : (mode == 0x00 ? false : !curState);
      if (newState != curState || mode == 0x02) {
        setHostBleEnabled(newState);
        queueFeedback(6, 0, newState ? "HOST BLE: EIN" : "HOST BLE: AUS");
      }
    }
  }
};

static ServerCallbacks serverCallbacks;
static HidCharacteristicCallbacks hidCallbacks;
static GarminCommandCallbacks garminCallbacks;

// === Setup ===
void setup() {
  setCpuFrequencyMhz(240);
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0); // Verhindert USB-CDC-Blockaden ohne offenen Serial-Monitor

  pinMode(BOOT_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(BOOT_PIN), onBootButtonChange, CHANGE);

  pinMode(LED_DI_PIN, OUTPUT);
  pinMode(LED_CI_PIN, OUTPUT);
  setRgbLed(255, 160, 0, 10);

  prefs.begin("ble-lock", false);
  String storedMac = prefs.getString("mac", "");
  storedMac.toLowerCase();
  if (storedMac.length() > 0 && storedMac.length() < MAC_STR_LEN) {
    snprintf(savedGarminMac, MAC_STR_LEN, "%s", storedMac.c_str());
    macLockEnabled = true;
  }

  uint8_t savedOsVal = prefs.getUChar("os", (uint8_t)OS_WINDOWS);
  if (savedOsVal <= (uint8_t)OS_ANDROID) targetOS = (TargetOS)savedOsVal;

  uint8_t savedQ = prefs.getUChar("qlen", 8);
  if (savedQ >= 1 && savedQ <= KEY_QUEUE_MAX_LIMIT) maxQueueLen = savedQ;

  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, LOW);
  tftSPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.initR(INITR_MINI160x80_PLUGIN);
  tft.setSPISpeed(40000000);
  tft.setRotation(3);
  tft.invertDisplay(true);
  drawStatusScreen();

  hidQueue = xQueueCreate(KEY_QUEUE_MAX_LIMIT, sizeof(KeyEvent));
  // HID-Task auf Core 1 mit hoher Echtzeit-Prioritaet (unterbricht Display-SPI sofort)
  xTaskCreatePinnedToCore(hidSenderTask, "hid_tx", 4096, nullptr, configMAX_PRIORITIES - 2, nullptr, 1);

  NimBLEDevice::init(DEVICE_NAME);
  NimBLEDevice::setPower(9); // Maximale Sendeleistung gegen Paket-Wiederholungen
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);

  pServer = NimBLEDevice::createServer();
  pServer->setCallbacks(&serverCallbacks);

  hid = new NimBLEHIDDevice(pServer);
  keyboardInput = hid->getInputReport(1);
  keyboardInput->setCallbacks(&hidCallbacks);

  hid->setManufacturer("LilyGO");
  hid->setPnp(0x02, 0x05ac, 0x820a, 0x0210);
  hid->setHidInfo(0x00, 0x02);
  hid->setReportMap((uint8_t*)keyboardReportMap, sizeof(keyboardReportMap));
  hid->setBatteryLevel(100);

  NimBLEService* pCommandService = pServer->createService(COMMAND_SERVICE_UUID);
  NimBLECharacteristic* pCommandChar = pCommandService->createCharacteristic(
    COMMAND_CHAR_UUID,
    NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
  );
  pCommandChar->setCallbacks(&garminCallbacks);

  pServer->start();

  NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
  pAdvertising->setAppearance(0x03C1);
  pAdvertising->addServiceUUID(hid->getHidService()->getUUID());
  pAdvertising->addServiceUUID(COMMAND_SERVICE_UUID);
  pAdvertising->enableScanResponse(true);
  pAdvertising->start();

  Serial.println("ESP32S3-Keyboard v" FW_VERSION " gestartet");
}

static void flushPendingNvsWrites() {
  if (!nvsSaveMacPending && !nvsSaveOsPending && !nvsSaveQueuePending) return;

  bool doMac = false, doOs = false, doQueue = false;
  char macCopy[MAC_STR_LEN];
  uint8_t osCopy = 0, qCopy = 8;

  portENTER_CRITICAL(&stateMux);
  if (nvsSaveMacPending)   { nvsSaveMacPending = false;   memcpy(macCopy, savedGarminMac, MAC_STR_LEN); doMac = true; }
  if (nvsSaveOsPending)    { nvsSaveOsPending = false;    osCopy = (uint8_t)targetOS; doOs = true; }
  if (nvsSaveQueuePending) { nvsSaveQueuePending = false; qCopy = maxQueueLen; doQueue = true; }
  portEXIT_CRITICAL(&stateMux);

  if (doMac)   prefs.putString("mac", macCopy);
  if (doOs)    prefs.putUChar("os", osCopy);
  if (doQueue) prefs.putUChar("qlen", qCopy);
}

// === Hauptloop (UI, Taster & Hintergrund-Verwaltung) ===
void loop() {
  flushPendingNvsWrites();

  bool isBtnDownSnap = false;
  uint32_t btnDownSnap = 0;
  bool releasedSnap = false;
  uint32_t releaseDurSnap = 0;

  portENTER_CRITICAL(&btnMux);
  isBtnDownSnap = btnIsDown;
  btnDownSnap = btnDownTime;
  if (btnReleasedEvent) {
    releasedSnap = true;
    releaseDurSnap = btnReleaseDuration;
    btnReleasedEvent = false;
  }
  portEXIT_CRITICAL(&btnMux);

  uint32_t now = nowMs();

  // 1. Langer Tastendruck (>= 4 s): MAC-Lock zuruecksetzen
  if (isBtnDownSnap && !btnLongResetTriggered && (uint32_t)(now - btnDownSnap) >= 4000U) {
    btnLongResetTriggered = true;
    uint16_t garminHandleToDisconnect = BLE_HS_CONN_HANDLE_NONE;

    portENTER_CRITICAL(&stateMux);
    savedGarminMac[0] = '\0';
    macLockEnabled = false;
    garminHandleToDisconnect = currentGarminHandle;
    garminConnected = false;
    currentGarminMac[0] = '\0';
    currentGarminHandle = BLE_HS_CONN_HANDLE_NONE;
    portEXIT_CRITICAL(&stateMux);

    prefs.putString("mac", "");
    if (pServer && garminHandleToDisconnect != BLE_HS_CONN_HANDLE_NONE) {
      pServer->disconnect(garminHandleToDisconnect);
    }
    restartAdvNeeded = true;
    feedbackActive = false;

    canvas.fillScreen(ST77XX_BLACK);
    canvas.drawRect(0, 0, SCREEN_W, SCREEN_H, ST77XX_GREEN);
    canvas.setTextColor(ST77XX_GREEN);
    canvas.setTextSize(1);
    canvas.setCursor(12, 24);
    canvas.println("MAC-Lock geloescht!");
    canvas.setCursor(12, 42);
    canvas.setTextColor(ST77XX_WHITE);
    canvas.println("Alle Garmin erlaubt");
    flushCanvas();

    statusBannerActive = true;
    statusBannerEndTime = now + 1500U;
    bothConnectedTimestamp = 0;
  }

  // 2. Taster losgelassen: Mittel (>= 400 ms) = OS wechseln | Kurz (< 400 ms) = Ansicht wechseln
  if (releasedSnap) {
    if (btnLongResetTriggered) {
      btnLongResetTriggered = false;
    } else if (releaseDurSnap >= 400U) {
      TargetOS nextOs;
      portENTER_CRITICAL(&stateMux);
      nextOs = (TargetOS)(((uint8_t)targetOS + 1U) % 3U);
      targetOS = nextOs;
      portEXIT_CRITICAL(&stateMux);

      prefs.putUChar("os", (uint8_t)nextOs);
      feedbackActive = false;

      canvas.fillScreen(ST77XX_BLACK);
      canvas.drawRect(0, 0, SCREEN_W, SCREEN_H, ST77XX_CYAN);
      canvas.setTextSize(1);
      canvas.setTextColor(ST77XX_CYAN);
      canvas.setCursor(12, 20);
      canvas.println("Screenshot-Modus:");
      canvas.setTextColor(ST77XX_WHITE);
      canvas.setCursor(12, 40);
      canvas.println(getOsFullName((uint8_t)nextOs));
      flushCanvas();

      statusBannerActive = true;
      statusBannerEndTime = now + 1300U;
      bothConnectedTimestamp = 0;
    } else {
      statusBannerActive = false;
      if (showingLogo) {
        bothConnectedTimestamp = now;
        drawStatusScreen();
      } else {
        drawScrolledLogo();
      }
    }
  }

  if (statusBannerActive) {
    if ((int32_t)(now - statusBannerEndTime) >= 0) {
      statusBannerActive = false;
      bothConnectedTimestamp = (garminConnected && hostConnected) ? now : 0;
      drawStatusScreen();
    }
    vTaskDelay(pdMS_TO_TICKS(10));
    return;
  }

  if (restartAdvNeeded) {
    restartAdvNeeded = false;
    bool stopAdv = (pServer->getConnectedCount() >= 2) ||
                   (garminConnected && hostConnected) ||
                   (garminConnected && !hostBleEnabled);
    if (stopAdv) NimBLEDevice::stopAdvertising();
    else         NimBLEDevice::startAdvertising();
  }

  if (feedbackPending) {
    portENTER_CRITICAL(&feedbackMux);
    feedbackPending = false;
    activeFeedbackType = feedbackType;
    activeFeedbackChar = feedbackChar;
    memcpy(activeFeedbackText, feedbackCustomText, sizeof(activeFeedbackText));
    portEXIT_CRITICAL(&feedbackMux);

    feedbackActive = true;
    feedbackEndTime = now + 900U;
    triggerFeedbackLed(activeFeedbackType);
    if (showingLogo) drawScrolledLogo();
    else             drawStatusScreen();
  }

  if (displayNeedsUpdate) {
    displayNeedsUpdate = false;
    bool gConn = garminConnected;
    bool hConn = hostConnected;
    drawStatusScreen();
    if (!feedbackActive) updateStatusLed(gConn, hConn);
    if (gConn && hConn) {
      if (bothConnectedTimestamp == 0) bothConnectedTimestamp = now;
    } else {
      bothConnectedTimestamp = 0;
    }
  }

  if (garminConnected && hostConnected && !showingLogo && !isBtnDownSnap && bothConnectedTimestamp > 0) {
    if ((uint32_t)(now - bothConnectedTimestamp) >= 3000U) {
      drawScrolledLogo();
    }
  }

  if (feedbackActive && (int32_t)(now - feedbackEndTime) >= 0) {
    feedbackActive = false;
    updateStatusLed(garminConnected, hostConnected);
    if (showingLogo) drawScrolledLogo();
    else             drawStatusScreen();
  } else if (showingLogo && !isBtnDownSnap && (uint32_t)(now - lastKeyActivityMs) >= 250U) {
    if ((uint32_t)(now - lastScrollStep) >= 60U) {
      lastScrollStep = now;
      logoScrollX = (logoScrollX + 2) % SCREEN_W;
      drawScrolledLogo();
    }
  }

  vTaskDelay(pdMS_TO_TICKS(showingLogo ? 5 : 10));
}
