import QtQuick

// A thin meter: a share filled, in a colour (the Dashboard, the Overview panel's plans).
//   Meter { implicitHeight: 3; share: done / total; fill: Ui.accent }
Rectangle {
    id: meter
    property real share: 0
    property color fill: Ui.accent
    implicitHeight: 4
    radius: Math.min(2, Ui.smallRadius)
    color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.22)
    Rectangle {
        width: meter.width * Math.max(0, Math.min(1, meter.share))
        height: meter.height; radius: meter.radius
        color: meter.fill
        Behavior on width { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
    }
}
