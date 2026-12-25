import QtQuick

// A time of day: hours and minutes as two small number fields, a 24-hour clock or 12 with
// AM/PM as this computer's locale has it. Type, use Up/Down (minutes by 1), or the wheel
// (minutes by 5). edited() reports the user's change; hour and minute follow their bindings.
Rectangle {
    id: tf
    property int hour: 9
    property int minute: 0
    property bool minutesOnly: false // ":MM" (hourly)
    readonly property bool h24: schedule.use24h()
    signal edited(int hour, int minute)
    implicitWidth: row.implicitWidth + 16
    implicitHeight: 34
    radius: Math.max(Ui.smallRadius, 3)
    color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
    border.width: 1
    border.color: hh.activeFocus || mm.activeFocus ? Ui.accent : hover.hovered ? Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.95) : Ui.line
    Behavior on border.color { ColorAnimation { duration: Ui.fast } }
    HoverHandler { id: hover }

    function pad(n) { return (n < 10 ? "0" : "") + n }
    function shownHour() { return h24 ? pad(hour) : String(hour % 12 === 0 ? 12 : hour % 12) }
    function setHour(h) { edited(((h % 24) + 24) % 24, minute) }
    function setMinute(m) {
        const total = hour * 60 + m
        if (minutesOnly) { edited(hour, ((m % 60) + 60) % 60); return }
        const t = ((total % 1440) + 1440) % 1440
        edited(Math.floor(t / 60), t % 60)
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 2
        Text {
            visible: tf.minutesOnly
            anchors.verticalCenter: parent.verticalCenter
            text: ":"
            textFormat: Text.PlainText
            color: Ui.secondary
            font.pixelSize: Ui.fontBody
        }
        TextInput {
            id: hh
            activeFocusOnTab: true
            visible: !tf.minutesOnly
            width: 22
            anchors.verticalCenter: parent.verticalCenter
            horizontalAlignment: TextInput.AlignHCenter
            text: tf.shownHour()
            color: Ui.strong
            font.pixelSize: Ui.fontBody
            font.family: Ui.mono
            selectByMouse: true
            selectionColor: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
            maximumLength: 2
            inputMethodHints: Qt.ImhDigitsOnly
            validator: IntValidator { bottom: 0; top: tf.h24 ? 23 : 12 }
            // while typing, the field keeps what's typed; the steps below show their result
            onActiveFocusChanged: if (activeFocus) { text = tf.shownHour(); selectAll() } else text = Qt.binding(() => tf.shownHour())
            onTextEdited: {
                const v = parseInt(text)
                if (isNaN(v)) return
                if (tf.h24) tf.setHour(v)
                else if (v >= 1 && v <= 12) tf.setHour((v % 12) + (tf.hour >= 12 ? 12 : 0))
                if (text.length === 2) mm.forceActiveFocus()
            }
            Keys.onUpPressed: { tf.setHour(tf.hour + 1); if (activeFocus) { text = tf.shownHour(); selectAll() } }
            Keys.onDownPressed: { tf.setHour(tf.hour - 1); if (activeFocus) { text = tf.shownHour(); selectAll() } }
            KeyNavigation.right: mm
            KeyNavigation.tab: mm
            WheelHandler { onWheel: (e) => { tf.setHour(tf.hour + (e.angleDelta.y > 0 ? 1 : -1)); if (hh.activeFocus) hh.text = tf.shownHour() } }
        }
        Text {
            visible: !tf.minutesOnly
            anchors.verticalCenter: parent.verticalCenter
            text: ":"
            textFormat: Text.PlainText
            color: Ui.secondary
            font.pixelSize: Ui.fontBody
            font.family: Ui.mono
        }
        TextInput {
            id: mm
            activeFocusOnTab: true
            width: 22
            anchors.verticalCenter: parent.verticalCenter
            horizontalAlignment: TextInput.AlignHCenter
            text: tf.pad(tf.minute)
            color: Ui.strong
            font.pixelSize: Ui.fontBody
            font.family: Ui.mono
            selectByMouse: true
            selectionColor: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
            maximumLength: 2
            inputMethodHints: Qt.ImhDigitsOnly
            validator: IntValidator { bottom: 0; top: 59 }
            onActiveFocusChanged: if (activeFocus) { text = tf.pad(tf.minute); selectAll() } else text = Qt.binding(() => tf.pad(tf.minute))
            onTextEdited: { const v = parseInt(text); if (!isNaN(v) && v < 60) tf.edited(tf.hour, v) }
            Keys.onUpPressed: { tf.setMinute(tf.minute + 1); if (activeFocus) { text = tf.pad(tf.minute); hh.text = tf.shownHour(); selectAll() } }
            Keys.onDownPressed: { tf.setMinute(tf.minute - 1); if (activeFocus) { text = tf.pad(tf.minute); hh.text = tf.shownHour(); selectAll() } }
            KeyNavigation.left: hh
            WheelHandler { onWheel: (e) => { tf.setMinute(Math.round(tf.minute / 5) * 5 + (e.angleDelta.y > 0 ? 5 : -5)); if (mm.activeFocus) mm.text = tf.pad(tf.minute) } }
        }
        Rectangle { // AM / PM, on a 12-hour clock
            visible: !tf.h24 && !tf.minutesOnly
            anchors.verticalCenter: parent.verticalCenter
            width: ampm.implicitWidth + 10
            height: 20
            radius: 4
            color: apHover.hovered ? Ui.selection : "transparent"
            Text {
                id: ampm
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: tf.hour >= 12 ? Qt.locale().pmText : Qt.locale().amText
                color: Ui.accent
                font.pixelSize: Ui.fontSmall + 1
                font.weight: Font.DemiBold
            }
            HoverHandler { id: apHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: tf.setHour(tf.hour + 12) }
            KeyPress { onPressed: tf.setHour(tf.hour + 12) }
        }
    }
}
