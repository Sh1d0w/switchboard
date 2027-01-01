import QtQuick
import QtQuick.Layouts

// Under a design canvas while comments on it wait: how many, Discard (asked once more, by
// another button in another place, so a double click wipes nothing) and the way to the list they're sent from.
Rectangle {
    id: bar
    property var queue: null // CanvasQueue
    property bool asking: false
    readonly property int count: queue ? queue.count : 0
    signal reviewRequested()
    onCountChanged: asking = false
    onVisibleChanged: asking = false
    implicitHeight: 52
    color: Ui.surface

    Rectangle { width: parent.width; height: 1; color: Ui.line }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 12
        spacing: 8
        Column {
            Layout.fillWidth: true
            spacing: 1
            Text {
                objectName: "canvasQueueCount"
                width: parent.width
                textFormat: Text.PlainText
                text: bar.asking ? qsTr("Discard all %1?").arg(bar.count) : bar.count === 1 ? qsTr("1 comment") : qsTr("%1 comments").arg(bar.count)
                color: Ui.strong
                font.pixelSize: Ui.fontBody
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: bar.asking ? qsTr("Nothing was sent") : bar.queue && bar.queue.sending ? qsTr("Sending…") : qsTr("Not sent yet")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
            }
        }
        PrimaryButton {
            objectName: bar.asking ? "canvasQueueKeep" : "canvasQueueDiscard"
            quiet: true
            flat: true
            implicitHeight: 32
            enabled: !!bar.queue && !bar.queue.sending
            text: bar.asking ? qsTr("Keep") : qsTr("Discard")
            onClicked: bar.asking = !bar.asking
        }
        PrimaryButton {
            objectName: bar.asking ? "canvasQueueDiscardAll" : "canvasQueueReview"
            implicitHeight: 32
            tone: bar.asking ? Ui.bad : Ui.accent
            text: bar.asking ? qsTr("Discard") : qsTr("Review and send")
            onClicked: {
                if (bar.asking)
                    bar.queue.discard()
                else
                    bar.reviewRequested()
            }
        }
    }
}
