import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Questions agents asked you, across all projects.
Sheet {
    id: dlg
    title: qsTr("Needs you")
    subtitle: backend.inbox.length === 0 ? qsTr("Nothing is waiting for you.") : qsTr("Questions and approvals from your agents. They carry on with other work while they wait.")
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
                    spacing: 8
                    Text {
                        textFormat: Text.PlainText
                        text: modelData.kind === "approval" ? qsTr("Approval") : qsTr("Question")
                        color: Ui.warn; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: (backend.threads, backend.chatLabel(modelData.thread_id))
                        elide: Text.ElideRight
                        color: Ui.link; font.pixelSize: Ui.fontSmall + 1
                        TapHandler { onTapped: { backend.selectProject(modelData.project_id); backend.selectThread(modelData.thread_id); dlg.close() } }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                    }
                }
                readonly property var req: modelData.kind === "approval" ? JSON.parse(modelData.body) : null
                Text {
                    Layout.fillWidth: true
                    visible: modelData.kind === "approval" && !(req && req.action === "skill_save") // a question's text is in its card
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
                SkillApproval { // the whole skill, to read before saving it
                    Layout.fillWidth: true
                    visible: !!col.req && col.req.action === "skill_save"
                    meta: visible ? Object.assign({ id: modelData.id }, col.req) : ({})
                    pending: true
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: modelData.kind === "approval" && !(col.req && col.req.action === "skill_save")
                    spacing: 8
                    PrimaryButton { text: qsTr("Approve"); onClicked: backend.answer(modelData.id, "approve") }
                    PrimaryButton { text: qsTr("Deny"); quiet: true; onClicked: backend.answer(modelData.id, "deny") }
                }
                AskCard {
                    Layout.fillWidth: true
                    visible: modelData.kind === "question"
                    itemId: modelData.id
                    question: modelData.body
                    ask: modelData.ask || ({ kind: "text", options: [], allow_other: true })
                }
            }
        }
    }
    footer: [ Item { Layout.fillWidth: true }, PrimaryButton { text: qsTr("Close"); quiet: true; onClicked: dlg.close() } ]
}
