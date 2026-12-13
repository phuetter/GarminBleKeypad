using Toybox.Application as App;
using Toybox.Graphics as Gfx;
using Toybox.System as Sys;
using Toybox.WatchUi as Ui;

class AppMainMenuDelegate extends Ui.Menu2InputDelegate {
    function initialize() {
        Menu2InputDelegate.initialize();
    }

    function onSelect(item) {
        var id = item.getId();
        if (id == :menu_garmin) {
            Ui.pushView(new KeypadSettingsView(), new KeypadSettingsDelegate(), Ui.SLIDE_UP);
        } else if (id == :menu_dongle) {
            Ui.pushView(new DongleSettingsView(), new DongleSettingsDelegate(), Ui.SLIDE_UP);
        }
    }

    function onBack() {
        Ui.popView(Ui.SLIDE_DOWN);
    }
}

function openAppMainMenu() {
    var menu = new Ui.Menu2({:title => "Einstellungen"});
    menu.addItem(new Ui.MenuItem("Garmin Tasten", "Tasten & Beschriftung", :menu_garmin, {}));
    menu.addItem(new Ui.MenuItem("Dongle Setup", "Host-BLE, MAC-Lock, OS", :menu_dongle, {}));
    Ui.pushView(menu, new AppMainMenuDelegate(), Ui.SLIDE_UP);
}

class DongleSettingsView extends Ui.View {
    function initialize() { View.initialize(); }

    function drawToggleSwitch(dc, y, h, w, title, subtitle, isOn, onBorderColor) {
        dc.setColor(0x222222, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, y, w - 20, h, 8);
        dc.setColor(isOn ? onBorderColor : Gfx.COLOR_DK_GRAY, Gfx.COLOR_BLACK);
        dc.drawRoundedRectangle(10, y, w - 20, h, 8);

        dc.setColor(Gfx.COLOR_WHITE, 0x222222);
        dc.drawText(20, y + 8, Gfx.FONT_SMALL, title, Gfx.TEXT_JUSTIFY_LEFT);
        dc.setColor(isOn ? Gfx.COLOR_LT_GRAY : Gfx.COLOR_ORANGE, 0x222222);
        dc.drawText(20, y + 34, Gfx.FONT_XTINY, subtitle, Gfx.TEXT_JUSTIFY_LEFT);

        var swW = 76;
        var swH = 28;
        var swX = w - 20 - swW;
        var swY = y + (h - swH) / 2;
        var pillColor = isOn ? Gfx.COLOR_DK_GREEN : Gfx.COLOR_DK_RED;
        dc.setColor(pillColor, 0x222222);
        dc.fillRoundedRectangle(swX, swY, swW, swH, 14);
        dc.setColor(Gfx.COLOR_WHITE, pillColor);
        if (isOn) {
            dc.drawText(swX + 24, swY + 5, Gfx.FONT_XTINY, "EIN", Gfx.TEXT_JUSTIFY_CENTER);
            dc.fillCircle(swX + swW - 14, swY + swH / 2, 10);
        } else {
            dc.drawText(swX + swW - 24, swY + 5, Gfx.FONT_XTINY, "AUS", Gfx.TEXT_JUSTIFY_CENTER);
            dc.setColor(Gfx.COLOR_LT_GRAY, pillColor);
            dc.fillCircle(swX + 14, swY + swH / 2, 10);
        }
    }

    function onUpdate(dc) {
        var w = dc.getWidth();
        var h = dc.getHeight();
        var app = App.getApp();
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_BLACK);
        dc.clear();
        dc.drawText(w / 2, 6, Gfx.FONT_SMALL, "DONGLE SETUP", Gfx.TEXT_JUSTIFY_CENTER);

        // 1. Grafischer Kippschalter: HOST BLE (iOS / Win / Android Tastatur)
        var isHostOn = app.isHostBleEnabled();
        drawToggleSwitch(
            dc, 36, 62, w,
            "Host BLE",
            isHostOn ? "Tastatur aktiv" : "Getrennt (iOS Tast.)",
            isHostOn,
            Gfx.COLOR_GREEN
        );

        // 2. Grafischer Kippschalter: MAC-LOCK
        var isLocked = app.isMacLockEnabled();
        drawToggleSwitch(
            dc, 106, 62, w,
            "MAC-Lock",
            isLocked ? "Nur dieser Garmin" : "Alle Garmins",
            isLocked,
            Gfx.COLOR_ORANGE
        );

        // 3. Ziel-OS Auswahl (Windows / iOS / Android)
        var osIdx = app.getTargetOs();
        var osLabel = "WINDOWS";
        if (osIdx == 1) { osLabel = "iOS / iPadOS"; }
        else if (osIdx == 2) { osLabel = "ANDROID"; }

        dc.setColor(Gfx.COLOR_DK_BLUE, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, 176, w - 20, 64, 8);
        dc.setColor(Gfx.COLOR_LT_GRAY, Gfx.COLOR_DK_BLUE);
        dc.drawText(w / 2, 182, Gfx.FONT_XTINY, "SCREENSHOT ZIEL-OS", Gfx.TEXT_JUSTIFY_CENTER);
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_DK_BLUE);
        dc.drawText(w / 2, 204, Gfx.FONT_MEDIUM, osLabel, Gfx.TEXT_JUSTIFY_CENTER);

        // 4. Queue-Laenge 1..8
        dc.setColor(0x222222, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, 248, w - 20, 64, 8);
        dc.setColor(Gfx.COLOR_LT_GRAY, 0x222222);
        dc.drawText(w / 2, 254, Gfx.FONT_XTINY, "TASTEN-QUEUE (1 - 8)", Gfx.TEXT_JUSTIFY_CENTER);
        dc.setColor(Gfx.COLOR_WHITE, 0x222222);
        dc.drawText(42, 274, Gfx.FONT_LARGE, "-", Gfx.TEXT_JUSTIFY_CENTER);
        dc.drawText(w / 2, 274, Gfx.FONT_LARGE, app.getQueueLen().toString(), Gfx.TEXT_JUSTIFY_CENTER);
        dc.drawText(w - 42, 274, Gfx.FONT_LARGE, "+", Gfx.TEXT_JUSTIFY_CENTER);

        // ZURUECK-Button
        dc.setColor(Gfx.COLOR_DK_GRAY, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, h - 48, w - 20, 40, 6);
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_DK_GRAY);
        dc.drawText(w / 2, h - 38, Gfx.FONT_SMALL, "ZURÜCK", Gfx.TEXT_JUSTIFY_CENTER);
    }
}

class DongleSettingsDelegate extends Ui.InputDelegate {
    function initialize() { InputDelegate.initialize(); }

    function onTap(event) {
        var xy = event.getCoordinates();
        var x = xy[0];
        var y = xy[1];
        var w = Sys.getDeviceSettings().screenWidth;
        var h = Sys.getDeviceSettings().screenHeight;
        var app = App.getApp();

        if (y >= h - 52) {
            Ui.popView(Ui.SLIDE_DOWN);
            return true;
        }
        if (y >= 36 && y <= 98) {
            app.toggleHostBle();
            return true;
        }
        if (y >= 106 && y <= 168) {
            app.toggleMacLock();
            return true;
        }
        if (y >= 176 && y <= 240) {
            app.cycleTargetOs();
            return true;
        }
        if (y >= 248 && y <= 312) {
            app.changeQueueLen(x < w / 2 ? -1 : 1);
            return true;
        }
        return true;
    }
}
