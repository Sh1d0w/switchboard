import QtQuick

// A 4 px progress bar: a share done (0 to 1), or, with a negative share (not known yet), a
// short stretch going back and forth. A preparation's rows and readiness lines use it.
//   ProgressLine { share: done / total }
Rectangle {
    id: line
    property real share: -1
    property color fill: Ui.accent
    readonly property bool known: share >= 0
    implicitHeight: 4
    radius: height / 2
    clip: true
    color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.18)
    Rectangle {
        visible: line.known
        height: parent.height
        radius: height / 2
        color: line.fill
        width: line.width * Math.max(0, Math.min(1, line.share))
        Behavior on width { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    }
    Rectangle {
        id: sweep
        visible: !line.known
        height: parent.height
        radius: height / 2
        width: Math.max(24, line.width * 0.28)
        color: line.fill
        SequentialAnimation on x {
            running: sweep.visible && line.visible && line.width > 0
            loops: Animation.Infinite
            NumberAnimation { from: -sweep.width; to: line.width; duration: 1400; easing.type: Easing.InOutQuad }
        }
    }
}
