/*
 * ESP32-S3 Dual BLE Peripheral (Arduino-ESP32 Core 4.x / NimBLE) + ST7735 Display
 * Bridge zwischen Windows/iOS/Android (HID Keyboard) und Garmin Edge 1040 (Connect IQ)
 */
#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <Preferences.h>
#include <BLE.h>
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

static BLEServer server;
static BLECharacteristic keyboardInput;

static volatile bool hostConnected      = false;
static volatile bool garminConnected    = false;
static volatile bool displayNeedsUpdate = true;
static volatile bool restartAdvNeeded   = false;

static String savedGarminMac   = "";
static String currentGarminMac = "";
static String currentHostMac   = "";
static bool   macLockEnabled   = false;

static bool showingLogo = false;
static unsigned long bothConnectedTimestamp = 0;

static int logoScrollX = 0;
static unsigned long lastScrollStep = 0;
static uint16_t lineBuffer[MYWHOOSH_LOGO_WIDTH];

// Feedback: 1=Wave, 2=Shot, 3=Key, 4=MAC Lock EIN, 5=MAC Lock AUS, 6=OS/Queue Update
static volatile bool feedbackPending = false;
static volatile uint8_t feedbackType = 0;
static volatile char feedbackChar = 0;
static String feedbackCustomText = "";
static bool feedbackActive = false;
static unsigned long feedbackEndTime = 0;

// Dynamisch konfigurierbare FIFO-Queue (1..8)
#define KEY_QUEUE_MAX 8
static uint8_t maxQueueLen = 8;
static uint8_t keyQueueUsage[KEY_QUEUE_MAX];
static uint8_t keyQueueMod[KEY_QUEUE_MAX];
static volatile uint8_t queueHead = 0;
static volatile uint8_t queueTail = 0;
static portMUX_TYPE queueMux = portMUX_INITIALIZER_UNLOCKED;

static uint8_t getQueueCount() {
  if (queueHead >= queueTail) return queueHead - queueTail;
  return KEY_QUEUE_MAX - queueTail + queueHead;
}

static bool enqueueKey(uint8_t usage, uint8_t modifiers) {
  bool added = false;
  portENTER_CRITICAL(&queueMux);
  if (getQueueCount() < maxQueueLen) {
    uint8_t nextHead = (queueHead + 1) % KEY_QUEUE_MAX;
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
    queueTail = (queueTail + 1) % KEY_QUEUE_MAX;
    hasItem = true;
  }
  portEXIT_CRITICAL(&queueMux);
  return hasItem;
}

static const uint8_t keyboardReportMap[] = {
  0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,
  0x85, 0x01, // Report ID 1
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
  tft.setTextColor(hostConnected ? ST77XX_GREEN : ST77XX_YELLOW);
  tft.println(hostConnected ? "Connected" : "Warte...");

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
  if (!keyboardInput) return;
  size_t subscribers = keyboardInput.getSubscribedCount();
  if (subscribers == 0) {
    Serial.println("HID key dropped: no report subscribers");
    return;
  }
  KeyboardReport report = {};
  report.modifiers = modifiers;
  report.keys[0] = usage;
  keyboardInput.setValue((uint8_t*)&report, sizeof(report));
  BTStatus notifyStatus = keyboardInput.notify();
  if (notifyStatus != BTStatus::OK) {
    Serial.printf("HID key notify failed: %s\n", notifyStatus.toString());
  }
  delay(50);
  KeyboardReport release = {};
  keyboardInput.setValue((uint8_t*)&release, sizeof(release));
  notifyStatus = keyboardInput.notify();
  if (notifyStatus != BTStatus::OK) {
    Serial.printf("HID key release failed: %s\n", notifyStatus.toString());
  }
  delay(15);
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

void setup() {
  Serial.begin(115200);
  pinMode(BOOT_PIN, INPUT_PULLUP);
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
  if (savedQ >= 1 && savedQ <= KEY_QUEUE_MAX) maxQueueLen = savedQ;

  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, LOW);
  tftSPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.initR(INITR_MINI160x80_PLUGIN);
  tft.setRotation(3);
  tft.invertDisplay(true);
  drawStatusScreen();

  if (BLE.begin(DEVICE_NAME) != BTStatus::OK) {
    Serial.println("BLE initialization failed");
    return;
  }

  BLESecurity security = BLE.getSecurity();
  security.setIOCapability(BLEIOCapability::NoInputNoOutput);
  security.setAuthenticationMode(true, false, true);

  server = BLE.createServer();

  server.onConnect([](BLEServer &srv, const BLEConnInfo &connInfo) {
    Serial.printf("BLE client connected; links=%u\n", srv.getConnectedCount());
    displayNeedsUpdate = true;
    if (srv.getConnectedCount() < 2) {
      restartAdvNeeded = true;
    }
  });

  server.onDisconnect([](BLEServer &srv, const BLEConnInfo &connInfo, uint8_t reason) {
    String peerMac = connInfo.getAddress().toString();
    peerMac.toLowerCase();
    const char *role = peerMac == currentHostMac ? "host" :
                       peerMac == currentGarminMac ? "garmin" : "unknown";
    Serial.printf("BLE %s disconnected; reason=0x%02X, links=%u\n",
                  role, reason, srv.getConnectedCount());
    if (peerMac == currentHostMac) {
      hostConnected = false;
      currentHostMac = "";
      bothConnectedTimestamp = 0;
    }
    if (peerMac == currentGarminMac) {
      garminConnected = false;
      currentGarminMac = "";
      bothConnectedTimestamp = 0;
    }
    if (srv.getConnectedCount() == 0) {
      hostConnected = false;
      garminConnected = false;
      currentHostMac = "";
      currentGarminMac = "";
      bothConnectedTimestamp = 0;
    }
    displayNeedsUpdate = true;
    restartAdvNeeded = true;
  });

  BLEHIDDevice hid(server);
  keyboardInput = hid.inputReport(1);

  keyboardInput.onSubscribe([](BLECharacteristic &characteristic, const BLEConnInfo &connInfo, uint16_t subscription) {
    String hMac = connInfo.getAddress().toString();
    hMac.toLowerCase();
    hostConnected = characteristic.getSubscribedCount() > 0;
    Serial.printf("HID report subscription %s; subscribers=%u\n",
                  subscription != 0 ? "enabled" : "disabled",
                  (unsigned)characteristic.getSubscribedCount());
    if (hostConnected) {
      currentHostMac = hMac;
      if (currentGarminMac == hMac) {
        currentGarminMac = "";
        garminConnected = (server.getConnectedCount() > 1);
      }
    } else if (currentHostMac == hMac) {
      currentHostMac = "";
    }
    displayNeedsUpdate = true;
    if (server.getConnectedCount() < 2) {
      restartAdvNeeded = true;
    }
  });
  keyboardInput.onStatus([](BLECharacteristic &, BLECharacteristic::NotifyStatus status, uint32_t code) {
    Serial.printf("HID report delivery status=%u code=%lu\n",
                  (unsigned)status, (unsigned long)code);
  });

  hid.manufacturer("LilyGO");
  hid.pnp(0x02, 0x05ac, 0x820a, 0x0210);
  hid.hidInfo(0x00, 0x02);
  hid.reportMap(keyboardReportMap, sizeof(keyboardReportMap));
  hid.setBatteryLevel(100);

  uint8_t protoMode = 0x01;
  hid.protocolMode().setValue(&protoMode, 1);

  BLEService commandService = server.createService(COMMAND_SERVICE_UUID);
  BLECharacteristic commandCharacteristic = commandService.createCharacteristic(
    COMMAND_CHAR_UUID,
    BLEProperty::Write | BLEProperty::WriteNR,
    BLEPermission::WriteOpen
  );

  commandCharacteristic.onWrite([](BLECharacteristic &characteristic, const BLEConnInfo &connInfo) {
    String peerMac = connInfo.getAddress().toString();
    peerMac.toLowerCase();
    if (peerMac == currentHostMac) return;

    if (macLockEnabled && savedGarminMac.length() > 0 && peerMac != savedGarminMac) {
      Serial.println("BLE client rejected by MAC lock");
      server.disconnect(connInfo.getHandle());
      return;
    }

    if (!garminConnected || currentGarminMac != peerMac) {
      currentGarminMac = peerMac;
      garminConnected = true;
      displayNeedsUpdate = true;
    }

    size_t length = 0;
    const uint8_t *value = characteristic.getValue(&length);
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
      Serial.printf("MAC lock requested: %s\n", enableLock ? "ON" : "OFF");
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
      Serial.printf("MAC lock is now %s\n", macLockEnabled ? "ON" : "OFF");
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
      if (value[1] >= 1 && value[1] <= KEY_QUEUE_MAX) {
        maxQueueLen = value[1];
        prefs.putUChar("qlen", maxQueueLen);
        feedbackCustomText = "QUEUE: ";
        feedbackCustomText += String(maxQueueLen);
        feedbackType = 6;
        feedbackPending = true;
        displayNeedsUpdate = true;
      }
    }
  });

  if (server.start() != BTStatus::OK) {
    Serial.println("GATT server start failed");
    return;
  }

  // BLEHIDDevice advertises HID UUID 0x1812; add the Garmin UUID alongside it.
  BLEAdvertising advertising = BLE.getAdvertising();
  advertising.setAppearance(BLE_APPEARANCE_HID_KEYBOARD);
  advertising.addServiceUUID(BLEUUID(COMMAND_SERVICE_UUID));
  advertising.setScanResponse(true);
  if (advertising.start() != BTStatus::OK) {
    Serial.println("BLE advertising start failed");
    return;
  }
  Serial.println("Advertising ESP32S3-Keyboard");
}

void loop() {
  static bool btnWasPressed = false;
  static unsigned long btnPressStart = 0;
  static bool resetHandled = false;

  bool btnDown = (digitalRead(BOOT_PIN) == LOW);
  if (btnDown) {
    if (!btnWasPressed) {
      btnWasPressed = true;
      btnPressStart = millis();
      resetHandled = false;
    } else if (!resetHandled && (millis() - btnPressStart >= 4000)) {
      resetHandled = true;
      prefs.putString("mac", "");
      savedGarminMac = "";
      macLockEnabled = false;
      garminConnected = false;
      currentGarminMac = "";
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
      bothConnectedTimestamp = millis();
      drawStatusScreen();
    }
  } else if (btnWasPressed) {
    unsigned long pressDuration = millis() - btnPressStart;
    if (!resetHandled) {
      if (pressDuration >= 400) {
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
      } else if (pressDuration >= 30) {
        if (showingLogo) {
          bothConnectedTimestamp = 0;
          drawStatusScreen();
        } else {
          drawScrolledLogo();
        }
      }
    }
    btnWasPressed = false;
  }

  uint8_t nextUsage = 0;
  uint8_t nextMod = 0;
  if (dequeueKey(nextUsage, nextMod)) {
    sendUsage(nextUsage, nextMod);
  }

  if (restartAdvNeeded) {
    restartAdvNeeded = false;
    if (server.getConnectedCount() >= 2 || (garminConnected && hostConnected)) {
      BLE.getAdvertising().stop();
    } else {
      delay(50);
      BLE.getAdvertising().start();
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

  if (garminConnected && hostConnected && !showingLogo && !btnDown && bothConnectedTimestamp > 0) {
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
  } else if (showingLogo && !btnDown) {
    if (millis() - lastScrollStep >= 45) {
      lastScrollStep = millis();
      logoScrollX = (logoScrollX + 2) % MYWHOOSH_LOGO_WIDTH;
      drawScrolledLogo();
    }
  }

  delay(5);
}
