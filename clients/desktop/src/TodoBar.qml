import QtQuick
import QtQuick.Layouts

// The chat's live todo list, pinned above the transcript. Collapses to one line.
Rectangle {
    id: bar
    property bool open: true
    readonly property var items: backend.todos || []
    readonly property int done: items.filter(i => i.status === "completed").length
    readonly property var current: items.find(i => i.status === "in_progress")
    visible: items.length > 0
    color: Ui.sidebar
    implicitHeight: visible ? col.implicitHeight + 16 : 0
    clip: true
    Behavior on implicitHeight { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }

    ColumnLayout {
        id: col
        x: Math.max(20, (parent.width - 760) / 2)
        y: 8
        width: Math.min(760, parent.width - 40)
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Text { textFormat: Text.PlainText; text: bar.open ? "▾" : "▸"; color: Ui.muted; font.pixelSize: Ui.fontSmall }
            Text { textFormat: Text.PlainText; text: qsTr("Todos  %1 / %2").arg(bar.done).arg(bar.items.length); color: Ui.strong; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: !bar.open && bar.current !== undefined
                text: bar.current ? "▶ " + bar.current.content : ""
                color: Ui.text
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
            }
            Item { Layout.fillWidth: true; visible: bar.open || bar.current === undefined }
            Rectangle { // progress
                implicitWidth: 120; implicitHeight: 4; radius: 2
                color: Ui.line
                Rectangle {
                    height: parent.height; radius: 2
                    width: parent.width * (bar.items.length ? bar.done / bar.items.length : 0)
                    color: Ui.ok
                    Behavior on width { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
                }
            }
        }
        Repeater {
            model: bar.open ? bar.items : []
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                Layout.leftMargin: 18
                spacing: 8
                Text {
                    textFormat: Text.PlainText
                    text: modelData.status === "completed" ? "☑" : modelData.status === "in_progress" ? "▶" : modelData.status === "cancelled" ? "⊘" : "☐"
                    color: modelData.status === "completed" ? Ui.ok : modelData.status === "in_progress" ? Ui.accent : Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: modelData.content
                    color: modelData.status === "completed" ? Ui.muted : Ui.text
                    font.pixelSize: Ui.fontSmall + 1
                    font.strikeout: modelData.status === "completed"
                    elide: Text.ElideRight
                }
            }
        }
    }
    TapHandler { onTapped: bar.open = !bar.open }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line }
}
