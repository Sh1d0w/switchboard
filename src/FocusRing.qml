import QtQuick

// The ring round a control the keyboard is on, a gap away from it (inset: inside its edge, for
// a row that runs to the modal's own). Clicking a control doesn't show it.
//   FocusRing { target: btn }
Rectangle {
    property Item target: parent
    property bool inset: false
    property real corner: Ui.smallRadius
    visible: target.activeFocus && Ui.showsFocus
    anchors.fill: parent
    anchors.margins: inset ? 2 : -4
    radius: inset ? corner : corner + 4
    color: "transparent"
    border.width: 2
    border.color: Ui.accent
    z: 1
}
