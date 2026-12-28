import QtQuick

// A key or key combination, drawn as a small key cap: KeyCap { text: "Ctrl+E" }.
// An icon can stand for a key that has no good name, e.g. KeyCap { text: "Ctrl+"; icon: "arrow-up" }.
Rectangle {
    id: cap
    property alias text: label.text
    property string icon: ""
    property color tint: Ui.text
    property int pixelSize: Ui.fontSmall
    implicitWidth: row.implicitWidth + 10
    implicitHeight: Math.max(18, label.implicitHeight + 4)
    radius: Ui.thumbCorner
    color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.12)
    border.color: Ui.line
    border.width: 1
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 1
        Text {
            id: label
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            color: Ui.chipInk(cap.tint)
            font.family: Ui.mono
            font.pixelSize: cap.pixelSize
        }
        Icon { anchors.verticalCenter: parent.verticalCenter; visible: cap.icon !== ""; name: cap.icon; size: 12; color: label.color }
    }
}
