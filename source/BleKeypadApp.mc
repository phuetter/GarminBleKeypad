using Toybox.Application as App;
using Toybox.BluetoothLowEnergy as Ble;
using Toybox.Lang as Lang;
using Toybox.WatchUi as Ui;

const SERVICE_UUID = "f3641400-00b0-4240-ba50-05ca45bf8abc";
const COMMAND_UUID = "f3641401-00b0-4240-ba50-05ca45bf8abc";
const ESP_NAME = "ESP32S3-Keyboard";
const BUTTON_CHARACTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

class BleKeypadApp extends App.AppBase {
    var _bleDelegate;
    var _commandCharacteristic;
    var _status = "SUCHE ESP32";
    var _device;
    var _connected = false;
    var _syncStep = 0;

    function initialize() {
        AppBase.initialize();
        _bleDelegate = new KeypadBleDelegate(self);
        Ble.setDelegate(_bleDelegate);
        Ble.registerProfile({
            :uuid => Ble.stringToUuid(SERVICE_UUID),
            :characteristics => [{
                :uuid => Ble.stringToUuid(COMMAND_UUID),
                :descriptors => []
            }]
        });
    }

    function getInitialView() {
        return [new KeypadView(), new KeypadInputDelegate()];
    }

    function getSettingsView() {
        var menu = new Ui.Menu2({:title => "Einstellungen"});
        menu.addItem(new Ui.MenuItem("Garmin Tasten", "Tasten & Beschriftung", :menu_garmin, {}));
        menu.addItem(new Ui.MenuItem("Dongle Setup", "MAC-Lock, OS, Queue", :menu_dongle, {}));
        return [menu, new AppMainMenuDelegate()];
    }

    function onStart(state) {
        var defaultsVersion = getProperty("keyDefaultsVersion");
        if (defaultsVersion == null || defaultsVersion < 1) {
            var firstKey = getProperty("key1");
            if (firstKey == null || firstKey == 0) { setProperty("key1", 28); }
            var firstLabel = getProperty("label1");
            if (firstLabel == null || firstLabel.equals("MW 1") || firstLabel.equals("MW1")) {
                setProperty("label1", "Wave");
            }
            setProperty("keyDefaultsVersion", 1);
        }
    }

    function getButtonLetter(index) {
        var key = "key" + (index + 1);
        var charIndex = getProperty(key);
        if (charIndex == null || charIndex < 0 || charIndex >= BUTTON_CHARACTERS.length()) {
            charIndex = index == 0 ? 28 : index;
        }
        return BUTTON_CHARACTERS.substring(charIndex, charIndex + 1);
    }

    function setButtonCharacter(index, text) {
        if (text == null || text.length() != 1) { return false; }
        var character = text.substring(0, 1);
        var lower = "abcdefghijklmnopqrstuvwxyz";
        for (var i = 0; i < BUTTON_CHARACTERS.length(); i += 1) {
            if (BUTTON_CHARACTERS.substring(i, i + 1).equals(character)) {
                setProperty("key" + (index + 1), i);
                return true;
            }
        }
        for (var j = 0; j < lower.length(); j += 1) {
            if (lower.substring(j, j + 1).equals(character)) {
                setProperty("key" + (index + 1), j);
                return true;
            }
        }
        return false;
    }

    function getButtonLabel(index) {
        var key = "label" + (index + 1);
        var label = getProperty(key);
        if (label == null || label.equals("")) {
            return "MW" + (index + 1);
        }
        return label;
    }

    function isMacLockEnabled() {
        var val = getProperty("macLock");
        return (val != null && val == true);
    }

    function toggleMacLock() {
        var newState = !isMacLockEnabled();
        setProperty("macLock", newState);
        sendDongleCmd([3, newState ? 1 : 0]b, newState ? "MAC-LOCK EIN" : "MAC-LOCK AUS");
        Ui.requestUpdate();
    }

    function getTargetOs() {
        var val = getProperty("targetOs");
        return (val != null && val >= 0 && val <= 2) ? val : 0;
    }

    function cycleTargetOs() {
        var nextOs = (getTargetOs() + 1) % 3;
        setProperty("targetOs", nextOs);
        var label = "OS: WINDOWS";
        if (nextOs == 1) { label = "OS: iOS / iPad"; }
        else if (nextOs == 2) { label = "OS: ANDROID"; }
        sendDongleCmd([4, nextOs]b, label);
        Ui.requestUpdate();
    }

    function getQueueLen() {
        var val = getProperty("queueLen");
        return (val != null && val >= 1 && val <= 8) ? val : 8;
    }

    function changeQueueLen(delta) {
        var q = getQueueLen() + delta;
        if (q < 1) { q = 8; }
        if (q > 8) { q = 1; }
        setProperty("queueLen", q);
        sendDongleCmd([5, q]b, "QUEUE: " + q);
        Ui.requestUpdate();
    }

    function requestCommandWrite(bytes, statusText) {
        if (_commandCharacteristic == null) {
            setStatus("NICHT VERBUNDEN");
            return false;
        }
        try {
            _commandCharacteristic.requestWrite(bytes, {:writeType => Ble.WRITE_TYPE_WITH_RESPONSE});
            if (statusText != null) { setStatus(statusText); }
            return true;
        } catch (e) {
            _commandCharacteristic = null;
            _connected = false;
            _syncStep = 0;
            setStatus("BLE SCHREIBFEHLER");
            return false;
        }
    }

    function sendDongleCmd(bytes, statusText) {
        requestCommandWrite(bytes, statusText);
    }
    function startSyncDongleSettings() {
        _syncStep = 1;
        processNextSync();
    }

    function processNextSync() {
        if (_commandCharacteristic == null || _syncStep == 0) {
            return;
        }
        if (_syncStep == 1) {
            _syncStep = 2;
            requestCommandWrite([3, isMacLockEnabled() ? 1 : 0]b, null);
        } else if (_syncStep == 2) {
            _syncStep = 3;
            requestCommandWrite([4, getTargetOs()]b, null);
        } else if (_syncStep == 3) {
            _syncStep = 0;
            requestCommandWrite([5, getQueueLen()]b, null);
        }
    }

    function setStatus(text) {
        _status = text;
        Ui.requestUpdate();
    }

    function onScanResults(results) {
        var result = results.next();
        var targetService = Ble.stringToUuid(SERVICE_UUID);
        while (result != null) {
            var name = result.getDeviceName();
            var serviceUuids = result.getServiceUuids();
            var advertisesTargetService = false;
            if (serviceUuids != null) {
                var advertisedUuid = serviceUuids.next();
                while (advertisedUuid != null) {
                    if (advertisedUuid.equals(targetService)) {
                        advertisesTargetService = true;
                        break;
                    }
                    advertisedUuid = serviceUuids.next();
                }
            }

            if ((name != null && name.equals(ESP_NAME)) || advertisesTargetService) {
                _device = Ble.pairDevice(result);
                if (_device != null) {
                    setStatus("KOPPLE ESP32...");
                    Ble.setScanState(Ble.SCAN_STATE_OFF);
                    return;
                }
            }
            result = results.next();
        }
    }

    function onConnected(device, state) {
        if (state == Ble.CONNECTION_STATE_CONNECTED) {
            var service = device.getService(Ble.stringToUuid(SERVICE_UUID));
            if (service != null) {
                _commandCharacteristic = service.getCharacteristic(Ble.stringToUuid(COMMAND_UUID));
            }
            _connected = _commandCharacteristic != null;
            setStatus(_connected ? "BEREIT" : "GATT FEHLT");
            if (_connected) {
                startSyncDongleSettings();
            }
        } else {
            _commandCharacteristic = null;
            _connected = false;
            _syncStep = 0;
            setStatus("GETRENNT");
            Ble.setScanState(Ble.SCAN_STATE_SCANNING);
        }
    }

    function onProfileRegister(uuid, status) {
        if (status != Ble.STATUS_SUCCESS) {
            _connected = false;
            setStatus("BLE PROFIL FEHLER");
        } else {
            Ble.setScanState(Ble.SCAN_STATE_SCANNING);
        }
    }

    function sendLetter(letter) {
        if (_commandCharacteristic == null) {
            setStatus("NICHT VERBUNDEN");
            Ble.setScanState(Ble.SCAN_STATE_SCANNING);
            return;
        }
        var charArray = letter.toCharArray();
        var bytes = [1, charArray[0]]b;
        requestCommandWrite(bytes, "GESENDET " + letter);
    }

    function sendPrintScreen() {
        if (_commandCharacteristic == null) {
            setStatus("NICHT VERBUNDEN");
            Ble.setScanState(Ble.SCAN_STATE_SCANNING);
            return;
        }
        requestCommandWrite([2]b, "PRINT SCREEN");
    }
}

class KeypadBleDelegate extends Ble.BleDelegate {
    var _app;
    function initialize(app) {
        BleDelegate.initialize();
        _app = app;
    }
    function onProfileRegister(uuid, status) { _app.onProfileRegister(uuid, status); }
    function onScanResults(results) { _app.onScanResults(results); }
    function onConnectedStateChanged(device, state) { _app.onConnected(device, state); }
    function onCharacteristicWrite(characteristic, status) {
        if (status != Ble.STATUS_SUCCESS) {
            _app.setStatus("SENDEN FEHLER");
            _app._syncStep = 0;
        } else {
            _app.processNextSync();
        }
    }
}



