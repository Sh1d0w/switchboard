import QtQuick
import Switchboard

// Over a video that waits for its bytes: a ring that fills with the download (a spinner while its
// size isn't known), and how much of it is here.
Column {
    id: vp
    property real received: 0
    property real total: -1
    property string text: total > 0 ? Ui.sizeOf(received, total) : ""
    property int ring: 56
    spacing: ring >= 56 ? 12 : 8
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        width: vp.ring; height: width; radius: width / 2
        color: Qt.rgba(0, 0, 0, 0.55)
        Spinner { objectName: "videoSpinner"; anchors.centerIn: parent; size: parent.width - 16; running: vp.visible && vp.total <= 0; tint: "white" }
        Canvas {
            anchors.fill: parent
            visible: vp.total > 0
            readonly property real v: vp.total > 0 ? Math.min(1, vp.received / vp.total) : 0
            onVChanged: requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.reset()
                const r = width / 2 - 5
                c.lineWidth = 3
                c.strokeStyle = "rgba(255,255,255,0.25)"
                c.beginPath(); c.arc(width / 2, height / 2, r, 0, Math.PI * 2); c.stroke()
                c.strokeStyle = "white"
                c.lineCap = "round"
                c.beginPath(); c.arc(width / 2, height / 2, r, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * Math.max(0.02, v)); c.stroke()
            }
        }
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: vp.text !== ""
        width: label.implicitWidth + 20; height: label.implicitHeight + (vp.ring >= 56 ? 10 : 6)
        radius: Ui.thumbCorner
        color: Qt.rgba(0, 0, 0, 0.55)
        Text { id: label; objectName: "videoProgressText"; anchors.centerIn: parent; textFormat: Text.PlainText; text: vp.text; color: "white"; font.pixelSize: vp.ring >= 56 ? Ui.fontBody : Ui.fontSmall }
    }
}
