import QtQuick

// Days of the week, Monday first, as toggle chips: any number, at least one (the last one
// stays on and nudges). days are cron weekdays (0 = Sunday).
Row {
    id: dc
    property var days: [1]
    signal edited(var days)
    spacing: 5
    readonly property var order: [1, 2, 3, 4, 5, 6, 0]
    function toggle(d) {
        const on = dc.days.indexOf(d) >= 0
        if (on && dc.days.length === 1) { nudge.restart(); return }
        const next = on ? dc.days.filter(x => x !== d) : dc.days.concat([d])
        next.sort((a, b) => a - b)
        dc.edited(next)
    }
    transform: Translate { id: shift }
    SequentialAnimation {
        id: nudge
        NumberAnimation { target: shift; property: "x"; to: 4; duration: 50 }
        NumberAnimation { target: shift; property: "x"; to: -4; duration: 70 }
        NumberAnimation { target: shift; property: "x"; to: 0; duration: 50 }
    }
    Repeater {
        model: dc.order
        Rectangle {
            id: chip
            required property int modelData
            readonly property bool on: dc.days.indexOf(modelData) >= 0
            width: 38
            height: 30
            radius: Math.max(Ui.smallRadius, 6)
            color: on ? Ui.accent : hov.hovered ? Ui.selection : Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
            border.color: on ? Ui.accent : activeFocus ? Ui.accent : Ui.line
            activeFocusOnTab: true
            scale: tap.pressed ? 0.94 : 1
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            Behavior on scale { NumberAnimation { duration: Ui.fast } }
            Keys.onSpacePressed: dc.toggle(modelData)
            Text {
                anchors.centerIn: parent
                textFormat: Text.PlainText
                // Qt's day numbers: 1 = Monday … 7 = Sunday
                text: Qt.locale().dayName(chip.modelData === 0 ? 7 : chip.modelData, Locale.ShortFormat).slice(0, 2)
                color: chip.on ? Ui.accentText : Ui.text
                font.pixelSize: Ui.fontSmall + 1
                font.weight: chip.on ? Font.DemiBold : Font.Normal
            }
            HoverHandler { id: hov; cursorShape: Qt.PointingHandCursor }
            TapHandler { id: tap; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: dc.toggle(chip.modelData) }
        }
    }
}
