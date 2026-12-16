using Toybox.Application as App;
using Toybox.Graphics as Gfx;
using Toybox.WatchUi as Ui;

module KeypadLayout {
    const LEFT = 10;
    const GAP = 8;
    const PRINT_Y = 42;
    const PRINT_H = 52;
    const KEYS_TOP = 104;
    const BOTTOM = 8;
    const ROW_COLORS = [Gfx.COLOR_DK_RED, Gfx.COLOR_BLUE, Gfx.COLOR_DK_GREEN];

    var _cachedW = 0;
    var _cachedH = 0;
    var _printRect = [10, 42, 262, 52];
    var _keyRects = [null, null, null, null, null, null];

    // Berechnet das Button-Raster nur einmal pro Displaygroesse statt bei jedem Frame/Tastendruck
    function ensureLayout(width, height) {
        if (_cachedW == width && _cachedH == height) {
            return;
        }
        _cachedW = width;
        _cachedH = height;
        _printRect = [LEFT, PRINT_Y, width - LEFT * 2, PRINT_H];

        var buttonWidth = (width - LEFT * 2 - GAP) / 2;
        var available = height - KEYS_TOP - BOTTOM - GAP * 2;
        var h1 = available * 26 / 100;
        var h2 = available * 32 / 100;
        var h3 = available - h1 - h2;
        var rowHeights = [h1, h2, h3];
        var rowYs = [KEYS_TOP, KEYS_TOP + h1 + GAP, KEYS_TOP + h1 + h2 + GAP * 2];

        for (var i = 0; i < 6; i += 1) {
            var row = i / 2;
            var col = i % 2;
            _keyRects[i] = [LEFT + col * (buttonWidth + GAP), rowYs[row], buttonWidth, rowHeights[row]];
        }
    }

    function contains(rect, x, y) {
        return x >= rect[0] && x <= rect[0] + rect[2] &&
               y >= rect[1] && y <= rect[1] + rect[3];
    }
}

class KeypadView extends Ui.View {
    function initialize() { View.initialize(); }

    function onLayout(dc) {
        var w = dc.getWidth();
        var h = dc.getHeight();
        var app = App.getApp();
        app._screenW = w;
        app._screenH = h;
        KeypadLayout.ensureLayout(w, h);
    }

    function onUpdate(dc) {
        var app = App.getApp();
        var w = dc.getWidth();
        var h = dc.getHeight();
        KeypadLayout.ensureLayout(w, h);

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

        // Obere Verbindungszeile + Statuspunkt
        var textWidth = dc.getTextWidthInPixels(connectionText, Gfx.FONT_SMALL);
        var startX = (w - textWidth - 18) / 2;
        dc.drawText(startX, 6, Gfx.FONT_SMALL, connectionText, Gfx.TEXT_JUSTIFY_LEFT);
        dc.setColor(dotColor, Gfx.COLOR_BLACK);
        dc.fillCircle(startX + textWidth + 9, 15, 5);

        dc.setColor(hostOn ? Gfx.COLOR_LT_GRAY : Gfx.COLOR_ORANGE, Gfx.COLOR_BLACK);
        dc.drawText(w / 2, 26, Gfx.FONT_XTINY, app._status, Gfx.TEXT_JUSTIFY_CENTER);

        drawButton(dc, KeypadLayout._printRect, "PRINT SCREEN", hostOn ? Gfx.COLOR_ORANGE : Gfx.COLOR_DK_GRAY, Gfx.FONT_SMALL);

        var rowColors = KeypadLayout.ROW_COLORS;
        var keyRects = KeypadLayout._keyRects;
        for (var i = 0; i < 6; i += 1) {
            var btnColor = hostOn ? rowColors[i / 2] : Gfx.COLOR_DK_GRAY;
            drawButton(dc, keyRects[i], app.getButtonLabel(i), btnColor, Gfx.FONT_SMALL);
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

    function handleTouchAt(x, y, allowMenu) {
        if (y < KeypadLayout.PRINT_Y) {
            if (allowMenu) {
                openAppMainMenu();
            }
            return true;
        }

        var app = App.getApp();
        KeypadLayout.ensureLayout(app._screenW, app._screenH);

        if (KeypadLayout.contains(KeypadLayout._printRect, x, y)) {
            app.sendPrintScreen();
            return true;
        }
        var keyRects = KeypadLayout._keyRects;
        for (var i = 0; i < 6; i += 1) {
            if (KeypadLayout.contains(keyRects[i], x, y)) {
                app.pressButton(i);
                return true;
            }
        }
        return true;
    }

    function onTap(event) {
        var xy = event.getCoordinates();
        return handleTouchAt(xy[0], xy[1], true);
    }

    // Reagiert auch sofort bei etwas laengerem Druck (z. B. mit Radhandschuhen)
    function onHold(event) {
        var xy = event.getCoordinates();
        return handleTouchAt(xy[0], xy[1], false);
    }
}
