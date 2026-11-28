import QtQuick

// A short message that rises in at the bottom and fades away.
Rectangle {
    id: toast
    property string message: ""
    property bool shown: false
    function show(msg) { message = msg; shown = true; hide.restart() }
    anchors.horizontalCenter: parent.horizontalCenter
    y: parent.height - (shown ? height + 28 : 0)
    opacity: shown ? 1 : 0
    visible: opacity > 0
    width: Math.min(label.implicitWidth + 32, parent.width - 40)
    height: label.implicitHeight + 18
    radius: Math.max(Ui.radius, 6)
    color: Ui.raised
    border.color: Ui.line
    z: 100
    Behavior on y { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
    Text {
        textFormat: Text.PlainText
        id: label
        anchors.centerIn: parent
        width: Math.min(implicitWidth, toast.parent.width - 72)
        text: toast.message
        color: Ui.strong
        font.pixelSize: Ui.fontBody
        wrapMode: Text.Wrap
    }
    Timer { id: hide; interval: 3600; onTriggered: toast.shown = false }
}
