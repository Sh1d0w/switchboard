import QtQuick

// A small status light. Running pulses softly; needs-you is red; done is green.
Item {
    id: lamp
    property string status: "idle"
    property bool unread: false
    property bool still: false // (running without its pulse)
    implicitWidth: 10
    implicitHeight: 10

    readonly property color tint: status === "running" || status === "starting" ? Ui.accentInk
                                 : status === "done" ? Ui.ok
                                 : status === "error" ? Ui.bad
                                 : status === "stopped" ? Ui.muted
                                 : unread ? Ui.accent : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.7)

    Rectangle {
        id: halo
        anchors.centerIn: parent
        width: 10; height: 10; radius: height / 2
        color: lamp.tint
        opacity: 0
        visible: !lamp.still && !Ui.still && (lamp.status === "running" || lamp.status === "starting")
        SequentialAnimation on scale {
            running: halo.visible
            loops: Animation.Infinite
            NumberAnimation { from: 1; to: 2.2; duration: 1100; easing.type: Easing.OutCubic }
            PauseAnimation { duration: 300 }
        }
        SequentialAnimation on opacity {
            running: halo.visible
            loops: Animation.Infinite
            NumberAnimation { from: 0.45; to: 0; duration: 1100; easing.type: Easing.OutCubic }
            PauseAnimation { duration: 300 }
        }
    }
    Rectangle {
        anchors.centerIn: parent
        width: lamp.status === "idle" && !lamp.unread ? 6 : 8
        height: width
        radius: width / 2
        color: lamp.status === "stopped" ? "transparent" : lamp.tint
        border.color: lamp.tint
        border.width: lamp.status === "stopped" ? 1.5 : 0
        Behavior on color { ColorAnimation { duration: Ui.normal } }
        Behavior on width { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    }
}
