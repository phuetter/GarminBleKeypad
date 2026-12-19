using Toybox.Application as App;
using Toybox.BluetoothLowEnergy as Ble;
using Toybox.System as Sys;
using Toybox.WatchUi as Ui;

const APP_VERSION = "1.0.0";

const SERVICE_UUID = "f3641400-00b0-4240-ba50-05ca45bf8abc";
const COMMAND_UUID = "f3641401-00b0-4240-ba50-05ca45bf8abc";
const ESP_NAME = "ESP32S3-Keyboard";
const BUTTON_CHARACTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
const BUTTON_LOWER = "abcdefghijklmnopqrstuvwxyz";
const KEY_PROPS = ["key1", "key2", "key3", "key4", "key5", "key6"];
const LABEL_PROPS = ["label1", "label2", "label3", "label4", "label5", "label6"];
const DEFAULT_LABELS = ["MW1", "MW2", "MW3", "MW4", "MW5", "MW6"];
const MAX_PENDING_WRITES = 12;

class BleKeypadApp extends App.AppBase {
    var _bleDelegate;
    var _serviceUuid;
    var _commandUuid;
    var _commandCharacteristic;
    var _device;

    var _status = "SUCHE ESP32";
    var _connected = false;
    var _scanning = false;
    var _pendingWrites = [];
    var _pendingWriteIndex = 0;
    var _writeInProgress = false;

    // Vorab angelegte BLE-Optionen (vermeidet Heap-Allokationen bei jedem Tastendruck)
    var _fastWriteOpts = {:writeType => Ble.WRITE_TYPE_DEFAULT};
    var _syncWriteOpts = {:writeType => Ble.WRITE_TYPE_WITH_RESPONSE};

    // Im RAM gecachte Einstellungen & fertige BLE-Pakete fuer minimale Latenz
    var _buttonLetters = ["2", "B", "C", "D", "E", "F"];
    var _buttonLabels = ["Wave", "MW 2", "MW 3", "MW 4", "MW 5", "MW 6"];
    var _keyPayloads = [[1, 50]b, [1, 66]b, [1, 67]b, [1, 68]b, [1, 69]b, [1, 70]b];
    var _keyStatusTexts = ["GESENDET 2", "GESENDET B", "GESENDET C", "GESENDET D", "GESENDET E", "GESENDET F"];
    var _printScreenPayload = [2]b;

    var _hostBle = true;
    var _macLock = false;
    var _targetOs = 0;
    var _queueLen = 8;
    var _screenW = 282;
    var _screenH = 470;

    function initialize() {
        AppBase.initialize();
        var dev = Sys.getDeviceSettings();
        if (dev != null) {
            _screenW = dev.screenWidth;
            _screenH = dev.screenHeight;
        }
        _serviceUuid = Ble.stringToUuid(SERVICE_UUID);
        _commandUuid = Ble.stringToUuid(COMMAND_UUID);
        _bleDelegate = new KeypadBleDelegate(self);
        Ble.setDelegate(_bleDelegate);
        Ble.registerProfile({
            :uuid => _serviceUuid,
            :characteristics => [{
                :uuid => _commandUuid,
                :descriptors => []
            }]
        });
    }

    function createMainMenu() {
        var menu = new Ui.Menu2({:title => "Einstellungen"});
        menu.addItem(new Ui.MenuItem("Garmin Tasten", "Tasten & Beschriftung", :menu_garmin, {}));
        menu.addItem(new Ui.MenuItem("Dongle Setup", "Host-BLE, MAC-Lock, OS", :menu_dongle, {}));
        return menu;
    }

    function getInitialView() {
        return [new KeypadView(), new KeypadInputDelegate()];
    }

    function getSettingsView() {
        return [createMainMenu(), new AppMainMenuDelegate()];
    }

    // Nutzt bewusst getProperty/setProperty: 100% absturzsicher beim USB-Sideloading vorhandener .SET-Dateien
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
        reloadCachedSettings();
    }

    function onStop(state) {
        setScanActive(false);
        if (_device != null) {
            Ble.unpairDevice(_device);
            _device = null;
        }
        _commandCharacteristic = null;
        _connected = false;
        _pendingWrites = [];
        _pendingWriteIndex = 0;
        _writeInProgress = false;
    }

    function onSettingsChanged() {
        reloadCachedSettings();
        Ui.requestUpdate();
    }

    function updateCachedKey(index) {
        var charIndex = getProperty(KEY_PROPS[index]);
        if (charIndex == null || charIndex < 0 || charIndex >= BUTTON_CHARACTERS.length()) {
            charIndex = (index == 0) ? 28 : index;
        }
        var letter = BUTTON_CHARACTERS.substring(charIndex, charIndex + 1);
        _buttonLetters[index] = letter;
        var chars = letter.toCharArray();
        _keyPayloads[index] = [1, chars[0]]b;
        _keyStatusTexts[index] = "GESENDET " + letter;

        var label = getProperty(LABEL_PROPS[index]);
        _buttonLabels[index] = (label == null || label.equals("")) ? DEFAULT_LABELS[index] : label;
    }

    function reloadCachedSettings() {
        for (var i = 0; i < 6; i += 1) {
            updateCachedKey(i);
        }
        var hostVal = getProperty("hostBle");
        _hostBle = (hostVal == null || hostVal == true);

        var lockVal = getProperty("macLock");
        _macLock = (lockVal != null && lockVal == true);

        var osVal = getProperty("targetOs");
        _targetOs = (osVal != null && osVal >= 0 && osVal <= 2) ? osVal : 0;

        var qVal = getProperty("queueLen");
        _queueLen = (qVal != null && qVal >= 1 && qVal <= 8) ? qVal : 8;
    }

    function setScanActive(active) {
        if (_scanning == active) { return; }
        _scanning = active;
        Ble.setScanState(active ? Ble.SCAN_STATE_SCANNING : Ble.SCAN_STATE_OFF);
    }

    function getButtonLetter(index) {
        return _buttonLetters[index];
    }

    function setButtonCharacter(index, text) {
        if (text == null || text.length() != 1) { return false; }
        var character = text.substring(0, 1);
        var foundIdx = BUTTON_CHARACTERS.find(character);
        if (foundIdx == null) {
            foundIdx = BUTTON_LOWER.find(character);
        }
        if (foundIdx != null) {
            setProperty(KEY_PROPS[index], foundIdx);
            updateCachedKey(index);
            return true;
        }
        return false;
    }

    function getButtonLabel(index) {
        return _buttonLabels[index];
    }

    function setButtonLabel(index, value) {
        setProperty(LABEL_PROPS[index], value);
        updateCachedKey(index);
    }

    function isHostBleEnabled() { return _hostBle; }

    function toggleHostBle() {
        _hostBle = !_hostBle;
        setProperty("hostBle", _hostBle);
        sendDongleCmd([6, _hostBle ? 1 : 0]b, _hostBle ? "HOST BLE: EIN" : "HOST BLE: GETRENNT");
        Ui.requestUpdate();
    }

    function isMacLockEnabled() { return _macLock; }

    function toggleMacLock() {
        _macLock = !_macLock;
        setProperty("macLock", _macLock);
        sendDongleCmd([3, _macLock ? 1 : 0]b, _macLock ? "MAC-LOCK EIN" : "MAC-LOCK AUS");
        Ui.requestUpdate();
    }

    function getTargetOs() { return _targetOs; }

    function cycleTargetOs() {
        _targetOs = (_targetOs + 1) % 3;
        setProperty("targetOs", _targetOs);
        var label = "OS: WINDOWS";
        if (_targetOs == 1) { label = "OS: iOS / iPad"; }
        else if (_targetOs == 2) { label = "OS: ANDROID"; }
        sendDongleCmd([4, _targetOs]b, label);
        Ui.requestUpdate();
    }

    function getQueueLen() { return _queueLen; }

    function changeQueueLen(delta) {
        var q = _queueLen + delta;
        if (q < 1) { q = 8; }
        if (q > 8) { q = 1; }
        _queueLen = q;
        setProperty("queueLen", q);
        sendDongleCmd([5, q]b, "QUEUE: " + q);
        Ui.requestUpdate();
    }

    // Direkter Fast-Path: sendet BLE-Paket sofort vor dem UI-Redraw, wenn keine Uebertragung aktiv ist
    function dispatchFastKeyWrite(payload, statusText) {
        if (_commandCharacteristic == null) {
            setStatus("NICHT VERBUNDEN");
            setScanActive(true);
            return;
        }
        if (!_hostBle) {
            setStatus("HOST BLE GETRENNT!");
            return;
        }
        if (!_writeInProgress && _pendingWriteIndex >= _pendingWrites.size()) {
            _writeInProgress = true;
            try {
                _commandCharacteristic.requestWrite(payload, _fastWriteOpts);
                setStatus(statusText);
                return;
            } catch (e) {
                _writeInProgress = false;
                setStatus("BLE SCHREIBFEHLER");
                return;
            }
        }
        requestCommandWrite(payload, statusText, _fastWriteOpts);
    }

    function requestCommandWrite(bytes, statusText, writeOpts) {
        if (_commandCharacteristic == null) {
            setStatus("NICHT VERBUNDEN");
            return false;
        }
        var activeQueued = _pendingWrites.size() - _pendingWriteIndex;
        if (activeQueued >= MAX_PENDING_WRITES) {
            return false;
        }
        if (_pendingWriteIndex > 4) {
            _pendingWrites = _pendingWrites.slice(_pendingWriteIndex, null);
            _pendingWriteIndex = 0;
        }
        _pendingWrites.add({:bytes => bytes, :statusText => statusText, :opts => writeOpts});
        sendNextCommandWrite();
        return true;
    }

    function sendNextCommandWrite() {
        if (_writeInProgress || _commandCharacteristic == null) {
            return;
        }
        if (_pendingWriteIndex >= _pendingWrites.size()) {
            if (_pendingWrites.size() > 0) {
                _pendingWrites = [];
                _pendingWriteIndex = 0;
            }
            return;
        }

        var request = _pendingWrites[_pendingWriteIndex];
        _pendingWriteIndex += 1;
        _writeInProgress = true;
        try {
            _commandCharacteristic.requestWrite(request[:bytes], request[:opts]);
            if (request[:statusText] != null) { setStatus(request[:statusText]); }
        } catch (e) {
            _writeInProgress = false;
            _pendingWrites = [];
            _pendingWriteIndex = 0;
            setStatus("BLE SCHREIBFEHLER");
        }
    }

    function sendDongleCmd(bytes, statusText) {
        requestCommandWrite(bytes, statusText, _syncWriteOpts);
    }

    function startSyncDongleSettings() {
        requestCommandWrite([3, _macLock ? 1 : 0]b, null, _syncWriteOpts);
        requestCommandWrite([4, _targetOs]b, null, _syncWriteOpts);
        requestCommandWrite([5, _queueLen]b, null, _syncWriteOpts);
        requestCommandWrite([6, _hostBle ? 1 : 0]b, null, _syncWriteOpts);
    }

    function onCommandWriteComplete(status) {
        _writeInProgress = false;
        if (status != Ble.STATUS_SUCCESS) {
            _pendingWrites = [];
            _pendingWriteIndex = 0;
            setStatus("SENDEN FEHLER");
            return;
        }
        sendNextCommandWrite();
    }

    // Zeichnet das Display nur neu, wenn sich der Statustext tatsaechlich aendert
    function setStatus(text) {
        if (!_status.equals(text)) {
            _status = text;
            Ui.requestUpdate();
        }
    }

    function forceStatusRefresh(text) {
        _status = text;
        Ui.requestUpdate();
    }

    function onScanResults(results) {
        var result = results.next();
        while (result != null) {
            var advertisesTargetService = false;
            var serviceUuids = result.getServiceUuids();
            if (serviceUuids != null) {
                var advertisedUuid = serviceUuids.next();
                while (advertisedUuid != null) {
                    if (advertisedUuid.equals(_serviceUuid)) {
                        advertisesTargetService = true;
                        break;
                    }
                    advertisedUuid = serviceUuids.next();
                }
            }

            var name = advertisesTargetService ? null : result.getDeviceName();
            if (advertisesTargetService || (name != null && name.equals(ESP_NAME))) {
                setScanActive(false);
                _device = Ble.pairDevice(result);
                if (_device != null) {
                    setStatus("KOPPLE ESP32...");
                    return;
                } else {
                    setScanActive(true);
                }
            }
            result = results.next();
        }
    }

    function onConnected(device, state) {
        if (state == Ble.CONNECTION_STATE_CONNECTED) {
            _device = device;
            var service = device.getService(_serviceUuid);
            if (service != null) {
                _commandCharacteristic = service.getCharacteristic(_commandUuid);
            }
            if (_commandCharacteristic != null) {
                _connected = true;
                forceStatusRefresh(_hostBle ? "BEREIT" : "HOST GETRENNT");
                _pendingWrites = [];
                _pendingWriteIndex = 0;
                _writeInProgress = false;
                startSyncDongleSettings();
            } else {
                _connected = false;
                forceStatusRefresh("GATT RETRY...");
                Ble.unpairDevice(device);
                _device = null;
                setScanActive(true);
            }
        } else {
            _commandCharacteristic = null;
            _connected = false;
            _pendingWrites = [];
            _pendingWriteIndex = 0;
            _writeInProgress = false;
            if (_device != null) {
                Ble.unpairDevice(_device);
                _device = null;
            }
            forceStatusRefresh("SUCHE ESP32...");
            setScanActive(true);
        }
    }

    function onProfileRegister(uuid, status) {
        if (status != Ble.STATUS_SUCCESS) {
            _connected = false;
            forceStatusRefresh("BLE PROFIL FEHLER");
        } else {
            setStatus("SUCHE ESP32...");
            setScanActive(true);
        }
    }

    function pressButton(index) {
        dispatchFastKeyWrite(_keyPayloads[index], _keyStatusTexts[index]);
    }

    function sendLetter(letter) {
        var charArray = letter.toCharArray();
        dispatchFastKeyWrite([1, charArray[0]]b, "GESENDET " + letter);
    }

    function sendPrintScreen() {
        dispatchFastKeyWrite(_printScreenPayload, "PRINT SCREEN");
    }
}

class KeypadBleDelegate extends Ble.BleDelegate {
    var _app;
    function initialize(app) {
        BleDelegate.initialize();
        _app = app;
    }
    function onProfileRegister(uuid, status)        { _app.onProfileRegister(uuid, status); }
    function onScanResults(results)                 { _app.onScanResults(results); }
    function onConnectedStateChanged(device, state) { _app.onConnected(device, state); }
    function onCharacteristicWrite(chr, status)     { _app.onCommandWriteComplete(status); }
}
