import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Questions agents asked you, across all projects.
Sheet {
    id: dlg
    title: qsTr("Needs you")
    readonly property var laterApprovals: backend.approvalRequests.filter(c => c.later)
    subtitle: backend.inbox.length === 0 && laterApprovals.length === 0 ? qsTr("Nothing is waiting for you.") : qsTr("Questions and approvals from your agents. They carry on with other work while they wait.")
    // One item in view and marked for a moment (the coordinator's Overview panel: a click on
    // its row); everything is answered here, as always.
    property string markId: ""
    function openAt(id) {
        markId = id
        if (opened) revealMarked()
        else open() // (onOpened reveals it, once the sheet has its size)
    }
    function revealMarked() {
        for (let i = 0; i < cards.count; ++i) {
            const c = cards.itemAt(i)
            if (c && c.modelData.id === markId) { dlg.reveal(c); break }
        }
        unmark.restart()
    }
    onOpened: if (markId !== "") revealMarked()
    onClosed: markId = ""
    Timer { id: unmark; interval: 1600; onTriggered: dlg.markId = "" }
    // another Owner device's card, put off with Later: reviewed in the approval modal
    property real nowMs: Date.now() + backend.clockOffset
    Timer { interval: 1000; repeat: true; running: dlg.visible && dlg.laterApprovals.length > 0; onTriggered: dlg.nowMs = Date.now() + backend.clockOffset }
    Repeater {
        model: dlg.laterApprovals
        delegate: Rectangle {
            required property var modelData
            objectName: "inboxApproval"
            Layout.fillWidth: true
            implicitHeight: apCol.implicitHeight + 24
            radius: Ui.radius
            color: Ui.surface
            border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.4)
            ColumnLayout {
                id: apCol
                x: 14; y: 12
                width: parent.width - 28
                spacing: 8
                RowLayout {
                    spacing: 8
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Approval request")
                        color: Ui.warn; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: modelData.device_name
                        elide: Text.ElideRight
                        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                    }
                    Text {
                        objectName: "inboxApprovalLeft"
                        textFormat: Text.PlainText
                        readonly property int s: Math.max(0, Math.ceil((modelData.expires_at - dlg.nowMs) / 1000))
                        text: qsTr("%1 left").arg(Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0"))
                        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                    }
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                    text: modelData.method + " " + modelData.path
                    color: Ui.strong; font.pixelSize: Ui.fontBody; font.family: Ui.mono
                }
                PrimaryButton {
                    objectName: "inboxApprovalReview"
                    text: qsTr("Review")
                    onClicked: { dlg.close(); backend.reviewApproval(modelData.id) }
                }
            }
        }
    }
    Repeater {
        id: cards
        model: backend.inbox
        delegate: Rectangle {
            id: card
            required property var modelData
            objectName: "inboxCard"
            property bool details: false // the commit and its diff, folded under Details
            readonly property bool marked: dlg.markId !== "" && dlg.markId === modelData.id
            Layout.fillWidth: true
            implicitHeight: col.implicitHeight + 24
            radius: Ui.radius
            color: marked ? Qt.tint(Ui.surface, Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.08)) : Ui.surface
            border.color: marked ? Ui.accent : Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.4)
            border.width: marked ? 2 : 1
            Behavior on color { ColorAnimation { duration: Ui.normal } }
            Behavior on border.color { ColorAnimation { duration: Ui.normal } }
            ColumnLayout {
                id: col
                x: 14; y: 12
                width: parent.width - 28
                spacing: 8
                RowLayout {
                    spacing: 8
                    Text {
                        textFormat: Text.PlainText
                        text: col.auto ? qsTr("Automation") : col.signIn ? qsTr("Sign-in") : col.res ? qsTr("Machine") : modelData.kind === "approval" ? qsTr("Approval") : qsTr("Question")
                        color: Ui.warn; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: (backend.threads, backend.machines, col.res ? (backend.machines.find(m => m.id === col.req.machine_id) || {}).name || col.req.machine_id || ""
                               : modelData.thread_id ? backend.chatLabel(modelData.thread_id) : (backend.projects.find(p => p.id === modelData.project_id) || {}).name || "")
                        elide: Text.ElideRight
                        color: Ui.link; font.pixelSize: Ui.fontSmall + 1
                        TapHandler { onTapped: dlg.openItem(modelData, col.req) }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                    }
                }
                readonly property var req: modelData.kind === "approval" || modelData.kind === "automation" || modelData.kind === "mcp_auth" || modelData.kind === "resource" ? JSON.parse(modelData.body) : null
                // a machine's notice: Docker for agents can't run there, or couldn't be prepared
                readonly property bool res: modelData.kind === "resource" && !!req
                // connected tools: a call to approve, or a server to sign in to again
                readonly property bool mcp: !!req && req.action === "mcp_call"
                readonly property bool signIn: modelData.kind === "mcp_auth"
                // an automation: an agent's proposal to approve, or one that couldn't start
                readonly property bool auto: !!req && (req.action === "automation_save" || req.action === "automation_failed" || req.action === "automations_paused")
                readonly property bool notice: auto && req.action !== "automation_save"
                // a bootstrap script: read (as a diff) and answered in its chat
                readonly property bool boot: !!req && req.action === "bootstrap_save"
                // a workflow: what it changes, answered here
                readonly property bool wf: !!req && req.action === "workflow_save"
                readonly property var wfProblems: wf && Array.isArray(req.problems) ? req.problems : []
                readonly property var wfChanges: wf && req.changes ? req.changes.split("\n") : []
                readonly property var wfGraph: { try { return wf ? JSON.parse(req.payload || "{}").graph || {} : {} } catch (e) { return {} } }
                Text {
                    Layout.fillWidth: true
                    visible: modelData.kind === "approval" && !(req && (req.action || "").startsWith("skill_")) && !col.auto && !col.mcp && !col.boot && !col.wf // a question's text is in its card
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
                // "Approve Jira: Create an issue": the call with its exact arguments
                Text {
                    visible: col.mcp
                    Layout.fillWidth: true
                    textFormat: Text.PlainText // the server's words
                    wrapMode: Text.Wrap
                    color: Ui.strong; font.pixelSize: Ui.fontBody
                    text: col.mcp ? qsTr("Approve %1: %2").arg(col.req.server_name || "").arg(col.req.title || col.req.tool || "") : ""
                }
                McpApprovalCard {
                    Layout.fillWidth: true
                    visible: col.mcp
                    meta: visible ? Object.assign({ id: modelData.id }, col.req) : ({})
                    pending: true
                }
                // "Jira needs you to sign in again"
                Text {
                    visible: col.signIn
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: Ui.strong; font.pixelSize: Ui.fontBody
                    text: col.signIn ? qsTr("%1 needs you to sign in again").arg(col.req.server_name || "") : ""
                }
                Text {
                    visible: col.signIn && !!col.req.reason
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                    text: col.signIn ? (col.req.reason || "") + qsTr(". Its tools fail until then; chats carry on without them.") : ""
                }
                RowLayout {
                    visible: col.signIn
                    spacing: 8
                    PrimaryButton { text: qsTr("Sign in"); icon: "log-in"; onClicked: { dlg.close(); backend.openSettings(1) } }
                    PrimaryButton { text: qsTr("Dismiss"); quiet: true; onClicked: backend.answer(modelData.id, "dismiss") }
                }
                readonly property bool staged: modelData.kind === "approval" && !!col.req && (col.req.action === "push_branch" || col.req.action === "open_pull_request") && !!col.req.commit
                RowLayout {
                    objectName: "inboxDetails"
                    visible: col.staged
                    spacing: 4
                    Icon { name: card.details ? "chevron-down" : "chevron-right"; size: 13; color: Ui.muted }
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Details")
                        color: detHover.hovered ? Ui.strong : Ui.muted
                        font.pixelSize: Ui.fontSmall + 1
                        font.weight: Font.Medium
                    }
                    HoverHandler { id: detHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: card.details = !card.details }
                }
                Text { // the exact commit, and what it changes (from the server's staged copy)
                    visible: stagedDiff.visible
                    textFormat: Text.PlainText
                    text: qsTr("Commit %1 — exactly this commit is published if you approve").arg((col.req && col.req.commit || "").slice(0, 12))
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.family: Ui.mono
                }
                StagedDiff {
                    id: stagedDiff
                    objectName: "inboxStagedDiff"
                    Layout.fillWidth: true
                    visible: col.staged && card.details
                    itemId: visible ? modelData.id : ""
                    commit: col.req && col.req.commit || ""
                }
                SkillApproval { // the whole skill, to read before saving it
                    Layout.fillWidth: true
                    visible: !!col.req && (col.req.action || "").startsWith("skill_")
                    meta: visible ? Object.assign({ id: modelData.id }, col.req) : ({})
                    projectId: modelData.project_id || ""
                    pending: true
                }
                // an automation: its name (plain text) and what can be done here
                Text {
                    visible: col.auto
                    Layout.fillWidth: true
                    textFormat: Text.PlainText // the agent's or the user's words
                    wrapMode: Text.Wrap
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    text: !col.auto ? "" : col.req.action === "automation_save"
                        ? (col.req.op === "edit" ? qsTr("Approve changes to the automation: %1") : qsTr("Approve automation: %1")).arg(col.req.name || "")
                        : col.req.action === "automations_paused" ? qsTr("Automations paused after a restore")
                        : qsTr("Automation couldn't start: %1").arg(col.req.name || "")
                }
                Text {
                    visible: col.auto && (col.req.error || col.req.reason || "") !== ""
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: col.req && col.req.error ? Ui.bad : Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                    text: !col.auto ? "" : col.req.error ? col.req.error : qsTr("Why: %1").arg(col.req.reason || "")
                }
                RowLayout {
                    visible: col.auto
                    spacing: 8
                    PrimaryButton {
                        visible: col.auto && col.req.action === "automation_save"
                        text: qsTr("Open in chat")
                        onClicked: { backend.selectProject(modelData.project_id); backend.selectThread(modelData.thread_id); dlg.close() }
                    }
                    PrimaryButton {
                        visible: col.notice
                        text: col.auto && col.req.action === "automations_paused" ? qsTr("Open Automations") : qsTr("Open automation")
                        onClicked: dlg.openItem(modelData, col.req)
                    }
                    PrimaryButton {
                        visible: col.notice
                        text: qsTr("Dismiss")
                        quiet: true
                        onClicked: backend.answer(modelData.id, "dismiss")
                    }
                    PrimaryButton {
                        visible: col.auto && col.req.action === "automation_save"
                        text: qsTr("Decline")
                        quiet: true
                        onClicked: backend.answer(modelData.id, "deny")
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: modelData.kind === "approval" && !(col.req && (col.req.action || "").startsWith("skill_")) && !col.auto && !col.mcp && !col.boot && !col.wf
                    spacing: 8
                    PrimaryButton { text: qsTr("Approve"); onClicked: backend.answer(modelData.id, "approve") }
                    PrimaryButton { text: qsTr("Deny"); quiet: true; onClicked: backend.answer(modelData.id, "deny") }
                }
                Text {
                    visible: col.wf
                    Layout.fillWidth: true
                    textFormat: Text.PlainText // the agent's words
                    wrapMode: Text.Wrap
                    color: Ui.strong; font.pixelSize: Ui.fontBody
                    text: !col.wf ? "" : col.req.op === "edit" ? qsTr("Approve a change to the workflow “%1” in %2").arg(col.req.name || "").arg(col.req.project || "")
                                                               : qsTr("Approve a new workflow “%1” in %2").arg(col.req.name || "").arg(col.req.project || "")
                }
                Text {
                    visible: col.wf && !!col.req.changes
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono
                    text: col.wfChanges.slice(0, 8).join("\n")
                }
                Text {
                    objectName: "workflowChangesMore"
                    visible: col.wfChanges.length > 8
                    textFormat: Text.PlainText
                    color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                    text: qsTr("+%n more", "", col.wfChanges.length - 8)
                }
                Repeater { // what keeps it from running: saved as a draft
                    model: col.wfProblems.slice(0, 5)
                    WorkflowProblemRow {
                        required property var modelData
                        problem: modelData
                        graph: col.wfGraph
                    }
                }
                Text {
                    objectName: "workflowProblemsMore"
                    visible: col.wfProblems.length > 5
                    textFormat: Text.PlainText
                    color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                    text: qsTr("+%n more", "", col.wfProblems.length - 5)
                }
                RowLayout {
                    visible: col.wf
                    spacing: 8
                    PrimaryButton { objectName: "workflowSave"; text: col.wfProblems.length > 0 ? qsTr("Save as draft") : qsTr("Save workflow"); onClicked: backend.answer(modelData.id, "approve") }
                    PrimaryButton { text: qsTr("Decline"); quiet: true; onClicked: backend.answer(modelData.id, "deny") }
                    PrimaryButton {
                        text: qsTr("Open in chat"); flat: true; quiet: true
                        onClicked: { backend.selectProject(modelData.project_id); backend.selectThread(modelData.thread_id); dlg.close() }
                    }
                }
                Text {
                    visible: col.boot
                    Layout.fillWidth: true
                    textFormat: Text.PlainText // the agent's words
                    wrapMode: Text.Wrap
                    color: Ui.strong; font.pixelSize: Ui.fontBody
                    text: col.boot ? qsTr("Approve a new bootstrap script for %1").arg(col.req.project || "") : ""
                }
                Text {
                    visible: col.boot && !!col.req.reason
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                    text: col.boot ? qsTr("Why: %1").arg(col.req.reason || "") : ""
                }
                RowLayout {
                    visible: col.boot
                    spacing: 8
                    PrimaryButton { // the diff is read in the chat's card before approving
                        text: qsTr("Open in chat")
                        onClicked: { backend.selectProject(modelData.project_id); backend.selectThread(modelData.thread_id); dlg.close() }
                    }
                    PrimaryButton { text: qsTr("Decline"); quiet: true; onClicked: backend.answer(modelData.id, "deny") }
                }
                RowLayout { // a machine's notice: its words, and Open (the machine's Resources)
                    objectName: "inboxResource"
                    visible: col.res
                    Layout.fillWidth: true
                    spacing: 10
                    Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: "triangle-alert"; size: 15; color: Ui.warn }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: Ui.strong; font.pixelSize: Ui.fontBody
                            text: col.res ? (col.req.title || "") : ""
                        }
                        Text {
                            visible: text !== ""
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                            text: col.res ? (col.req.text || "") : "" // (the server's words, as they are: "qemu isn't installed")
                        }
                    }
                }
                RowLayout {
                    visible: col.res
                    spacing: 8
                    PrimaryButton { objectName: "inboxResourceOpen"; text: qsTr("Open"); icon: "container"; onClicked: dlg.openItem(modelData, col.req) }
                    // (answered with anything: nothing goes to a chat; the server also takes it back when the cause goes)
                    PrimaryButton { objectName: "inboxResourceDismiss"; text: qsTr("Dismiss"); quiet: true; onClicked: backend.answer(modelData.id, "dismiss") }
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
    // an item's place: an automation notice opens Automations (on that automation, or on its
    // project's list); anything else, its chat
    function openItem(item, req) {
        dlg.close()
        if (item.kind === "mcp_auth") { // a project's own server is signed in to in that project's settings
            const srv = req ? backend.mcpServers.find(s => s.id === req.server_id) : null
            if (srv && srv.project_id) backend.openProjectSettings(srv.project_id, "network")
            else backend.openSettings(1)
            return
        }
        if (item.kind === "resource" && req && req.cause === "token") { // a refused token rotation: the Owner's rotate settles it (Security → Machine tokens)
            backend.openSettings(12)
            return
        }
        if (item.kind === "resource" && req) { // a machine's notice: its Resources
            backend.openMachine(req.machine_id || "", "resources")
            return
        }
        if (item.kind === "automation" && req) {
            if (req.action === "automations_paused") backend.openAutomationsFor(item.project_id)
            else backend.openAutomation(req.automation_id || "")
            return
        }
        backend.selectProject(item.project_id)
        backend.selectThread(item.thread_id)
    }
    footer: [ Item { Layout.fillWidth: true }, PrimaryButton { text: qsTr("Close"); quiet: true; onClicked: dlg.close() } ]
}
