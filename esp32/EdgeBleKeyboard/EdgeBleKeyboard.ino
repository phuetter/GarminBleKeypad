/*
 * ESP32-S3 Dual BLE Peripheral (NimBLE 2.6.0) + ST7735 Display (Interrupt-Button 400ms & Performance)
 * Bridge zwischen Windows/iOS/Android (HID Keyboard) und Garmin Edge 1040 (Connect IQ)
 */
#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <Preferences.h>
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <HIDTypes.h>
#include "mywhoosh_logo.h"

#define TFT_CS     4
#define TFT_DC     2
#define TFT_RST    1
#define TFT_MOSI   3
#define TFT_SCLK   5
#define TFT_BL    38

#ifndef BOOT_PIN
#define BOOT_PIN   0
#endif

#define LED_DI_PIN 40
#define LED_CI_PIN 39

SPIClass tftSPI(FSPI);
Adafruit_ST7735 tft = Adafruit_ST7735(&tftSPI, TFT_CS, TFT_DC, TFT_RST);
Preferences prefs;

enum TargetOS : uint8_t { OS_WINDOWS = 0, OS_IOS = 1, OS_ANDROID = 2 };
static TargetOS targetOS = OS_WINDOWS;

const char* getOsShortName(uint8_t os) {
  if (os == OS_IOS) return "iOS";
  if (os == OS_ANDROID) return "AND";
  return "WIN";
}

const char* getOsFullName(uint8_t os) {
  if (os == OS_IOS) return "iOS (Cmd+Shift+3)";
  if (os == OS_ANDROID) return "Android (Druck)";
  return "Windows (Win+Druck)";
}

static const char *DEVICE_NAME          = "ESP32S3-Keyboard";
static const char *COMMAND_SERVICE_UUID = "f3641400-00b0-4240-ba50-05ca45bf8abc";
static const char *COMMAND_CHAR_UUID    = "f3641401-00b0-4240-ba50-05ca45bf8abc";

static NimBLEServer* pServer = nullptr;
static NimBLEHIDDevice* hid = nullptr;
static NimBLECharacteristic* keyboardInput = nullptr;

static volatile bool hostConnected      = false;
static volatile bool garminConnected    = false;
static volatile bool hostBleEnabled     = true;
static volatile bool displayNeedsUpdate = true;
static volatile bool restartAdvNeeded   = false;

static uint16_t currentHostHandle   = BLE_HS_CONN_HANDLE_NONE;
static uint16_t currentGarminHandle = BLE_HS_CONN_HANDLE_NONE;

static String savedGarminMac   = "";
static String currentGarminMac = "";
static String currentHostMac   = "";
static bool   macLockEnabled   = false;

static bool showingLogo = false;
static unsigned long bothConnectedTimestamp = 0;

static int logoScrollX = 0;
static unsigned long lastScrollStep = 0;
static uint16_t lineBuffer[MYWHOOSH_LOGO_WIDTH];

static volatile bool feedbackPending = false;
static volatile uint8_t feedbackType = 0;
static volatile char feedbackChar = 0;
static String feedbackCustomText = "";
static bool feedbackActive = false;
static unsigned long feedbackEndTime = 0;

// Hardware-Interrupt Variablen fuer den Boot-Taster
static volatile bool btnIsDown = false;
static volatile unsigned long btnDownTime = 0;
static volatile unsigned long btnReleaseDuration = 0;
static volatile bool btnReleasedEvent = false;
static bool btnLongResetTriggered = false;

void IRAM_ATTR onBootButtonChange() {
  unsigned long now = millis();
  if (digitalRead(BOOT_PIN) == LOW) {
    if (!btnIsDown && (now - btnDownTime > 25)) {
      btnIsDown = true;
      btnDownTime = now;
    }
  } else {
    if (btnIsDown) {
      unsigned long dur = now - btnDownTime;
      btnIsDown = false;
      if (dur >= 25) {
        btnReleaseDuration = dur;
        btnReleasedEvent = true;
      }
    }
  }
}

#define KEY_QUEUE_BUFFER_SIZE 16
#define KEY_QUEUE_MAX_LIMIT   8
static uint8_t maxQueueLen = 8;
static uint8_t keyQueueUsage[KEY_QUEUE_BUFFER_SIZE];
static uint8_t keyQueueMod[KEY_QUEUE_BUFFER_SIZE];
static volatile uint8_t queueHead = 0;
static volatile uint8_t queueTail = 0;
static portMUX_TYPE queueMux = portMUX_INITIALIZER_UNLOCKED;

static uint8_t getQueueCount() {
  if (queueHead >= queueTail) return queueHead - queueTail;
  return KEY_QUEUE_BUFFER_SIZE - queueTail + queueHead;
}

static bool enqueueKey(uint8_t usage, uint8_t modifiers) {
  bool added = false;
  portENTER_CRITICAL(&queueMux);
  if (getQueueCount() < maxQueueLen) {
    uint8_t nextHead = (queueHead + 1) % KEY_QUEUE_BUFFER_SIZE;
    if (nextHead != queueTail) {
      keyQueueUsage[queueHead] = usage;
      keyQueueMod[queueHead] = modifiers;
      queueHead = nextHead;
      added = true;
    }
  }
  portEXIT_CRITICAL(&queueMux);
  return added;
}

static bool dequeueKey(uint8_t &usage, uint8_t &modifiers) {
  bool hasItem = false;
  portENTER_CRITICAL(&queueMux);
  if (queueTail != queueHead) {
    usage = keyQueueUsage[queueTail];
    modifiers = keyQueueMod[queueTail];
    queueTail = (queueTail + 1) % KEY_QUEUE_BUFFER_SIZE;
    hasItem = true;
  }
  portEXIT_CRITICAL(&queueMux);
  return hasItem;
}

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

void setRgbLed(uint8_t r, uint8_t g, uint8_t b, uint8_t brightness = 15) {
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

void setHostBleEnabled(bool enable) {
  hostBleEnabled = enable;
  if (enable) {
    Serial.println("[Host-BLE] AKTIVIERT - warte auf Host...");
    restartAdvNeeded = true;
  } else {
    Serial.println("[Host-BLE] DEAKTIVIERT - trenne nur Host...");
    if (pServer && currentHostHandle != BLE_HS_CONN_HANDLE_NONE) {
      pServer->disconnect(currentHostHandle);
      currentHostHandle = BLE_HS_CONN_HANDLE_NONE;
    }
    hostConnected = false;
    currentHostMac = "";
    bothConnectedTimestamp = 0;
    restartAdvNeeded = true;
  }
  displayNeedsUpdate = true;
}

void drawStatusScreen() {
  showingLogo = false;
  tft.fillScreen(ST77XX_BLACK);
  tft.drawRect(0, 0, 160, 80, (garminConnected && hostConnected) ? ST77XX_GREEN : ST77XX_BLUE);
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE);
  tft.setCursor(6, 5);
  tft.println("MyWhoosh BLE Bridge");
  tft.drawFastHLine(6, 15, 148, ST77XX_WHITE);

  tft.setCursor(6, 20);
  tft.setTextColor(ST77XX_WHITE);
  tft.print("1. Garmin: ");
  tft.setTextColor(garminConnected ? ST77XX_GREEN : ST77XX_YELLOW);
  tft.println(garminConnected ? "Connected" : "Warte...");

  tft.setCursor(6, 32);
  tft.setTextColor(ST77XX_WHITE);
  tft.print("2. Host:   ");
  if (!hostBleEnabled) {
    tft.setTextColor(ST77XX_RED);
    tft.println("AUS (Garmin)");
  } else {
    tft.setTextColor(hostConnected ? ST77XX_GREEN : ST77XX_YELLOW);
    tft.println(hostConnected ? "Connected" : "Warte...");
  }

  tft.drawFastHLine(6, 44, 148, 0x4208);
  tft.setCursor(6, 49);
  tft.setTextColor(ST77XX_WHITE);
  tft.print("OS: ");
  tft.setTextColor(ST77XX_CYAN);
  tft.print(getOsShortName(targetOS));
  tft.setTextColor(ST77XX_WHITE);
  tft.print("  |  Queue: ");
  tft.setTextColor(ST77XX_CYAN);
  tft.println(maxQueueLen);

  tft.setCursor(6, 63);
  if (macLockEnabled && savedGarminMac.length() > 0) {
    tft.setTextColor(ST77XX_ORANGE);
    tft.print("MAC-Lock: EIN (");
    tft.print(savedGarminMac.substring(12));
    tft.println(")");
  } else {
    tft.setTextColor(ST77XX_GREEN);
    tft.println("MAC-Lock: AUS (Alle)");
  }
}

void drawScrolledLogo() {
  showingLogo = true;
  tft.startWrite();
  tft.setAddrWindow(0, 0, MYWHOOSH_LOGO_WIDTH, MYWHOOSH_LOGO_HEIGHT);
  for (int y = 0; y < MYWHOOSH_LOGO_HEIGHT; y++) {
    const uint16_t *rowPtr = &mywhoosh_logo[y * MYWHOOSH_LOGO_WIDTH];
    for (int x = 0; x < MYWHOOSH_LOGO_WIDTH; x++) {
      int srcX = (x - logoScrollX + MYWHOOSH_LOGO_WIDTH) % MYWHOOSH_LOGO_WIDTH;
      lineBuffer[x] = pgm_read_word(&rowPtr[srcX]);
    }
    tft.writePixels(lineBuffer, MYWHOOSH_LOGO_WIDTH);
  }
  tft.endWrite();
}

void showKeyFeedbackBanner(uint8_t type, char ch) {
  uint16_t borderColor = ST77XX_GREEN;
  String label = "KEY: ";
  label += ch;

  if (type == 1) {
    borderColor = 0xF5C0;
    label = "WAVE! (2)";
    setRgbLed(255, 180, 0, 31);
  } else if (type == 2) {
    borderColor = ST77XX_CYAN;
    label = "SHOT [";
    label += getOsShortName(targetOS);
    label += "]";
    setRgbLed(0, 220, 255, 31);
  } else if (type == 4) {
    borderColor = ST77XX_ORANGE;
    label = "MAC LOCK: EIN";
    setRgbLed(255, 100, 0, 31);
  } else if (type == 5) {
    borderColor = ST77XX_GREEN;
    label = "MAC LOCK: AUS";
    setRgbLed(0, 255, 120, 31);
  } else if (type == 6) {
    borderColor = ST77XX_CYAN;
    label = feedbackCustomText;
    setRgbLed(0, 200, 255, 31);
  } else {
    setRgbLed(0, 255, 50, 31);
  }

  tft.drawRect(0, 0, 160, 80, borderColor);
  tft.drawRect(1, 1, 158, 78, borderColor);
  tft.fillRoundRect(14, 56, 132, 20, 4, ST77XX_BLACK);
  tft.drawRoundRect(14, 56, 132, 20, 4, borderColor);
  tft.setTextSize(1);
  tft.setTextColor(borderColor);
  int textX = 80 - (label.length() * 3);
  tft.setCursor(textX < 18 ? 18 : textX, 62);
  tft.print(label);
}

static void sendUsage(uint8_t usage, uint8_t modifiers = 0) {
  if (!keyboardInput || !hostBleEnabled || !hostConnected) {
    Serial.println("HID key dropped: Host not connected or disabled");
    return;
  }
  KeyboardReport report = {};
  report.modifiers = modifiers;
  report.keys[0] = usage;
  keyboardInput->setValue((uint8_t*)&report, sizeof(report));
  if (!keyboardInput->notify()) {
    Serial.println("HID key notify failed");
  }
  delay(25);
  KeyboardReport release = {};
  keyboardInput->setValue((uint8_t*)&release, sizeof(release));
  if (!keyboardInput->notify()) {
    Serial.println("HID key release failed");
  }
  delay(10);
}

static void triggerScreenshotForCurrentOS() {
  if (targetOS == OS_IOS) {
    enqueueKey(0x20, 0x0A);
  } else if (targetOS == OS_ANDROID) {
    enqueueKey(0x46, 0x00);
  } else {
    enqueueKey(0x46, 0x08);
  }
}

static void queueAsciiKey(uint8_t ascii) {
  if (ascii >= 'A' && ascii <= 'Z') enqueueKey(0x04 + (ascii - 'A'), 0x02);
  else if (ascii >= 'a' && ascii <= 'z') enqueueKey(0x04 + (ascii - 'a'), 0x00);
  else if (ascii >= '1' && ascii <= '9') enqueueKey(0x1E + (ascii - '1'), 0x00);
  else if (ascii == '0') enqueueKey(0x27, 0x00);
  else if (ascii == ' ') enqueueKey(0x2C, 0x00);
}

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* srv, NimBLEConnInfo& connInfo) override {
    String peerMac = connInfo.getAddress().toString().c_str();
    peerMac.toLowerCase();
    Serial.printf("BLE client connected (%s); links=%u\n", peerMac.c_str(), srv->getConnectedCount());

    if (!hostBleEnabled && connInfo.isBonded() && peerMac != currentGarminMac) {
      Serial.println("[Host-BLE] Gebondeten Host abgewiesen, da Host-BLE AUS ist.");
      srv->disconnect(connInfo.getConnHandle());
      return;
    }

    srv->updateConnParams(connInfo.getConnHandle(), 12, 24, 0, 400);

    displayNeedsUpdate = true;
    if (srv->getConnectedCount() < 2) {
      restartAdvNeeded = true;
    }
  }

  void onAuthenticationComplete(NimBLEConnInfo& connInfo) override {
    if (connInfo.isEncrypted()) {
      String hMac = connInfo.getAddress().toString().c_str();
      hMac.toLowerCase();
      if (!hostBleEnabled) {
        pServer->disconnect(connInfo.getConnHandle());
        return;
      }
      currentHostHandle = connInfo.getConnHandle();
      currentHostMac = hMac;
      hostConnected = true;
      Serial.printf("[Security] Host gebondet & verschluesselt (%s, Handle=%u)\n", hMac.c_str(), currentHostHandle);
      displayNeedsUpdate = true;
    }
  }

  void onDisconnect(NimBLEServer* srv, NimBLEConnInfo& connInfo, int reason) override {
    uint16_t handle = connInfo.getConnHandle();
    String peerMac = connInfo.getAddress().toString().c_str();
    peerMac.toLowerCase();

    const char *role = (handle == currentHostHandle || peerMac == currentHostMac) ? "host" :
                       (handle == currentGarminHandle || peerMac == currentGarminMac) ? "garmin" : "unknown";
    Serial.printf("BLE %s disconnected; reason=0x%02X, links=%u\n", role, reason, srv->getConnectedCount());

    if (handle == currentHostHandle || peerMac == currentHostMac) {
      hostConnected = false;
      currentHostMac = "";
      currentHostHandle = BLE_HS_CONN_HANDLE_NONE;
      bothConnectedTimestamp = 0;
    }
    if (handle == currentGarminHandle || peerMac == currentGarminMac) {
      garminConnected = false;
      currentGarminMac = "";
      currentGarminHandle = BLE_HS_CONN_HANDLE_NONE;
      bothConnectedTimestamp = 0;
    }
    if (srv->getConnectedCount() == 0) {
      hostConnected = false;
      garminConnected = false;
      currentHostMac = "";
      currentGarminMac = "";
      currentHostHandle = BLE_HS_CONN_HANDLE_NONE;
      currentGarminHandle = BLE_HS_CONN_HANDLE_NONE;
      bothConnectedTimestamp = 0;
    }
    displayNeedsUpdate = true;
    restartAdvNeeded = true;
  }
};

class HidCharacteristicCallbacks : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic* pCharacteristic, NimBLEConnInfo& connInfo, uint16_t subValue) override {
    String hMac = connInfo.getAddress().toString().c_str();
    hMac.toLowerCase();

    if (!hostBleEnabled && subValue > 0) {
      pServer->disconnect(connInfo.getConnHandle());
      return;
    }

    hostConnected = (subValue > 0);
    Serial.printf("HID report subscription %s (Handle=%u)\n", subValue != 0 ? "enabled" : "disabled", connInfo.getConnHandle());

    if (hostConnected) {
      currentHostMac = hMac;
      currentHostHandle = connInfo.getConnHandle();
      if (!connInfo.isEncrypted()) {
        NimBLEDevice::startSecurity(currentHostHandle);
      }
      if (currentGarminMac == hMac) {
        currentGarminMac = "";
        currentGarminHandle = BLE_HS_CONN_HANDLE_NONE;
        garminConnected = (pServer->getConnectedCount() > 1);
      }
    } else if (currentHostHandle == connInfo.getConnHandle()) {
      currentHostMac = "";
      currentHostHandle = BLE_HS_CONN_HANDLE_NONE;
    }
    displayNeedsUpdate = true;
    if (pServer->getConnectedCount() < 2) {
      restartAdvNeeded = true;
    }
  }
};

class GarminCommandCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* pCharacteristic, NimBLEConnInfo& connInfo) override {
    String peerMac = connInfo.getAddress().toString().c_str();
    peerMac.toLowerCase();
    if (peerMac == currentHostMac) return;

    if (macLockEnabled && savedGarminMac.length() > 0 && peerMac != savedGarminMac) {
      Serial.println("BLE client rejected by MAC lock");
      pServer->disconnect(connInfo.getConnHandle());
      return;
    }

    if (!garminConnected || currentGarminMac != peerMac) {
      currentGarminMac = peerMac;
      currentGarminHandle = connInfo.getConnHandle();
      garminConnected = true;
      displayNeedsUpdate = true;
    }

    NimBLEAttValue val = pCharacteristic->getValue();
    size_t length = val.size();
    const uint8_t *value = val.data();
    if (value == nullptr || length == 0) return;

    uint8_t cmd = value[0];
    Serial.printf("Garmin command: 0x%02X\n", cmd);

    if (cmd == 0x01 && length >= 2) {
      char ch = (char)value[1];
      queueAsciiKey((uint8_t)ch);
      feedbackChar = ch;
      feedbackType = (ch == '2') ? 1 : 3;
      feedbackPending = true;
    } else if (cmd == 0x02) {
      triggerScreenshotForCurrentOS();
      feedbackType = 2;
      feedbackPending = true;
    } else if (cmd == 0x03) {
      uint8_t mode = (length >= 2) ? value[1] : 0x02;
      bool enableLock = (mode == 0x01) ? true : (mode == 0x00 ? false : !macLockEnabled);
      if (enableLock) {
        savedGarminMac = peerMac;
        prefs.putString("mac", savedGarminMac);
        macLockEnabled = true;
        feedbackType = 4;
      } else {
        prefs.putString("mac", "");
        savedGarminMac = "";
        macLockEnabled = false;
        feedbackType = 5;
      }
      feedbackPending = true;
      displayNeedsUpdate = true;
    } else if (cmd == 0x04 && length >= 2) {
      if (value[1] <= (uint8_t)OS_ANDROID) {
        targetOS = (TargetOS)value[1];
        prefs.putUChar("os", (uint8_t)targetOS);
        feedbackCustomText = "OS: ";
        feedbackCustomText += getOsShortName(targetOS);
        feedbackType = 6;
        feedbackPending = true;
        displayNeedsUpdate = true;
      }
    } else if (cmd == 0x05 && length >= 2) {
      if (value[1] >= 1 && value[1] <= KEY_QUEUE_MAX_LIMIT) {
        maxQueueLen = value[1];
        prefs.putUChar("qlen", maxQueueLen);
        feedbackCustomText = "QUEUE: ";
        feedbackCustomText += String(maxQueueLen);
        feedbackType = 6;
        feedbackPending = true;
        displayNeedsUpdate = true;
      }
    } else if (cmd == 0x06) {
      uint8_t mode = (length >= 2) ? value[1] : 0x02;
      bool newState = (mode == 0x01) ? true : (mode == 0x00 ? false : !hostBleEnabled);
      setHostBleEnabled(newState);
      feedbackCustomText = newState ? "HOST BLE: EIN" : "HOST BLE: AUS";
      feedbackType = 6;
      feedbackPending = true;
    }
  }
};

void setup() {
  Serial.begin(115200);
  pinMode(BOOT_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(BOOT_PIN), onBootButtonChange, CHANGE);

  pinMode(LED_DI_PIN, OUTPUT);
  pinMode(LED_CI_PIN, OUTPUT);
  setRgbLed(255, 160, 0, 10);

  prefs.begin("ble-lock", false);
  savedGarminMac = prefs.getString("mac", "");
  savedGarminMac.toLowerCase();
  macLockEnabled = (savedGarminMac.length() > 0);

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

  NimBLEDevice::init(DEVICE_NAME);
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);

  pServer = NimBLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());

  hid = new NimBLEHIDDevice(pServer);
  keyboardInput = hid->getInputReport(1);
  keyboardInput->setCallbacks(new HidCharacteristicCallbacks());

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
  pCommandChar->setCallbacks(new GarminCommandCallbacks());

  pServer->start();

  NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
  pAdvertising->setAppearance(0x03C1);
  pAdvertising->addServiceUUID(hid->getHidService()->getUUID());
  pAdvertising->addServiceUUID(COMMAND_SERVICE_UUID);
  pAdvertising->enableScanResponse(true);
  pAdvertising->start();

  Serial.println("NimBLE Advertising ESP32S3-Keyboard gestartet");
}

void loop() {
  // 1. Pruefen auf 4-Sekunden-Reset waehrend Taste noch gedrueckt gehalten wird
  // 1. Pruefen auf 4-Sekunden-Reset waehrend Taste noch gedrueckt gehalten wird
  if (btnIsDown && !btnLongResetTriggered && (millis() - btnDownTime >= 4000)) {
    btnLongResetTriggered = true;
    prefs.putString("mac", "");
    savedGarminMac = "";
    macLockEnabled = false;
    if (pServer && currentGarminHandle != BLE_HS_CONN_HANDLE_NONE) {
      pServer->disconnect(currentGarminHandle);
    }
    garminConnected = false;
    currentGarminMac = "";
    currentGarminHandle = BLE_HS_CONN_HANDLE_NONE;
    restartAdvNeeded = true;

    tft.fillScreen(ST77XX_BLACK);
    tft.drawRect(0, 0, 160, 80, ST77XX_GREEN);
    tft.setTextColor(ST77XX_GREEN);
    tft.setTextSize(1);
    tft.setCursor(12, 24);
    tft.println("MAC-Lock geloescht!");
    tft.setCursor(12, 42);
    tft.setTextColor(ST77XX_WHITE);
    tft.println("Alle Garmin erlaubt");
    delay(1500);
    bothConnectedTimestamp = 0; // <-- GEÄNDERT: Startet Logo-Timer neu, sobald Garmin wieder verbindet
    drawStatusScreen();
  }

  // 2. Pruefen auf Loslassen des Tasters (per Interrupt exakt gemessen)
  if (btnReleasedEvent) {
    noInterrupts();
    unsigned long pressDuration = btnReleaseDuration;
    btnReleasedEvent = false;
    interrupts();

    if (btnLongResetTriggered) {
      btnLongResetTriggered = false;
    } else if (pressDuration >= 400) {
      // Mittlerer Druck (>= 400 ms): Screenshot-OS umschalten
      targetOS = (TargetOS)(((uint8_t)targetOS + 1) % 3);
      prefs.putUChar("os", (uint8_t)targetOS);
      tft.fillScreen(ST77XX_BLACK);
      tft.drawRect(0, 0, 160, 80, ST77XX_CYAN);
      tft.setTextSize(1);
      tft.setTextColor(ST77XX_CYAN);
      tft.setCursor(12, 20);
      tft.println("Screenshot-Modus:");
      tft.setTextColor(ST77XX_WHITE);
      tft.setCursor(12, 40);
      tft.println(getOsFullName(targetOS));
      delay(1300);
      bothConnectedTimestamp = millis();
      drawStatusScreen();
    } else {
      // Kurzer Klick (< 400 ms): Zwischen Status-Screen und Logo wechseln
      if (showingLogo) {
        bothConnectedTimestamp = millis(); // <-- GEÄNDERT: Kehrt nach 3 Sekunden wieder zum Logo zurück
        drawStatusScreen();
      } else {
        drawScrolledLogo();
      }
    }
  }

  uint8_t nextUsage = 0;
  uint8_t nextMod = 0;
  if (dequeueKey(nextUsage, nextMod)) {
    sendUsage(nextUsage, nextMod);
    return;
  }

  if (restartAdvNeeded) {
    restartAdvNeeded = false;
    bool stopAdv = (pServer->getConnectedCount() >= 2) ||
                   (garminConnected && hostConnected) ||
                   (garminConnected && !hostBleEnabled);
    if (stopAdv) {
      NimBLEDevice::stopAdvertising();
    } else {
      NimBLEDevice::startAdvertising();
    }
  }

  if (displayNeedsUpdate) {
    displayNeedsUpdate = false;
    drawStatusScreen();
    if (garminConnected && hostConnected) {
      setRgbLed(0, 220, 40, 12);
      if (bothConnectedTimestamp == 0) bothConnectedTimestamp = millis();
    } else if (garminConnected || hostConnected) {
      setRgbLed(0, 160, 255, 10);
      bothConnectedTimestamp = 0;
    } else {
      setRgbLed(255, 160, 0, 10);
      bothConnectedTimestamp = 0;
    }
  }

  if (garminConnected && hostConnected && !showingLogo && !btnIsDown && bothConnectedTimestamp > 0) {
    if (millis() - bothConnectedTimestamp >= 3000) drawScrolledLogo();
  }

  if (feedbackPending) {
    feedbackPending = false;
    feedbackActive = true;
    feedbackEndTime = millis() + 900;
    showKeyFeedbackBanner(feedbackType, feedbackChar);
  }

  if (feedbackActive) {
    if (millis() >= feedbackEndTime) {
      feedbackActive = false;
      if (garminConnected && hostConnected) setRgbLed(0, 220, 40, 12);
      if (showingLogo) drawScrolledLogo();
      else drawStatusScreen();
    }
  } else if (showingLogo && !btnIsDown) {
    if (millis() - lastScrollStep >= 60) {
      lastScrollStep = millis();
      logoScrollX = (logoScrollX + 2) % MYWHOOSH_LOGO_WIDTH;
      drawScrolledLogo();
    }
  }

  delay(1);
}
