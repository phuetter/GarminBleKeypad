using Toybox.Graphics as Gfx;
using Toybox.WatchUi as Ui;
using Toybox.Application as App;
using Toybox.System as Sys;

module KeypadLayout {
    const LEFT = 10;
    const GAP = 8;
    const PRINT_Y = 42;
    const PRINT_H = 52;
    const KEYS_TOP = 104;
    const BOTTOM = 8;

    function metrics(width, height) {
        var buttonWidth = (width - LEFT * 2 - GAP) / 2;
        var available = height - KEYS_TOP - BOTTOM - GAP * 2;
        var h1 = available * 26 / 100;
        var h2 = available * 32 / 100;
        var h3 = available - h1 - h2;
        return {
            :buttonWidth => buttonWidth,
            :h1 => h1,
            :h2 => h2,
            :h3 => h3
        };
    }

    function printRect(width) {
        return [LEFT, PRINT_Y, width - LEFT * 2, PRINT_H];
    }

    function keyRect(index, width, height) {
        var m = metrics(width, height);
        var row = index / 2;
        var col = index % 2;
        var h = row == 0 ? m[:h1] : (row == 1 ? m[:h2] : m[:h3]);
        var y = KEYS_TOP;
        if (row > 0) { y += m[:h1] + GAP; }
        if (row > 1) { y += m[:h2] + GAP; }
        return [LEFT + col * (m[:buttonWidth] + GAP), y, m[:buttonWidth], h];
    }

    function contains(rect, x, y) {
        return x >= rect[0] && x <= rect[0] + rect[2] &&
            y >= rect[1] && y <= rect[1] + rect[3];
    }
}

class KeypadView extends Ui.View {
    function initialize() { View.initialize(); }

    function onUpdate(dc) {
        var app = App.getApp();
        var w = dc.getWidth();
        var h = dc.getHeight();
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_BLACK);
        dc.clear();

        var hostOn = app.isHostBleEnabled();
        var connectionText = "BLE nicht verbunden";
        var dotColor = Gfx.COLOR_RED;
        if (app._connected) {
            if (hostOn) {
                connectionText = "BLE verbunden";
                dotColor = Gfx.COLOR_GREEN;
            } else {
                connectionText = "Host getrennt";
                dotColor = Gfx.COLOR_ORANGE;
            }
        }

        var textWidth = dc.getTextWidthInPixels(connectionText, Gfx.FONT_SMALL);
        var startX = (w - textWidth - 18) / 2;
        dc.drawText(startX, 6, Gfx.FONT_SMALL, connectionText, Gfx.TEXT_JUSTIFY_LEFT);
        dc.setColor(dotColor, Gfx.COLOR_BLACK);
        dc.fillCircle(startX + textWidth + 9, 15, 5);

        dc.setColor(hostOn ? Gfx.COLOR_LT_GRAY : Gfx.COLOR_ORANGE, Gfx.COLOR_BLACK);
        dc.drawText(w / 2, 26, Gfx.FONT_XTINY, app._status, Gfx.TEXT_JUSTIFY_CENTER);

        var print = KeypadLayout.printRect(w);
        drawButton(dc, print, "PRINT SCREEN", hostOn ? Gfx.COLOR_ORANGE : Gfx.COLOR_DK_GRAY, Gfx.FONT_SMALL);

        var rowColors = [Gfx.COLOR_DK_RED, Gfx.COLOR_BLUE, Gfx.COLOR_DK_GREEN];
        for (var i = 0; i < 6; i += 1) {
            var rect = KeypadLayout.keyRect(i, w, h);
            var btnColor = hostOn ? rowColors[i / 2] : Gfx.COLOR_DK_GRAY;
            drawButton(dc, rect, app.getButtonLabel(i), btnColor, Gfx.FONT_SMALL);
        }
    }

    function drawButton(dc, rect, label, color, font) {
        dc.setColor(color, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(rect[0], rect[1], rect[2], rect[3], 7);
        dc.setColor(Gfx.COLOR_WHITE, color);
        dc.drawText(rect[0] + rect[2] / 2, rect[1] + rect[3] / 2 - 9,
            font, label, Gfx.TEXT_JUSTIFY_CENTER);
    }
}

class KeypadInputDelegate extends Ui.BehaviorDelegate {
    function initialize() { BehaviorDelegate.initialize(); }

    function onMenu() {
        openAppMainMenu();
        return true;
    }

    function onTap(event) {
        var xy = event.getCoordinates();
        var x = xy[0];
        var y = xy[1];
        var app = App.getApp();
        var settings = Sys.getDeviceSettings();
        var w = settings.screenWidth;
        var h = settings.screenHeight;

        if (y < KeypadLayout.PRINT_Y) {
            openAppMainMenu();
            return true;
        }

        if (KeypadLayout.contains(KeypadLayout.printRect(w), x, y)) {
            app.sendPrintScreen();
            return true;
        }
        for (var i = 0; i < 6; i += 1) {
            if (KeypadLayout.contains(KeypadLayout.keyRect(i, w, h), x, y)) {
                app.sendLetter(app.getButtonLetter(i));
                return true;
            }
        }
        return true;
    }
}
