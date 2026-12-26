import QtQuick
import QtQuick.Shapes

// Drag files anywhere over the chat to attach them: the pane dims under a dashed outline
// that says so.
Item {
    id: ov
    signal dropped(var urls)
    readonly property bool active: drop.containsDrag

    DropArea {
        id: drop
        anchors.fill: parent
        onEntered: (d) => {
            if (!d.hasUrls) { d.accepted = false; return }
            d.accept(Qt.CopyAction)
        }
        onDropped: (d) => {
            const urls = Array.from(d.urls).filter((u) => String(u).startsWith("file:"))
            if (urls.length === 0) {
                backend.toast(qsTr("Only files from this computer can be attached"))
                return
            }
            d.accept(Qt.CopyAction)
            ov.dropped(urls)
        }
    }

    Rectangle { // the veil
        anchors.fill: parent
        color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.93)
        opacity: ov.active ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }

        Item {
            id: frame
            anchors.fill: parent
            anchors.margins: 18
            scale: ov.active ? 1 : 0.97
            Behavior on scale { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
            Rectangle {
                anchors.fill: parent
                radius: Ui.windowCorner
                color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.06)
            }
            Shape { // dashed outline, gently moving
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    id: outline
                    strokeColor: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.85)
                    strokeWidth: 2
                    strokeStyle: ShapePath.DashLine
                    dashPattern: [5, 4]
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    PathRectangle { x: 1; y: 1; width: frame.width - 2; height: frame.height - 2; radius: Ui.windowCorner }
                    NumberAnimation on dashOffset { running: ov.active; from: 9; to: 0; duration: 900; loops: Animation.Infinite }
                }
            }
            Column {
                anchors.centerIn: parent
                spacing: 12
                Rectangle {
                    id: disc
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 72; height: 72
                    radius: height / 2
                    color: Ui.accentSoft
                    border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.4)
                    Icon {
                        anchors.centerIn: parent
                        name: "paperclip"
                        size: 30
                        color: Ui.accentInk
                        SequentialAnimation on anchors.verticalCenterOffset {
                            running: ov.active
                            loops: Animation.Infinite
                            NumberAnimation { from: 0; to: -4; duration: 700; easing.type: Easing.InOutSine }
                            NumberAnimation { from: -4; to: 0; duration: 700; easing.type: Easing.InOutSine }
                        }
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Drop to attach")
                    color: Ui.strong
                    font.pixelSize: Ui.fontTitle
                    font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Images, videos and files, up to %1 each").arg(Ui.limitSize(backend.uploadLimits.max_file || 20 * 1024 * 1024))
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
            }
        }
    }
}
