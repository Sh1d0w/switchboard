import QtQuick
import QtQuick.Controls
import Switchboard
import QtQuick.Layouts

// A colour to put in the message as its hex: "@color" in the composer, or a click on a colour's
// swatch there (to change it). A saturation and value square, a hue bar, the hex (#rgb or
// #rrggbb, with or without the #), a preview, and the colours picked lately (kept on this
// computer, at most 8). Enter or Insert gives picked("#rrggbb", lower case; a colour that was
// see-through keeps its alpha: "#rrggbbaa"); Esc or a click elsewhere closes it, giving canceled.
// Keys: Tab goes from the square to the hue bar, the hex and the button (the hex has the focus
// when it opens); the arrows move the square's or the bar's colour by a step, with Shift by a
// larger one.
//   ColorPicker { id: picker; onPicked: (hex) => … }    picker.openWith("#ff8800")
Popup {
    id: cp
    objectName: "colorPicker"
    signal picked(string color)
    signal canceled()
    property string action: qsTr("Insert") // the button's word ("Change" for a colour in the text)
    // the colour, as hue, saturation and value (0-1) and its alpha (0-255, kept from the colour given)
    property real hue: 0.6
    property real sat: 0.7
    property real val: 0.9
    property int alpha: 255
    readonly property string value: {
        const c = Qt.hsva(hue, sat, val, 1)
        const two = (n) => ("0" + Math.round(n * 255).toString(16)).slice(-2)
        return "#" + two(c.r) + two(c.g) + two(c.b) + (alpha < 255 ? two(alpha / 255) : "")
    }
    readonly property var recent: (recentRev, backend.pref("colorPicker/recent", []) || [])
    property int recentRev: 0
    property bool done: false
    readonly property color border: Qt.rgba(Ui.strong.r, Ui.strong.g, Ui.strong.b, 0.4)
    // (nothing while it is closed: its swatches load when it opens)
    function swatch(color) { return cp.visible ? "image://swatch/" + color.slice(1) + "/" + String(border).slice(1) : "" }

    // Opens on a colour (#rrggbb, #rgb…; "" keeps the last one picked, else this one).
    function openWith(color) {
        const c = HexColors.parse(color) || recent[0] || "#7aa2f7"
        setColor(c)
        field.text = c
        done = false
        open()
    }
    function setColor(c) {
        const q = Qt.color(c.slice(0, 7))
        if (q.hsvSaturation > 0) hue = q.hsvHue // (a grey has no hue: the bar stays where it was)
        sat = q.hsvSaturation
        val = q.hsvValue
        alpha = c.length === 9 ? parseInt(c.slice(7), 16) : 255
    }
    function syncField() { field.text = value }
    // An arrow key on the square or the bar: h, s, v are the steps to move by (each -1, 0 or 1).
    function nudge(h, s, v, large) {
        const by = large ? 0.1 : 0.01
        hue = Math.max(0, Math.min(1, hue + h * by))
        sat = Math.max(0, Math.min(1, sat + s * by))
        val = Math.max(0, Math.min(1, val + v * by))
        syncField()
    }
    function accept() {
        const c = HexColors.parse(field.text)
        if (c === "") return
        backend.setPref("colorPicker/recent", HexColors.remember(recent, c))
        recentRev++
        done = true
        picked(c)
        close()
    }
    onClosed: if (!done) canceled()

    width: 276
    padding: 14
    modal: false
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Item {
        SoftShadow { anchors.fill: parent; radius: bg.radius; offsetY: 8; blur: 30; color: Qt.rgba(0, 0, 0, 0.45) }
        Rectangle { id: bg; anchors.fill: parent; radius: Math.max(Ui.radius, 14); color: Ui.raised; border.color: Ui.line }
    }

    contentItem: ColumnLayout {
        spacing: 12
        Keys.onReturnPressed: cp.accept()
        Keys.onEnterPressed: cp.accept()

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Icon { name: "palette"; size: 13; color: Ui.accent }
            Text { textFormat: Text.PlainText; text: qsTr("Color"); color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold }
            Item { Layout.fillWidth: true }
            KeyCap { text: qsTr("Enter"); tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
            Text { textFormat: Text.PlainText; text: cp.action.toLowerCase(); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1; Layout.rightMargin: 6 }
            KeyCap { text: qsTr("Esc"); tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
            Text { textFormat: Text.PlainText; text: qsTr("cancel"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1 }
        }

        // saturation (across) and value (down) at the hue
        Item {
            id: sv
            objectName: "colorSquare"
            Layout.fillWidth: true
            Layout.preferredHeight: 150
            activeFocusOnTab: true
            Keys.onPressed: (e) => {
                const large = (e.modifiers & Qt.ShiftModifier) !== 0
                if (e.key === Qt.Key_Left) cp.nudge(0, -1, 0, large)
                else if (e.key === Qt.Key_Right) cp.nudge(0, 1, 0, large)
                else if (e.key === Qt.Key_Up) cp.nudge(0, 0, 1, large)
                else if (e.key === Qt.Key_Down) cp.nudge(0, 0, -1, large)
                else return
                e.accepted = true
            }
            Accessible.role: Accessible.Slider
            Accessible.name: qsTr("Saturation and brightness")
            Accessible.focusable: true
            Rectangle { objectName: "focusRing"; anchors.fill: parent; anchors.margins: -3; radius: 11; color: "transparent"; border.width: 2; border.color: Ui.accent; visible: sv.activeFocus }
            Rectangle { anchors.fill: parent; radius: 8; color: Qt.hsva(cp.hue, 1, 1, 1) }
            Rectangle {
                anchors.fill: parent
                radius: 8
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: "#ffffffff" }
                    GradientStop { position: 1; color: "#00ffffff" }
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: 8
                border.color: Ui.line
                gradient: Gradient {
                    GradientStop { position: 0; color: "#00000000" }
                    GradientStop { position: 1; color: "#ff000000" }
                }
            }
            Rectangle { // where the colour is
                x: cp.sat * sv.width - width / 2
                y: (1 - cp.val) * sv.height - height / 2
                width: 16; height: 16; radius: 8
                color: cp.value.slice(0, 7)
                border.width: 2
                border.color: "white"
                Rectangle { anchors.fill: parent; anchors.margins: -1; radius: width / 2; color: "transparent"; border.color: Qt.rgba(0, 0, 0, 0.45) }
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.CrossCursor
                preventStealing: true
                function at(m) {
                    cp.sat = Math.max(0, Math.min(1, m.x / width))
                    cp.val = 1 - Math.max(0, Math.min(1, m.y / height))
                    cp.syncField()
                }
                onPressed: (m) => at(m)
                onPositionChanged: (m) => at(m)
            }
        }

        // the hue
        Item {
            id: hueBar
            objectName: "hueBar"
            Layout.fillWidth: true
            Layout.preferredHeight: 14
            activeFocusOnTab: true
            Keys.onPressed: (e) => {
                const large = (e.modifiers & Qt.ShiftModifier) !== 0
                if (e.key === Qt.Key_Left || e.key === Qt.Key_Down) cp.nudge(-1, 0, 0, large)
                else if (e.key === Qt.Key_Right || e.key === Qt.Key_Up) cp.nudge(1, 0, 0, large)
                else return
                e.accepted = true
            }
            Accessible.role: Accessible.Slider
            Accessible.name: qsTr("Hue")
            Accessible.focusable: true
            Rectangle { objectName: "focusRing"; anchors.fill: parent; anchors.margins: -4; radius: height / 2; color: "transparent"; border.width: 2; border.color: Ui.accent; visible: hueBar.activeFocus }
            Rectangle {
                anchors.fill: parent
                radius: height / 2
                border.color: Ui.line
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0 / 6; color: "#ff0000" }
                    GradientStop { position: 1 / 6; color: "#ffff00" }
                    GradientStop { position: 2 / 6; color: "#00ff00" }
                    GradientStop { position: 3 / 6; color: "#00ffff" }
                    GradientStop { position: 4 / 6; color: "#0000ff" }
                    GradientStop { position: 5 / 6; color: "#ff00ff" }
                    GradientStop { position: 6 / 6; color: "#ff0000" }
                }
            }
            Rectangle {
                x: cp.hue * (hueBar.width - width)
                anchors.verticalCenter: parent.verticalCenter
                width: 18; height: 18; radius: 9
                color: Qt.hsva(cp.hue, 1, 1, 1)
                border.width: 2
                border.color: "white"
                Rectangle { anchors.fill: parent; anchors.margins: -1; radius: width / 2; color: "transparent"; border.color: Qt.rgba(0, 0, 0, 0.45) }
            }
            MouseArea {
                anchors.fill: parent
                anchors.margins: -4
                cursorShape: Qt.PointingHandCursor
                preventStealing: true
                function at(m) {
                    cp.hue = Math.max(0, Math.min(1, (m.x - 4 - 9) / (hueBar.width - 18)))
                    cp.syncField()
                }
                onPressed: (m) => at(m)
                onPositionChanged: (m) => at(m)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Image { // the colour as it will look
                objectName: "colorPreview"
                Layout.preferredWidth: 34
                Layout.preferredHeight: 34
                source: cp.swatch(HexColors.parse(field.text) || cp.value)
                sourceSize.width: 34
                sourceSize.height: 34
            }
            Field {
                id: field
                objectName: "colorHex"
                Layout.fillWidth: true
                font.family: Ui.mono
                focus: true
                placeholderText: "#rrggbb"
                maximumLength: 12
                // a colour typed in moves the square and the bar
                onTextEdited: { const c = HexColors.parse(text); if (c !== "") cp.setColor(c) }
                Keys.onReturnPressed: cp.accept()
                Keys.onEnterPressed: cp.accept()
                background: Rectangle {
                    radius: Math.max(Ui.smallRadius, 3)
                    color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
                    border.width: 1
                    border.color: HexColors.parse(field.text) === "" && field.text !== "" ? Ui.bad : field.activeFocus ? Ui.accent : Ui.line
                }
                onActiveFocusChanged: if (activeFocus) selectAll()
            }
            PrimaryButton {
                id: insert
                objectName: "colorInsert"
                text: cp.action
                enabled: HexColors.parse(field.text) !== ""
                onClicked: cp.accept()
                activeFocusOnTab: true
                Keys.onSpacePressed: cp.accept()
                Rectangle { objectName: "focusRing"; anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3; color: "transparent"; border.width: 2; border.color: Ui.accent; visible: insert.activeFocus }
            }
        }

        // the colours picked lately
        ColumnLayout {
            Layout.fillWidth: true
            visible: cp.recent.length > 0
            spacing: 6
            Text { textFormat: Text.PlainText; text: qsTr("Recent"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1; font.letterSpacing: 0.6 }
            Row {
                spacing: 6
                Repeater {
                    model: cp.recent
                    delegate: Item {
                        id: tile
                        required property string modelData
                        objectName: "recentColor"
                        width: 24; height: 24
                        Image {
                            anchors.fill: parent
                            anchors.margins: tileHover.hovered ? 0 : 1
                            source: cp.swatch(tile.modelData)
                            sourceSize.width: 24
                            sourceSize.height: 24
                        }
                        HoverHandler { id: tileHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler {
                            onTapped: { cp.setColor(tile.modelData); field.text = tile.modelData }
                            onDoubleTapped: { field.text = tile.modelData; cp.accept() }
                        }
                        ToolTip.visible: tileHover.hovered
                        ToolTip.delay: 500
                        ToolTip.text: tile.modelData
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Recent color %1").arg(tile.modelData)
                        Accessible.onPressAction: { cp.setColor(tile.modelData); field.text = tile.modelData }
                    }
                }
            }
        }
    }
}
