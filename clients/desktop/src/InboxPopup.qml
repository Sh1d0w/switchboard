import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Questions agents asked you, across all projects.
Sheet {
    id: dlg
    title: qsTr("Inbox")
    subtitle: backend.inbox.length === 0 ? qsTr("Nothing waiting for you.") : qsTr("Agents keep working on other things while they wait for your answer.")
    Repeater {
        model: backend.inbox
        delegate: Rectangle {
            required property var modelData
            Layout.fillWidth: true
            implicitHeight: col.implicitHeight + 24
            radius: Ui.radius
            color: Ui.surface
            border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.4)
            ColumnLayout {
                id: col
                x: 14; y: 12
                width: parent.width - 28
                spacing: 8
                RowLayout {
                    Text { text: "?"; color: Ui.warn; font.bold: true }
                    Text {
                        Layout.fillWidth: true
                        text: modelData.thread_id
                        color: Ui.link; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                        TapHandler { onTapped: { backend.selectProject(modelData.project_id); backend.selectThread(modelData.thread_id); dlg.close() } }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                    }
                }
                Text { Layout.fillWidth: true; text: modelData.body; color: Ui.strong; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
                RowLayout {
                    Layout.fillWidth: true
                    TextField { id: ans; Layout.fillWidth: true; placeholderText: qsTr("Your answer"); Material.roundedScale: theme.radius; onAccepted: if (text.trim()) backend.answer(modelData.id, text) }
                    PrimaryButton { text: qsTr("Answer"); enabled: ans.text.trim() !== ""; onClicked: backend.answer(modelData.id, ans.text) }
                }
            }
        }
    }
    footer: [ Item { Layout.fillWidth: true }, PrimaryButton { text: qsTr("Close"); quiet: true; onClicked: dlg.close() } ]
}
