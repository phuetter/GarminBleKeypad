using Toybox.Application as App;
using Toybox.Graphics as Gfx;
using Toybox.System as Sys;
using Toybox.WatchUi as Ui;

module LabelEditorLayout {
    const KEY_LEFT = 10;
    const KEY_GAP = 2;
    const KEY_HEIGHT = 34;
    const ROW_1_Y = 82;
    const ROW_2_Y = 119;
    const ROW_3_Y = 156;
    const DIGITS_Y = 193;
    const SPACE_Y = 230;
    const CONTROL_Y = 276;

    function keyMetrics(width, count) {
        var keyWidth = (width - 20 - KEY_GAP * (count - 1)) / count;
        var rowWidth = keyWidth * count + KEY_GAP * (count - 1);
        var start = (width - rowWidth) / 2;
        return [start, keyWidth];
    }
}


class KeypadSettingsView extends Ui.View {
    function initialize() { View.initialize(); }

    function onUpdate(dc) {
        var w = dc.getWidth();
        var h = dc.getHeight();
        var app = App.getApp();
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_BLACK);
        dc.clear();
        dc.drawText(w / 2, 8, Gfx.FONT_SMALL, "TASTEN EINSTELLEN", Gfx.TEXT_JUSTIFY_CENTER);
        dc.setColor(Gfx.COLOR_LT_GRAY, Gfx.COLOR_BLACK);
        dc.drawText(w / 2, 30, Gfx.FONT_XTINY, "Taste antippen zum Bearbeiten", Gfx.TEXT_JUSTIFY_CENTER);

        for (var i = 0; i < 6; i += 1) {
            var y = 56 + i * 54;
            var color = i < 2 ? Gfx.COLOR_DK_RED : (i < 4 ? Gfx.COLOR_BLUE : Gfx.COLOR_DK_GREEN);
            dc.setColor(color, Gfx.COLOR_BLACK);
            dc.fillRoundedRectangle(10, y, w - 20, 48, 6);
            dc.setColor(Gfx.COLOR_WHITE, color);
            var rowText = (i + 1) + ".  " + app.getButtonLetter(i) + "     " + app.getButtonLabel(i);
            dc.drawText(w / 2, y + 13, Gfx.FONT_SMALL, rowText, Gfx.TEXT_JUSTIFY_CENTER);
        }

        dc.setColor(Gfx.COLOR_DK_GRAY, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, h - 55, w - 20, 44, 6);
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_DK_GRAY);
        dc.drawText(w / 2, h - 44, Gfx.FONT_SMALL, "ZURÜCK", Gfx.TEXT_JUSTIFY_CENTER);
    }
}

class KeypadSettingsDelegate extends Ui.InputDelegate {
    function initialize() { InputDelegate.initialize(); }

    function onTap(event) {
        var xy = event.getCoordinates();
        var y = xy[1];
        var h = Sys.getDeviceSettings().screenHeight;
        if (y >= h - 60 || y < 48) {
            Ui.popView(Ui.SLIDE_DOWN);
            return true;
        }
        var index = (y - 56) / 54;
        if (index >= 0 && index < 6) {
            Ui.pushView(new ButtonEditView(index), new ButtonEditDelegate(index), Ui.SLIDE_UP);
        }
        return true;
    }
}

class ButtonEditView extends Ui.View {
    var _index;
    function initialize(index) {
        View.initialize();
        _index = index;
    }

    function onUpdate(dc) {
        var w = dc.getWidth();
        var h = dc.getHeight();
        var app = App.getApp();
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_BLACK);
        dc.clear();
        dc.drawText(w / 2, 10, Gfx.FONT_SMALL, "TASTE " + (_index + 1), Gfx.TEXT_JUSTIFY_CENTER);

        dc.setColor(Gfx.COLOR_DK_BLUE, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, 55, w - 20, 116, 8);
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_DK_BLUE);
        dc.drawText(w / 2, 67, Gfx.FONT_XTINY, "SENDESZEICHEN (ANTIPPEN)", Gfx.TEXT_JUSTIFY_CENTER);
        dc.drawText(w / 2, 88, Gfx.FONT_NUMBER_HOT, app.getButtonLetter(_index), Gfx.TEXT_JUSTIFY_CENTER);
        dc.drawText(w / 2, 142, Gfx.FONT_XTINY, "A-Z oder 0-9", Gfx.TEXT_JUSTIFY_CENTER);

        dc.setColor(Gfx.COLOR_ORANGE, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, 195, w - 20, 105, 8);
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_ORANGE);
        dc.drawText(w / 2, 207, Gfx.FONT_XTINY, "BESCHRIFTUNG (ANTIPPEN)", Gfx.TEXT_JUSTIFY_CENTER);
        dc.drawText(w / 2, 240, Gfx.FONT_MEDIUM, app.getButtonLabel(_index), Gfx.TEXT_JUSTIFY_CENTER);
        dc.drawText(w / 2, 276, Gfx.FONT_XTINY, "bis 10 Zeichen", Gfx.TEXT_JUSTIFY_CENTER);

        dc.setColor(Gfx.COLOR_DK_GRAY, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, h - 55, w - 20, 44, 6);
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_DK_GRAY);
        dc.drawText(w / 2, h - 44, Gfx.FONT_SMALL, "ZURÜCK", Gfx.TEXT_JUSTIFY_CENTER);
    }
}

class ButtonEditDelegate extends Ui.InputDelegate {
    var _index;
    function initialize(index) {
        InputDelegate.initialize();
        _index = index;
    }

    function onTap(event) {
        var xy = event.getCoordinates();
        var x = xy[0];
        var y = xy[1];
        var settings = Sys.getDeviceSettings();
        var w = settings.screenWidth;
        var h = settings.screenHeight;
        var app = App.getApp();

        if (y >= h - 60) {
            Ui.popView(Ui.SLIDE_DOWN);
            return true;
        }
        if (y >= 55 && y <= 171) {
            Ui.pushView(new Ui.TextPicker(app.getButtonLetter(_index)),
                new KeyOutputTextPickerDelegate(_index), Ui.SLIDE_UP);
            return true;
        }
        if (y >= 195 && y <= 300) {
            var editor = new LabelEditorView(_index);
            Ui.pushView(editor, new LabelEditorDelegate(_index, editor), Ui.SLIDE_UP);
            return true;
        }
        return true;
    }
}

class KeyOutputTextPickerDelegate extends Ui.TextPickerDelegate {
    var _index;

    function initialize(index) {
        TextPickerDelegate.initialize();
        _index = index;
    }

    function onTextEntered(text, changed) {
        var app = App.getApp();
        if (app.setButtonCharacter(_index, text)) {
            Ui.requestUpdate();
        } else {
            app.setStatus("BITTE A-Z ODER 0-9");
        }
        return true;
    }

    function onCancel() { return true; }
}

class LabelEditorView extends Ui.View {
    var _index;
    var _value;

    function initialize(index) {
        View.initialize();
        _index = index;
        _value = App.getApp().getButtonLabel(index);
        if (_value.length() > 10) { _value = _value.substring(0, 10); }
    }

    function append(text) {
        if (_value.length() < 10) { _value += text; }
        Ui.requestUpdate();
    }

    function deleteLast() {
        if (_value.length() > 0) { _value = _value.substring(0, _value.length() - 1); }
        Ui.requestUpdate();
    }

    function clearText() {
        _value = "";
        Ui.requestUpdate();
    }

    function save() {
        App.getApp().setProperty("label" + (_index + 1), _value);
        Ui.popView(Ui.SLIDE_DOWN);
    }

    function cancel() {
        Ui.popView(Ui.SLIDE_DOWN);
    }

    function onUpdate(dc) {
        var w = dc.getWidth();
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_BLACK);
        dc.clear();
        dc.drawText(w / 2, 4, Gfx.FONT_SMALL, "NAME TASTE " + (_index + 1), Gfx.TEXT_JUSTIFY_CENTER);

        dc.setColor(Gfx.COLOR_YELLOW, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(10, 25, w - 20, 42, 6);
        dc.setColor(Gfx.COLOR_BLACK, Gfx.COLOR_YELLOW);
        dc.drawText(w / 2, 36, Gfx.FONT_MEDIUM, _value.equals("") ? "(leer)" : _value, Gfx.TEXT_JUSTIFY_CENTER);
        dc.setColor(Gfx.COLOR_LT_GRAY, Gfx.COLOR_BLACK);
        dc.drawText(w - 18, 68, Gfx.FONT_XTINY, _value.length() + "/10", Gfx.TEXT_JUSTIFY_RIGHT);

        drawLetters(dc, w, "QWERTYUIOP", LabelEditorLayout.ROW_1_Y);
        drawLetters(dc, w, "ASDFGHJKL", LabelEditorLayout.ROW_2_Y);
        drawLetters(dc, w, "ZXCVBNM", LabelEditorLayout.ROW_3_Y);
        drawLetters(dc, w, "1234567890", LabelEditorLayout.DIGITS_Y);
        drawButton(dc, 10, LabelEditorLayout.SPACE_Y, w - 20, 34, "LEERZEICHEN");

        var gap = 4;
        var x = 10;
        var buttonW = (w - 20 - 3 * gap) / 4;
        drawButton(dc, x, LabelEditorLayout.CONTROL_Y, buttonW, 44, "ABBR."); x += buttonW + gap;
        drawButton(dc, x, LabelEditorLayout.CONTROL_Y, buttonW, 44, "DEL"); x += buttonW + gap;
        drawButton(dc, x, LabelEditorLayout.CONTROL_Y, buttonW, 44, "LEER"); x += buttonW + gap;
        drawButton(dc, x, LabelEditorLayout.CONTROL_Y, buttonW, 44, "OK");
    }

    function drawLetters(dc, width, letters, y) {
        var count = letters.length();
        var metrics = LabelEditorLayout.keyMetrics(width, count);
        var start = metrics[0];
        var keyWidth = metrics[1];
        for (var i = 0; i < count; i += 1) {
            var x = start + i * (keyWidth + LabelEditorLayout.KEY_GAP);
            drawButton(dc, x, y, keyWidth, LabelEditorLayout.KEY_HEIGHT, letters.substring(i, i + 1));
        }
    }

    function drawButton(dc, x, y, width, height, text) {
        dc.setColor(Gfx.COLOR_DK_BLUE, Gfx.COLOR_BLACK);
        dc.fillRoundedRectangle(x, y, width, height, 4);
        dc.setColor(Gfx.COLOR_WHITE, Gfx.COLOR_DK_BLUE);
        dc.drawText(x + width / 2, y + height / 2 - 7, Gfx.FONT_XTINY, text, Gfx.TEXT_JUSTIFY_CENTER);
    }
}

class LabelEditorDelegate extends Ui.InputDelegate {
    var _index;
    var _view;

    function initialize(index, view) {
        InputDelegate.initialize();
        _index = index;
        _view = view;
    }

    function onTap(event) {
        var xy = event.getCoordinates();
        var x = xy[0];
        var y = xy[1];
        var w = Sys.getDeviceSettings().screenWidth;

        if (y >= LabelEditorLayout.ROW_1_Y && y < LabelEditorLayout.ROW_1_Y + LabelEditorLayout.KEY_HEIGHT) {
            addFromRow(x, w, "QWERTYUIOP");
        } else if (y >= LabelEditorLayout.ROW_2_Y && y < LabelEditorLayout.ROW_2_Y + LabelEditorLayout.KEY_HEIGHT) {
            addFromRow(x, w, "ASDFGHJKL");
        } else if (y >= LabelEditorLayout.ROW_3_Y && y < LabelEditorLayout.ROW_3_Y + LabelEditorLayout.KEY_HEIGHT) {
            addFromRow(x, w, "ZXCVBNM");
        } else if (y >= LabelEditorLayout.DIGITS_Y && y < LabelEditorLayout.DIGITS_Y + LabelEditorLayout.KEY_HEIGHT) {
            addFromRow(x, w, "1234567890");
        } else if (y >= LabelEditorLayout.SPACE_Y && y < LabelEditorLayout.SPACE_Y + LabelEditorLayout.KEY_HEIGHT) {
            _view.append(" ");
        } else if (y >= LabelEditorLayout.CONTROL_Y && y < LabelEditorLayout.CONTROL_Y + 44) {
            var gap = 4;
            var buttonW = (w - 20 - 3 * gap) / 4;
            var column = (x - 10) / (buttonW + gap);
            if (column == 0) { _view.cancel(); }
            else if (column == 1) { _view.deleteLast(); }
            else if (column == 2) { _view.clearText(); }
            else if (column == 3) { _view.save(); }
        }
        return true;
    }

    function addFromRow(x, width, letters) {
        var count = letters.length();
        var metrics = LabelEditorLayout.keyMetrics(width, count);
        var start = metrics[0];
        var keyWidth = metrics[1];
        var index = (x - start) / (keyWidth + LabelEditorLayout.KEY_GAP);
        if (index >= 0 && index < count) {
            _view.append(letters.substring(index, index + 1));
        }
    }
}




