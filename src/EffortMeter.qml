import QtQuick

// A reasoning effort level as five rising bars (MODEL-006), the same wherever effort shows:
// minimal and low fill one, then one more each up to max. No level ("": the model's own
// default) fills none. The Android app draws the same (EffortMeter.kt).
Row {
    id: meter
    property string level: ""
    property color tint: Ui.accentInk
    readonly property int filled: Ui.effortBars(level)
    spacing: 1.5
    Repeater {
        model: 5
        Rectangle {
            required property int index
            anchors.bottom: parent.bottom
            width: 3
            height: 4 + index * 2
            radius: width / 2
            color: index < meter.filled ? meter.tint : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.35)
            Behavior on color { ColorAnimation { duration: Ui.fast } }
        }
    }
    height: 12
    Accessible.ignored: true // (the level's name is always beside it)
}
