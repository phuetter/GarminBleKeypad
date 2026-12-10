/*
 * ESP32-S3 dual BLE peripheral (Arduino-ESP32 Core 4.x):
 *   - Custom GATT command service for Garmin Connect IQ
 *   - BLE HID keyboard for Windows
 *
 * Select an ESP32-S3 board in Arduino IDE. This sketch uses the Core 4 BLE
 * API (<BLE.h>), not the legacy BLEDevice.h API from Core 3.x.
 */
#include <BLE.h>

static const char *DEVICE_NAME = "ESP32S3-Keyboard";
static const char *COMMAND_SERVICE_UUID = "f3641400-00b0-4240-ba50-05ca45bf8abc";
static const char *COMMAND_CHAR_UUID    = "f3641401-00b0-4240-ba50-05ca45bf8abc";

static BLEServer server;
static BLECharacteristic keyboardInput;
static bool windowsConnected = false;
static volatile bool pendingKey = false;
static volatile uint8_t pendingUsage = 0;
static volatile uint8_t pendingModifiers = 0;

// Standard keyboard report: modifier, reserved, six simultaneous usages.
static const uint8_t keyboardReportMap[] = {
  0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01,
  0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00,
  0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
  0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
  0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65,
  0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
  0xC0
};

struct KeyboardReport { uint8_t modifiers; uint8_t reserved; uint8_t keys[6]; };

static void sendUsage(uint8_t usage, uint8_t modifiers = 0) {
  if (!windowsConnected || !keyboardInput) return;
  KeyboardReport report = {};
  report.modifiers = modifiers;
  report.keys[0] = usage;
  keyboardInput.setValue(report);
  keyboardInput.notify();
  delay(25);
  KeyboardReport release = {};
  keyboardInput.setValue(release);
  keyboardInput.notify();
}

static void sendAsciiKey(uint8_t ascii) {
  // Uppercase A-Z is HID usage 0x04-0x1d with left Shift.
  if (ascii >= 'A' && ascii <= 'Z') {
    pendingUsage = 0x04 + (ascii - 'A');
    pendingModifiers = 0x02;
    pendingKey = true;
  } else if (ascii >= 'a' && ascii <= 'z') {
    pendingUsage = 0x04 + (ascii - 'a');
    pendingModifiers = 0;
    pendingKey = true;
  } else if (ascii >= '1' && ascii <= '9') {
    // HID usages 0x1e-0x26 are the number-row keys 1-9.
    pendingUsage = 0x1e + (ascii - '1');
    pendingModifiers = 0;
    pendingKey = true;
  } else if (ascii == '0') {
    // HID usage 0x27 is the number-row key 0.
    pendingUsage = 0x27;
    pendingModifiers = 0;
    pendingKey = true;
  }
}

void setup() {
  Serial.begin(115200);
  if (BLE.begin(DEVICE_NAME) != BTStatus::OK) {
    Serial.println("BLE initialization failed");
    return;
  }

  // BLE HID keyboards need a bonded/encrypted link on many Windows versions.
  // NoInputNoOutput selects Just Works pairing (no PIN/display required).
  BLESecurity security = BLE.getSecurity();
  security.setIOCapability(BLEIOCapability::NoInputNoOutput);
  security.setAuthenticationMode(true, false, true); // bonding, no MITM, LE Secure Connections

  server = BLE.createServer();

  BLEHIDDevice hid(server);
  keyboardInput = hid.inputReport(1);
  // Windows subscribes to the HID input report; the Garmin only writes to
  // the command characteristic, so its connection does not count as a PC.
  keyboardInput.onSubscribe([](BLECharacteristic &, const BLEConnInfo &, uint16_t subscription) {
    windowsConnected = (subscription != 0);
    Serial.println(windowsConnected ? "Windows HID subscribed" : "Windows HID unsubscribed");
  });
  hid.manufacturer("Codex prototype");
  hid.pnp(0x02, 0x303A, 0x1001, 0x0100);
  hid.hidInfo(0x00, 0x01);
  hid.reportMap(keyboardReportMap, sizeof(keyboardReportMap));
  hid.setBatteryLevel(100);

  BLEService commandService = server.createService(COMMAND_SERVICE_UUID);
  BLECharacteristic commandCharacteristic = commandService.createCharacteristic(
    COMMAND_CHAR_UUID,
    BLEProperty::Write | BLEProperty::WriteNR,
    BLEPermission::WriteOpen
  );
  commandCharacteristic.onWrite([](BLECharacteristic &characteristic, const BLEConnInfo &) {
    size_t length = 0;
    const uint8_t *value = characteristic.getValue(&length);
    if (value == nullptr || length == 0) return;

    const uint8_t command = value[0];
    if (command == 0x01 && length >= 2) {
      sendAsciiKey(value[1]);
    } else if (command == 0x02) {
      // HID Keyboard usage 0x46 = Print Screen / SysRq.
      pendingUsage = 0x46;
      pendingModifiers = 0;
      pendingKey = true;
    }
  });

  // Register all HID and custom GATT services together.
  if (server.start() != BTStatus::OK) {
    Serial.println("GATT server start failed");
    return;
  }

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
  if (pendingKey) {
    // Copy first, then clear the flag before doing BLE notifications.
    const uint8_t usage = pendingUsage;
    const uint8_t modifiers = pendingModifiers;
    pendingKey = false;
    sendUsage(usage, modifiers);
  }
  delay(5);
}

