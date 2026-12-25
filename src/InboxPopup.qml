import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Questions agents asked you, across all projects.
ModalFrame {
    id: dlg
    title: qsTr("Needs you")
    flush: true
    gap: 0
    above: 0
    below: 0
    readonly property int waiting: backend.inbox.length + laterApprovals.length
    note: waiting > 0 ? qsTr("%1 waiting").arg(waiting) : ""
    readonly property var laterApprovals: backend.approvalRequests.filter(c => c.later)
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
    onAboutToShow: linkAfter = ""
    onOpened: if (markId !== "") revealMarked()
    property string linkAfter: "" // (opens once the sheet is gone: closing, it would take the keyboard from the viewer)
    onClosed: {
        markId = ""
        const link = linkAfter
        linkAfter = ""
        if (link !== "") backend.openLink(link)
    }
    Timer { id: unmark; interval: 1600; onTriggered: dlg.markId = "" }
    // another Owner device's card, put off with Later: reviewed in the approval modal
    property real nowMs: Date.now() + backend.clockOffset
    Timer { interval: 1000; repeat: true; running: dlg.visible && dlg.laterApprovals.length > 0; onTriggered: dlg.nowMs = Date.now() + backend.clockOffset }
    EmptyState {
        visible: dlg.waiting === 0
        Layout.topMargin: 28
        Layout.bottomMargin: 28
        icon: "inbox"
        title: qsTr("Nothing is waiting for you.")
        text: qsTr("Questions and approvals from your agents show here. They carry on with other work while they wait.")
    }
    Repeater {
        model: dlg.laterApprovals
        delegate: Item {
            required property var modelData
            required property int index
            objectName: "inboxApproval"
            Layout.fillWidth: true
            implicitHeight: apCol.implicitHeight + 36
            Rectangle { visible: parent.index > 0; width: parent.width; height: 1; color: Ui.line }
            ColumnLayout {
                id: apCol
                x: 20; y: 16
                width: parent.width - 40
                spacing: 8
                RowLayout {
                    spacing: 8
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Approval request")
                        color: Ui.warn; font.pixelSize: Ui.fontBody
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: modelData.device_name
                        elide: Text.ElideRight
                        color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
                    }
                    Text {
                        objectName: "inboxApprovalLeft"
                        textFormat: Text.PlainText
                        readonly property int s: Math.max(0, Math.ceil((modelData.expires_at - dlg.nowMs) / 1000))
                        text: qsTr("%1 left").arg(Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0"))
                        color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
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
                    Layout.alignment: Qt.AlignRight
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
            required property int index
            objectName: "inboxCard"
            property bool details: false // the commit and its diff, folded under Details
            readonly property bool marked: dlg.markId !== "" && dlg.markId === modelData.id
            Layout.fillWidth: true
            implicitHeight: col.implicitHeight + 36
            color: marked ? Ui.accentSoft : "transparent"
            Behavior on color { ColorAnimation { duration: Ui.normal } }
            Rectangle { visible: card.index > 0 || dlg.laterApprovals.length > 0; width: parent.width; height: 1; color: Ui.line }
            ColumnLayout {
                id: col
                x: 20; y: 16
                width: parent.width - 40
                spacing: 8
                RowLayout {
                    spacing: 5
                    Text {
                        textFormat: Text.PlainText
                        text: col.auto ? qsTr("Automation") : col.signIn ? qsTr("Sign-in") : col.res ? qsTr("Machine") : modelData.kind === "approval" ? (from.text !== "" ? qsTr("Approval for") : qsTr("Approval")) : (from.text !== "" ? qsTr("Question from") : qsTr("Question"))
                        color: Ui.secondary; font.pixelSize: Ui.fontBody
                    }
                    Text {
                        id: from
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        Layout.maximumWidth: implicitWidth + 1
                        text: (backend.threads, backend.machines, col.res ? (backend.machines.find(m => m.id === col.req.machine_id) || {}).name || col.req.machine_id || ""
                               : modelData.thread_id ? backend.chatLabel(modelData.thread_id) : (backend.projects.find(p => p.id === modelData.project_id) || {}).name || "")
                        elide: Text.ElideRight
                        color: Ui.link; font.pixelSize: Ui.fontBody
                        TapHandler { onTapped: dlg.openItem(modelData, col.req) }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        KeyPress { inset: false; visible: from.text !== ""; onPressed: dlg.openItem(modelData, col.req) }
                    }
                    Item { Layout.fillWidth: true }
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
                Text {
                    Layout.fillWidth: true
                    visible: modelData.kind === "approval" && !(req && (req.action || "").startsWith("skill_")) && !col.auto && !col.mcp && !col.boot // a question's text is in its card
                    wrapMode: Text.Wrap
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    textFormat: Text.PlainText // agent-written
                    readonly property var req: col.req // declared on the column, not visible here by name
                    font.family: req && req.action === "tool" ? Ui.mono : Qt.application.font.family
                    text: !req ? modelData.body
                        : req.action === "tool" ? (req.detail || req.title)
                        : req.action === "open_pull_request" ? qsTr("Open a pull request “%1” from %2 in %3").arg(req.title).arg(req.chat_branch).arg(req.repo)
                        : req.action === "workflow_save" ? qsTr("Proposed a workflow (removed feature)") // (a 1.14 server's)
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
                    color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
                    text: col.signIn ? (col.req.reason || "") + qsTr(". Its tools fail until then; chats carry on without them.") : ""
                }
                RowLayout {
                    visible: col.signIn
                    spacing: 8
                    Item { Layout.fillWidth: true }
                    PrimaryButton { text: qsTr("Dismiss"); quiet: true; onClicked: backend.answer(modelData.id, "dismiss") }
                    PrimaryButton { text: qsTr("Sign in"); icon: "log-in"; onClicked: { dlg.close(); backend.openSettings(1) } }
                }
                readonly property bool staged: modelData.kind === "approval" && !!col.req && (col.req.action === "push_branch" || col.req.action === "open_pull_request") && !!col.req.commit
                Item {
                    objectName: "inboxDetails"
                    visible: col.staged
                    implicitWidth: det.implicitWidth
                    implicitHeight: det.implicitHeight
                    Row {
                        id: det
                        spacing: 4
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: card.details ? "chevron-down" : "chevron-right"; size: 13; color: Ui.secondary }
                        Text {
                            textFormat: Text.PlainText
                            text: qsTr("Details")
                            color: detHover.hovered ? Ui.strong : Ui.secondary
                            font.pixelSize: Ui.fontBody
                        }
                    }
                    HoverHandler { id: detHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: card.details = !card.details }
                    KeyPress { inset: false; onPressed: card.details = !card.details }
                }
                Text { // the exact commit, and what it changes (from the server's staged copy)
                    visible: stagedDiff.visible
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: qsTr("Commit %1 — exactly this commit is published if you approve").arg((col.req && col.req.commit || "").slice(0, 12))
                    color: Ui.secondary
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
                    color: col.req && col.req.error ? Ui.bad : Ui.secondary
                    font.pixelSize: Ui.fontSmall + 1
                    text: !col.auto ? "" : col.req.error ? col.req.error : qsTr("Why: %1").arg(col.req.reason || "")
                }
                RowLayout {
                    visible: col.auto
                    spacing: 8
                    Item { Layout.fillWidth: true }
                    PrimaryButton {
                        text: col.notice ? qsTr("Dismiss") : qsTr("Decline")
                        quiet: true
                        onClicked: backend.answer(modelData.id, col.notice ? "dismiss" : "deny")
                    }
                    PrimaryButton {
                        visible: !col.notice
                        text: qsTr("Open in chat")
                        onClicked: { backend.selectProject(modelData.project_id); backend.selectThread(modelData.thread_id); dlg.close() }
                    }
                    PrimaryButton {
                        visible: col.notice
                        text: col.auto && col.req.action === "automations_paused" ? qsTr("Open Automations") : qsTr("Open automation")
                        onClicked: dlg.openItem(modelData, col.req)
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: modelData.kind === "approval" && !(col.req && (col.req.action || "").startsWith("skill_")) && !col.auto && !col.mcp && !col.boot
                    spacing: 8
                    Item { Layout.fillWidth: true }
                    PrimaryButton { text: qsTr("Deny"); quiet: true; onClicked: backend.answer(modelData.id, "deny") }
                    PrimaryButton { visible: !(col.req && col.req.action === "workflow_save"); text: qsTr("Approve"); onClicked: backend.answer(modelData.id, "approve") }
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
                    color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
                    text: col.boot ? qsTr("Why: %1").arg(col.req.reason || "") : ""
                }
                RowLayout {
                    visible: col.boot
                    spacing: 8
                    Item { Layout.fillWidth: true }
                    PrimaryButton { text: qsTr("Decline"); quiet: true; onClicked: backend.answer(modelData.id, "deny") }
                    PrimaryButton { // the diff is read in the chat's card before approving
                        text: qsTr("Open in chat")
                        onClicked: { backend.selectProject(modelData.project_id); backend.selectThread(modelData.thread_id); dlg.close() }
                    }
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
                            color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
                            text: col.res ? (col.req.text || "") : "" // (the server's words, as they are: "qemu isn't installed")
                        }
                    }
                }
                RowLayout {
                    visible: col.res
                    spacing: 8
                    Item { Layout.fillWidth: true }
                    // (answered with anything: nothing goes to a chat; the server also takes it back when the cause goes)
                    PrimaryButton { objectName: "inboxResourceDismiss"; text: qsTr("Dismiss"); quiet: true; onClicked: backend.answer(modelData.id, "dismiss") }
                    PrimaryButton { objectName: "inboxResourceOpen"; text: qsTr("Open"); icon: "container"; onClicked: dlg.openItem(modelData, col.req) }
                }
                AskCard {
                    Layout.fillWidth: true
                    visible: modelData.kind === "question"
                    itemId: modelData.id
                    question: modelData.body
                    ask: modelData.ask || ({ kind: "text", options: [], allow_other: true })
                    onLinkActivated: (link) => dlg.openLink(modelData, link)
                }
            }
        }
    }
    // A link in a question. An artifact opens over the sheet, so the question can be answered
    // after; only the open project's do, so another project's question opens its chat first.
    function openLink(item, link) {
        const here = !item.project_id || item.project_id === backend.projectId
        if (here && /^artifact:/i.test(link)) {
            backend.openLink(link)
            return
        }
        linkAfter = link
        if (here) dlg.close()
        else openItem(item, null)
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
}
