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
    menu.addItem(new Ui.MenuItem("Dongle Setup", "MAC-Lock, OS, Queue", :menu_dongle, {}));
    Ui.pushView(menu, new AppMainMenuDelegate(), Ui.SLIDE_UP);
}

class DongleSettingsView extends Ui.View {
    function initialize() { View.initialize(); }

    function onUpdate(dc) {
        var w = dc.getWidth();
        var h = dc.getHeight();
        var app = App.getApp();
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_BLACK);
        dc.clear();
        dc.drawText(w / 2, 8, Gfx.FONT_SMALL, "DONGLE SETUP", Gfx.TEXT_JUSTIFY_CENTER);

        // 1. Grafischer Kippschalter: MAC-LOCK
        var isLocked = app.isMacLockEnabled();
        dc.setColor(0x222222, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, 44, w - 20, 72, 8);
        dc.setColor(isLocked ? Gfx.COLOR_ORANGE : Gfx.COLOR_DK_GRAY, Gfx.COLOR_BLACK);
        dc.drawRoundedRectangle(10, 44, w - 20, 72, 8);

        dc.setColor(Gfx.COLOR_WHITE, 0x222222);
        dc.drawText(20, 56, Gfx.FONT_SMALL, "MAC-Lock", Gfx.TEXT_JUSTIFY_LEFT);
        dc.setColor(Gfx.COLOR_LT_GRAY, 0x222222);
        dc.drawText(20, 84, Gfx.FONT_XTINY, isLocked ? "Nur dieser Garmin" : "Alle Garmins", Gfx.TEXT_JUSTIFY_LEFT);

        var swW = 76;
        var swH = 30;
        var swX = w - 20 - swW;
        var swY = 65;
        var pillColor = isLocked ? Gfx.COLOR_DK_GREEN : Gfx.COLOR_DK_GRAY;
        dc.setColor(pillColor, 0x222222);
        dc.fillRoundedRectangle(swX, swY, swW, swH, 15);
        dc.setColor(Gfx.COLOR_WHITE, pillColor);
        if (isLocked) {
            dc.drawText(swX + 24, swY + 6, Gfx.FONT_XTINY, "EIN", Gfx.TEXT_JUSTIFY_CENTER);
            dc.fillCircle(swX + swW - 15, swY + swH / 2, 11);
        } else {
            dc.drawText(swX + swW - 24, swY + 6, Gfx.FONT_XTINY, "AUS", Gfx.TEXT_JUSTIFY_CENTER);
            dc.setColor(Gfx.COLOR_LT_GRAY, pillColor);
            dc.fillCircle(swX + 15, swY + swH / 2, 11);
        }

        // 2. Ziel-OS Auswahl (Windows / iOS / Android)
        var osIdx = app.getTargetOs();
        var osLabel = "WINDOWS";
        if (osIdx == 1) { osLabel = "iOS / iPadOS"; }
        else if (osIdx == 2) { osLabel = "ANDROID"; }

        dc.setColor(Gfx.COLOR_DK_BLUE, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, 128, w - 20, 76, 8);
        dc.setColor(Gfx.COLOR_LT_GRAY, Gfx.COLOR_DK_BLUE);
        dc.drawText(w / 2, 136, Gfx.FONT_XTINY, "SCREENSHOT ZIEL-OS", Gfx.TEXT_JUSTIFY_CENTER);
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_DK_BLUE);
        dc.drawText(w / 2, 162, Gfx.FONT_MEDIUM, osLabel, Gfx.TEXT_JUSTIFY_CENTER);

        // 3. Queue-Laenge 1..8
        dc.setColor(0x222222, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, 216, w - 20, 76, 8);
        dc.setColor(Gfx.COLOR_LT_GRAY, 0x222222);
        dc.drawText(w / 2, 224, Gfx.FONT_XTINY, "TASTEN-QUEUE (1 - 8)", Gfx.TEXT_JUSTIFY_CENTER);
        dc.setColor(Gfx.COLOR_WHITE, 0x222222);
        dc.drawText(42, 248, Gfx.FONT_LARGE, "-", Gfx.TEXT_JUSTIFY_CENTER);
        dc.drawText(w / 2, 248, Gfx.FONT_LARGE, app.getQueueLen().toString(), Gfx.TEXT_JUSTIFY_CENTER);
        dc.drawText(w - 42, 248, Gfx.FONT_LARGE, "+", Gfx.TEXT_JUSTIFY_CENTER);

        // ZURUECK-Button
        dc.setColor(Gfx.COLOR_DK_GRAY, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, h - 52, w - 20, 42, 6);
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_DK_GRAY);
        dc.drawText(w / 2, h - 41, Gfx.FONT_SMALL, "ZURÜCK", Gfx.TEXT_JUSTIFY_CENTER);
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

        if (y >= h - 56) {
            Ui.popView(Ui.SLIDE_DOWN);
            return true;
        }
        if (y >= 44 && y <= 116) {
            app.toggleMacLock();
            return true;
        }
        if (y >= 128 && y <= 204) {
            app.cycleTargetOs();
            return true;
        }
        if (y >= 216 && y <= 292) {
            app.changeQueueLen(x < w / 2 ? -1 : 1);
            return true;
        }
        return true;
    }
}
