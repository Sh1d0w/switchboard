import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// The open chat's timers as a list (its agent asked to be woken later: docs concepts/timers.md):
// each with its note, when it fires next, and Cancel. TimersChip and the chat header's ••• menu
// (when the chip has left the bar) open it. Nothing with none. The notes are the agent's words:
// plain text.
Popup {
    id: list
    objectName: "timersList"
    property var timers: backend.timers
    property double now: Date.now() // (the relative times are redrawn every 30 s)

    width: 360
    padding: 6
    focus: true // (Esc reaches it at once)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { radius: Math.max(Ui.radius, 8); color: Ui.raised; border.color: Ui.line }

    // when next, and how often: "in 12m, then every 10m · fired 2 of 12"
    function when(t) {
        const rep = backend.timerRepeat(t)
        return backend.timerNext(t, now) + (rep !== "" ? ", " + rep : "")
    }

    Timer {
        interval: 30000
        repeat: true
        running: list.visible
        onTriggered: list.now = Date.now()
    }
    onVisibleChanged: if (visible) now = Date.now()
    onTimersChanged: {
        now = Date.now()
        if (timers.length === 0) list.close()
    }
    Connections { target: backend; function onThreadSelected() { list.close() } }

    contentItem: Column {
        spacing: 2
        Text {
            x: 10
            width: parent.width - 20
            topPadding: 4
            bottomPadding: 4
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: qsTr("When a timer fires, the agent's next turn starts with its note.")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
        }
        Repeater {
            model: KeyedModel { key: "id"; rows: list.timers }
            Rectangle {
                id: row
                required property var modelData
                property bool cancelling: false
                width: list.availableWidth
                implicitHeight: rl.implicitHeight + 16
                radius: Math.max(Ui.smallRadius, 5)
                color: rh.hovered ? Ui.selection : "transparent"
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                HoverHandler { id: rh }
                RowLayout {
                    id: rl
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 10
                    anchors.rightMargin: 6
                    spacing: 10
                    Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: "alarm-clock"; size: 14; color: Ui.accent }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            objectName: "timerNote"
                            Layout.fillWidth: true
                            textFormat: Text.PlainText // (the agent's words: never markdown, never a link)
                            wrapMode: Text.Wrap
                            maximumLineCount: 4
                            elide: Text.ElideRight
                            text: row.modelData.note
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                        }
                        Text {
                            objectName: "timerWhen"
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            text: list.when(row.modelData)
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                        }
                    }
                    PrimaryButton {
                        objectName: "timerCancel"
                        Layout.alignment: Qt.AlignTop
                        implicitHeight: 28
                        quiet: true
                        text: qsTr("Cancel")
                        busy: row.cancelling
                        enabled: !row.cancelling
                        // no confirm: the agent can set it again
                        onClicked: {
                            row.cancelling = true
                            backend.request("DELETE", "/threads/" + row.modelData.thread_id + "/timers/" + row.modelData.id, null, (e) => {
                                row.cancelling = false
                                if (e) backend.toast(e)
                                backend.loadTimers() // (the timer event says so too)
                            })
                        }
                    }
                }
            }
        }
    }
}