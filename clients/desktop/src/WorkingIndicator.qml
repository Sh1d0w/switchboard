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
    Behavior on height { enabled: wi.animated; NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    Behavior on opacity { enabled: wi.animated; NumberAnimation { duration: Ui.normal } }
    Row {
        x: (wi.width - Math.min(wi.columnWidth, wi.width - 48)) / 2
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        Row {
            spacing: 4
            anchors.verticalCenter: parent.verticalCenter
            Repeater {
                model: 3
                delegate: Rectangle {
                    required property int index
                    width: 6; height: 6; radius: 3
                    color: Ui.accent
                    opacity: 0.35
                    SequentialAnimation on opacity {
                        running: wi.active
                        loops: Animation.Infinite
                        PauseAnimation { duration: index * 160 }
                        NumberAnimation { to: 1; duration: 320; easing.type: Easing.OutQuad }
                        NumberAnimation { to: 0.35; duration: 420; easing.type: Easing.InQuad }
                        PauseAnimation { duration: (2 - index) * 160 }
                    }
                    SequentialAnimation on y {
                        running: wi.active
                        loops: Animation.Infinite
                        PauseAnimation { duration: index * 160 }
                        NumberAnimation { to: -3; duration: 320; easing.type: Easing.OutQuad }
                        NumberAnimation { to: 0; duration: 420; easing.type: Easing.InQuad }
                        PauseAnimation { duration: (2 - index) * 160 }
                    }
                }
            }
        }
        Text {
            textFormat: Text.PlainText
            anchors.verticalCenter: parent.verticalCenter
            text: backend.activity || qsTr("Working")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
            font.italic: true
        }
    }
}
