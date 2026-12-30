import QtQuick

// A ring that tightens round a button under the pointer (its FocusRing has the keyboard's).
//   HoverRing { target: btn; on: btn.hovered && btn.enabled }
Rectangle {
    property Item target: parent
    property bool on: false
    readonly property bool shown: on && !(target.activeFocus && Ui.showsFocus)
    property real gap: shown || Ui.still ? 3 : 8
    anchors.fill: parent
    anchors.margins: -gap
    radius: height / 2
    color: "transparent"
    border.width: 1.5
    border.color: Ui.link
    opacity: shown ? 1 : 0
    Behavior on gap { enabled: !Ui.still; NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
    Behavior on opacity { enabled: !Ui.still; NumberAnimation { duration: Ui.fast } }
}
