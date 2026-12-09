import QtQuick

// Shown under the transcript while the agent works: three soft bouncing dots and what it
// is doing. Fades away when the turn ends.
Item {
    id: wi
    property bool active: false
    property real columnWidth: 760
    height: active ? 40 : 0
    opacity: active ? 1 : 0
    property bool animated: true // false: changes show at once (a chat being opened)
    property string text: ""     // what it says ("": the agent's activity, or Working)
    Behavior on height { enabled: wi.animated; NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    Behavior on opacity { enabled: wi.animated; NumberAnimation { duration: Ui.normal } }
    Row {
        x: (wi.width - Math.min(wi.columnWidth, wi.width - 48)) / 2
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        PulseDots {
            anchors.verticalCenter: parent.verticalCenter
            running: wi.active
        }
        Text {
            textFormat: Text.PlainText
            anchors.verticalCenter: parent.verticalCenter
            text: wi.text || backend.activity || qsTr("Working")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
            font.italic: true
        }
    }
}
