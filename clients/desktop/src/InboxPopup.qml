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
                readonly property var req: modelData.kind === "approval" ? JSON.parse(modelData.body) : null
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    textFormat: Text.PlainText // agent-written
                    readonly property var req: col.req // declared on the column, not visible here by name
                    font.family: req && req.action === "tool" ? Ui.mono : Qt.application.font.family
                    text: !req ? modelData.body
                        : req.action === "tool" ? (req.detail || req.title)
                        : req.action === "open_pull_request" ? qsTr("Open a pull request “%1” from %2 in %3").arg(req.title).arg(req.chat_branch).arg(req.repo)
                        : qsTr("Push %1 of %2%3").arg(req.chat_branch).arg(req.repo).arg(req.branch ? qsTr(" as %1").arg(req.branch) : "")
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: modelData.kind === "approval"
                    spacing: 8
                    PrimaryButton { text: qsTr("Approve"); onClicked: backend.answer(modelData.id, "approve") }
                    PrimaryButton { text: qsTr("Deny"); quiet: true; onClicked: backend.answer(modelData.id, "deny") }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: modelData.kind !== "approval"
                    TextField { id: ans; Layout.fillWidth: true; placeholderText: qsTr("Your answer"); Material.roundedScale: theme.radius; onAccepted: if (text.trim()) backend.answer(modelData.id, text) }
                    PrimaryButton { text: qsTr("Answer"); enabled: ans.text.trim() !== ""; onClicked: backend.answer(modelData.id, ans.text) }
                }
            }
        }
    }
    footer: [ Item { Layout.fillWidth: true }, PrimaryButton { text: qsTr("Close"); quiet: true; onClicked: dlg.close() } ]
}
