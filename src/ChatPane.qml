import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Effects
import QtQuick.Layouts
import Switchboard

// The open chat: header (its views with their state in it, ChatDock.qml),
// live todos, the transcript, and the composer.
Rectangle {
    id: pane
    objectName: "chatPane"
    color: Ui.bg
    signal pickModel()
    property bool modelPickerOpen: false
    readonly property Item modelChipItem: composerBox.modelChipItem
    signal openImage(var items, int index) // pictures for the viewer, and the one to show first
    signal openDocument(var doc)           // a document for the page viewer (DocumentCard.documentInfo())
    signal saveImage(var item) // a picture's Download, for the window's saver
    signal editProject()
    signal inspect(string tab) // a dock pill: its view large over the window (or closed, when it shows)
    signal showSidebar()
    signal showWork() // the project's other tab
    // (a tap in a header menu would also reach what is under it, beside the chat)
    readonly property bool menuOpen: overflow.open || speed.panelOpen || resChip.open || timersChip.open
    property real sideInset: 0 // what stands beside the chat, under its header
    readonly property real headerHeight: header.height
    property bool sidebarOpen: true // (hidden: a button at the top corner brings it back)
    property string openTab: "" // the dock view showing ("" none)
    // the message box (Composer.qml): its text field, its lists and its state
    property alias composer: composerBox.input
    readonly property bool skillListOpen: composerBox.listOpen // Esc closes it, nothing else
    property alias mentions: composerBox.tokens // the composer's @model tokens
    readonly property bool mentionListOpen: composerBox.mentionListOpen
    readonly property bool artifactListOpen: composerBox.artifactListOpen
    property alias colorPicker: composerBox.colorPicker
    readonly property var mentionPicker: composerBox.mentionPicker
    readonly property var artifactPicker: composerBox.artifactPicker
    property alias sendQueued: composerBox.sendQueued // (a send waits for its files)
    readonly property bool goneMention: composerBox.goneMention // (a mentioned model is gone: it can't go)
    function pickColor(color, from, to, spaced) { composerBox.pickColor(color, from, to, spaced) }
    readonly property var t: backend.thread
    readonly property bool isHelper: (t.parent_id || "") !== ""
    // the project's main chat (the lean coordinator: no checkout, no branch); another top-level
    // chat, made through the API, is neither main nor a helper
    readonly property bool isMain: (backend.thread, !isHelper && (t.id || "") !== "" && t.id === backend.mainChat(t.project_id || ""))
    readonly property bool isLean: !isHelper && t.kind === "orchestrator" // a coordinator (core leanChat): no checkout
    readonly property bool working: t.status === "running" || t.status === "starting"
    // a consult agent (@model in a chat: core/consult.go): it works for the chat that asked it,
    // in that chat's container; ended, its chat is a read-only record
    readonly property bool isConsult: (t.consult || "") !== ""
    readonly property bool consultEnded: t.consult === "ended"
    // an agent that can be marked done: not a consult agent, not working, not done already
    readonly property bool canMarkDone: isHelper && !isConsult && !working && !(t.done_by || "")
    // the chat's Resources list (the Overview's rows): under the chip, or under ••• when it has none
    // (after the chat has opened: opening one closes the lists)
    function openTimers() { Qt.callLater(() => timersChip.visible ? timersChip.openList() : overflow.openTimers()) }
    function openResources() { Qt.callLater(() => resChip.visible ? resChip.openList() : overflow.openResources()) }
    function endConsult(id) {
        backend.request("POST", "/threads/" + id + "/end-consult", null, (e) => { if (e) backend.toast(e) })
    }

    // Marking a helper done archives it and frees its container and files. Uncommitted work
    // would be lost, so the server refuses and lists it; the user can then discard it.
    property var doneBlock: null // {id, title, uncommitted: [{repo, files}]}
    property string doneErr: ""
    function markDone(id, title, discard) {
        doneErr = ""
        backend.request("POST", "/threads/" + id + "/done" + (discard ? "?discard=1" : ""), null, (e, r) => {
            if (!e) { pane.doneBlock = null; return }
            if (r && r.uncommitted) pane.doneBlock = { id: id, title: title, uncommitted: r.uncommitted }
            else pane.doneErr = e
        })
    }
    Connections { target: backend; function onThreadSelected() { pane.doneBlock = null; pane.doneErr = "" } }
    Connections { target: backend; function onThreadSelected() { composerBox.resetGrants(); composerBox.colorPicker.close(); pane.swapDraft() } } // (the colour picker is its chat's message's)

    // Each chat keeps the message being written in it, with its @model tokens (as its files
    // are kept by AttachmentStrip): leaving a chat keeps its draft, coming back brings it back.
    property var drafts: ({}) // chat id -> {text, mentions}
    property string draftChat: ""
    function swapDraft() {
        if (backend.threadId === draftChat) return
        const input = composerBox.input, tokens = composerBox.tokens
        if (draftChat !== "" && backend.knowsThread(draftChat)) { // (a chat just deleted keeps nothing)
            // (a copy: what the property gives reads the tokens as they are when used)
            if (input.text.trim() !== "") drafts[draftChat] = { text: input.text, mentions: tokens.mentions.map(m => ({ model_id: m.model_id, text: m.text, start: m.start })) }
            else delete drafts[draftChat]
        }
        draftChat = backend.threadId
        const d = drafts[draftChat]
        tokens.clear() // (the last chat's tokens don't come along)
        input.text = d ? d.text : ""
        if (d) tokens.mentions = d.mentions
        input.cursorPosition = input.length
        pane.resetLists()
    }
    // A text for the message being written (Operator's draft link): after what is there, never
    // sent from here. While a send waits for its files, it goes in once that has gone (in its
    // chat: another chat opened meanwhile keeps it in that chat's draft).
    property string heldDraft: ""
    property string heldFor: ""
    function putDraft(text) {
        if (composerBox.sendQueued) {
            heldDraft = heldDraft === "" ? text : heldDraft + "\n\n" + text
            heldFor = backend.threadId
            return
        }
        const input = composerBox.input
        input.text = input.text.trim() === "" ? text : input.text.replace(/\s+$/, "") + "\n\n" + text
        input.cursorPosition = input.length
        pane.resetLists()
        input.forceActiveFocus()
    }
    Connections {
        target: composerBox
        function onSendQueuedChanged() {
            if (composerBox.sendQueued || pane.heldDraft === "")
                return
            const t = pane.heldDraft, chat = pane.heldFor
            pane.heldDraft = ""
            pane.heldFor = ""
            if (chat === backend.threadId) {
                pane.putDraft(t)
            } else if (backend.knowsThread(chat)) {
                const d = pane.drafts[chat]
                pane.drafts[chat] = { text: d && d.text.trim() !== "" ? d.text + "\n\n" + t : t, mentions: d ? d.mentions : [] }
            }
        }
    }
    // a text put in by the app ("@word", "#word" in it) doesn't open their lists
    function resetLists() {
        if (composerBox.mentionPicker) composerBox.mentionPicker.reset()
        if (composerBox.artifactPicker) composerBox.artifactPicker.reset()
    }
    // deleted chats' drafts go with them
    Connections {
        target: backend
        function onThreadsChanged() {
            for (const id of Object.keys(pane.drafts))
                if (!backend.knowsThread(id)) delete pane.drafts[id]
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: backend.threadId !== ""

        // ---- header ----
        Item {
            id: header
            objectName: "chatHeader"
            Layout.fillWidth: true
            implicitHeight: 48
            // One slim row: title · compact status · speed · the views · settings · •••. The title
            // gives way; at the tight form the timers chip leaves for the ••• menu.
            readonly property real room: width - (pane.sidebarOpen ? 24 : 52) - 16
            readonly property bool hasTimers: (backend.timers, backend.timers.length) > 0
            FontMetrics { id: chipFm; font.pixelSize: Ui.fontSmall }
            // a chip's width with its whole text (Chip's own making): the measuring below stays
            // level-independent, so a level-dependent width can't feed the level back (a loop)
            function chipFullW(text) { return 14 + 12 + 4 + Math.ceil(chipFm.advanceWidth(text)) }
            // stable: the status pill at its narrowest word and the speed readout at three figures,
            // whatever they show (the form's measure: a state word or a speed changing never
            // flips the form; a wider word than measured takes its pixels from the title); else
            // at their widths now (the title's room, which takes every pixel there is)
            function titleRoom(stable) {
                let w = (stable ? statusPill.compactNarrowest : statusPill.implicitWidth) + dock.implicitWidth + overflow.implicitWidth
                let n = 4 // (those three and the title: the gaps between them)
                const take = (on, width) => { if (on) { w += width; ++n } }
                take(!pane.isMain, crumbRow.fullWidth)
                take(pane.isConsult, parentCrumbRow.fullWidth)
                take(hasGauge && (stable || !cramped), stable ? speed.compactWidest : speed.implicitWidth) // (hidden: no room, no gap)
                take(autoChip.visible, chipFullW(autoChip.fullText))
                take(untestedChip.visible, chipFullW(untestedChip.fullText))
                take(consultChip.visible, chipFullW(consultChip.fullText))
                take(resChip.visible, resChip.widestWidth) // (at its widest for this chat: a state change never flips the form)
                take(hasTimers, timersChip.implicitWidth) // (counted while they exist: at the tight form the chip leaves for •••)
                take(stopBtn.visible, stopBtn.implicitWidth)
                take(gearBtn.visible, gearBtn.implicitWidth)
                take(true, tabs.visible ? tabs.width : 0) // (the spacer takes the slack, and its gaps too)
                return room - w - 12 * (n - 1)
            }
            // the title's room in this form: at level 1 the timers chip and the icon-only chips
            // free width, and the title takes what they freed
            function titleRoomAtLevel() {
                return titleRoom(false) + (level === 1 ? tightFrees(parentCrumbRow.Layout.preferredWidth) : 0)
            }
            function tightFrees(parentCrumb) {
                return (hasTimers ? timersChip.implicitWidth + 12 : 0)
                    + (autoChip.visible ? chipFm.advanceWidth(autoChip.fullText) : 0)
                    + (untestedChip.visible ? chipFm.advanceWidth(untestedChip.fullText) : 0)
                    + (consultChip.visible ? chipFm.advanceWidth(consultChip.fullText) : 0)
                    + (pane.isConsult ? crumbRow.fullWidth + 12 + parentCrumbRow.fullWidth - parentCrumb : 0)
                    + (resChip.visible ? resChip.widestWidth - resChip.implicitWidth : 0)
            }
            // 0: everything in the bar; 1: tight — those leave for •••, the contextual chips keep their icons
            readonly property real levelRoom: titleRoom(true) // (what the form is chosen by)
            readonly property int level: levelRoom >= 48 ? 0 : 1
            // tight and still short: the speed leaves too (40: the state's widest word over its narrowest)
            readonly property bool hasGauge: backend.stats.limit !== undefined || (pane.t.created || 0) > 0
            readonly property bool cramped: level === 1 && levelRoom + tightFrees(20) < 48 + 40
            // the tabs beside so little: the views and the settings are in the ••• menu alone
            readonly property bool squeezed: tabs.visible && width < 600
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: pane.sidebarOpen ? 24 : 52 // (room for the sidebar's button)
                anchors.rightMargin: 16
                spacing: 12
                Row { // the way back to the project's main chat
                    id: crumbRow
                    readonly property real fullWidth: Math.min(crumbText.implicitWidth, 120) + 20
                    visible: !pane.isMain && !(pane.isConsult && header.level === 1) // (tight: the asking chat's crumb stays)
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 4
                    Text {
                        id: crumbText
                        textFormat: Text.PlainText
                        anchors.verticalCenter: parent.verticalCenter
                        text: backend.project.name || ""
                        color: crumbHover.hovered ? Ui.accentInk : Ui.muted
                        font.pixelSize: Ui.fontLarge
                        width: Math.min(implicitWidth, 120)
                        elide: Text.ElideRight
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                    }
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevron-right"; size: 16; color: crumbHover.hovered ? Ui.accentInk : Ui.muted }
                    HoverHandler { id: crumbHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: backend.openMain() }
                }
                Row { // a consult agent: the way back to the chat that asked it
                    id: parentCrumbRow
                    readonly property real fullWidth: Math.min(parentCrumbText.implicitWidth, 120) + 20
                    visible: pane.isConsult
                    Layout.alignment: Qt.AlignVCenter
                    // tight: shorter, and it gives way down to its chevron, so ••• stays in the bar
                    Layout.preferredWidth: header.level === 0 ? fullWidth : Math.min(fullWidth, 84)
                    Layout.minimumWidth: header.level === 0 ? fullWidth : 20
                    Layout.maximumWidth: Layout.preferredWidth
                    Layout.fillWidth: true
                    spacing: 4
                    Text {
                        id: parentCrumbText
                        textFormat: Text.PlainText
                        anchors.verticalCenter: parent.verticalCenter
                        text: (backend.helperRev, backend.helper(pane.t.parent_id || "").title) || qsTr("The chat that asked it")
                        color: parentCrumbHover.hovered ? Ui.accentInk : Ui.muted
                        font.pixelSize: Ui.fontLarge
                        elide: Text.ElideRight
                        width: Math.max(0, parentCrumbRow.width - 20)
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                    }
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevron-right"; size: 16; color: parentCrumbHover.hovered ? Ui.accentInk : Ui.muted }
                    HoverHandler { id: parentCrumbHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: backend.selectThread(pane.t.parent_id) }
                }
                Text { // the chat's title: it gives way first (eliding, never hiding)
                    id: titleText
                    Layout.alignment: Qt.AlignVCenter
                    // the row's room for it, never past its text, never below the stub
                    Layout.preferredWidth: Math.max(48, Math.min(implicitWidth, header.titleRoomAtLevel()))
                    Layout.minimumWidth: 48
                    Layout.maximumWidth: implicitWidth
                    textFormat: Text.PlainText
                    text: pane.isHelper ? (pane.t.title || Ui.roleName(pane.t.role)) : pane.isMain ? (backend.project.name || "") : (pane.t.title || backend.project.name || "")
                    color: Ui.strong
                    font.pixelSize: Ui.fontLarge
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    HoverHandler { id: titleHover } // (elided: the whole title on hover)
                    Tip.shown: titleHover.hovered && titleText.truncated
                    Tip.text: titleText.text
                }
                StatusPill {
                    id: statusPill
                    objectName: "statusPill"
                    visible: !(header.squeezed && stopBtn.visible) // (Stop says it)
                    Layout.alignment: Qt.AlignVCenter
                    compact: true
                    status: pane.t.status || "idle"
                    // (re-read when the chat, the chat list or the inbox changes)
                    agentState: (backend.thread, backend.threads, backend.inbox, backend.helper(backend.threadId).state || "")
                    activity: backend.activity
                    activityWords: backend.activityWords()
                    start: pane.t.start || null
                }
                ContextGauge {
                    id: speed
                    objectName: "chatSpeed"
                    visible: header.hasGauge && !header.cramped
                    Layout.alignment: Qt.AlignVCenter
                    compact: true
                    stats: backend.stats
                    created: pane.t.created || 0
                    usage: backend.chatUsage
                    onPanelOpenChanged: backend.watchChatUsage(panelOpen)
                }
                Chip { // started by an automation: opens it (an icon alone when the row is tight)
                    id: autoChip
                    Layout.alignment: Qt.AlignVCenter
                    readonly property var auto: (backend.automations, backend.automation(pane.t.automation || ""))
                    readonly property string fullText: auto.name || qsTr("Automation")
                    visible: (pane.t.automation || "") !== ""
                    ariaName: fullText // (icon-only at the tight form: the reader keeps the name)
                    icon: "calendar-clock"
                    text: header.level === 0 ? fullText : ""
                    tint: Ui.accentInk
                    clickable: !!auto.id
                    tip: auto.id ? qsTr("Open the automation that started this") : qsTr("Its automation was deleted")
                    onClicked: backend.openAutomation(auto.id)
                }
                Item { // the slack: the right cluster stays at the header's end, the tabs in its middle while there is room
                    id: slack
                    Layout.fillWidth: true
                    Layout.minimumWidth: tabs.visible ? tabs.width : 0
                    implicitHeight: tabs.height
                    ProjectTabs {
                        id: tabs
                        visible: pane.isLean && backend.workSupported
                        x: Math.max(0, Math.min(slack.width - width, (header.width - width) / 2 - slack.x - slack.parent.x))
                        current: "chat"
                        onPicked: pane.showWork()
                    }
                }
                Chip { // the chat's model isn't tested yet: no images until it is
                    id: untestedChip
                    objectName: "chatUntestedChip"
                    Layout.alignment: Qt.AlignVCenter
                    readonly property var info: (backend.models, backend.modelInfo(pane.t.model_id || ""))
                    property string askedFor: "" // the model a click is testing (until the models event says so)
                    visible: info.untested === true
                    readonly property bool testing: info.testing === true || (askedFor !== "" && askedFor === pane.t.model_id)
                    readonly property string fullText: testing ? qsTr("testing model") : qsTr("model untested")
                    ariaName: fullText // (icon-only at the tight form: the reader keeps the name)
                    icon: testing ? "loader" : "circle-alert"
                    text: header.level === 0 ? fullText : ""
                    tint: Ui.warn
                    clickable: !testing
                    tip: testing ? qsTr("Testing what this model can do")
                                 : qsTr("No images until it's tested. Click to test.")
                    onClicked: {
                        const id = pane.t.model_id
                        askedFor = id
                        backend.request("POST", "/models/test", { id: id }, (e) => { if (untestedChip.askedFor === id) untestedChip.askedFor = ""; if (e) backend.toast(e); backend.refresh() })
                    }
                }
                Chip { // what this chat is: a consult agent, and on which model
                    id: consultChip
                    Layout.alignment: Qt.AlignVCenter
                    visible: pane.isConsult
                    objectName: "consultChip"
                    readonly property string what: Ui.stageName(pane.t.role) || qsTr("Consult agent")
                    readonly property string fullText: pane.consultEnded ? qsTr("%1 · ended").arg(what) : what
                    ariaName: fullText // (icon-only at the tight form: the reader keeps the name)
                    text: header.level === 0 ? fullText : ""
                    icon: pane.consultEnded ? "lock" : "messages-square"
                    tint: pane.consultEnded ? Ui.muted : Ui.agent
                    tip: pane.consultEnded ? qsTr("It ended: this chat is a read-only record")
                       : Ui.stageName(pane.t.role) ? qsTr("Works for the chat that started it and reports back to it")
                                           : qsTr("Works for another chat and reports back to it")
                }
                ResourceChip { // what runs beside the chat (its Docker…; a coordinator: its agents'), the list with Stop
                    id: resChip
                    Layout.alignment: Qt.AlignVCenter
                    tree: pane.isLean
                    tight: header.level === 1 // (icons only: it never leaves the bar while something runs)
                }
                TimersChip { // the chat's timers: when the next fires, the list with Cancel
                    id: timersChip
                    Layout.alignment: Qt.AlignVCenter
                    visible: header.hasTimers && header.level === 0 // (at a tight form: •••'s Timers row)
                }
                ChatDock { // the views, each with its state; one opens large over the window
                    id: dock
                    Layout.alignment: Qt.AlignVCenter
                    visible: !header.squeezed
                    lean: pane.isLean
                    openTab: pane.openTab
                    onInspect: (tab) => pane.inspect(tab)
                }
                IconButton {
                    id: stopBtn
                    icon: "square"
                    tint: Ui.bad
                    tip: pane.isConsult ? qsTr("End this consult agent") : pane.isHelper ? qsTr("Stop this agent") : qsTr("Stop this chat and its agents")
                    visible: pane.working && !pane.consultEnded
                    Layout.alignment: Qt.AlignVCenter
                    onClicked: backend.stop(!pane.isHelper)
                }
                IconButton {
                    id: gearBtn
                    objectName: "chatProjectSettings"
                    icon: "settings"
                    tip: qsTr("Project settings")
                    visible: !pane.isHelper && !header.squeezed
                    Layout.alignment: Qt.AlignVCenter
                    onClicked: pane.editProject()
                }
                OverflowMenu {
                    id: overflow
                    Layout.alignment: Qt.AlignVCenter
                    // what the chat is, from the pane; the views' state, from the dock's pills
                    helper: pane.isHelper
                    lean: pane.isLean
                    consult: pane.isConsult
                    consultEnded: pane.consultEnded
                    working: pane.working
                    canMarkDone: pane.canMarkDone
                    pullCount: dock.opens.length
                    pullTrouble: dock.pullTrouble
                    pullTroubleTint: dock.pullTroubleTint
                    artifactCount: dock.artifactCount
                    toolsServers: dock.toolsServers
                    toolsOffline: dock.toolsOffline
                    toolTrouble: dock.toolTrouble
                    toolTroubleTint: dock.toolTroubleTint
                    timersInBar: header.level === 0
                    resourcesTree: pane.isLean
                    onInspectView: (tab) => pane.inspect(tab)
                    onEditProject: pane.editProject()
                    onStopChat: backend.stop(!pane.isHelper)
                    onMarkChatDone: pane.markDone(pane.t.id, pane.t.title || pane.t.role, false)
                    onEndChatConsult: pane.endConsult(pane.t.id)
                    onAskOperator: backend.askOperatorAbout(pane.t.id)
                    contextUse: header.cramped && speed.hasContext ? speed.readout : ""
                    newWork: tabs.visible && (backend.work.cards || []).some(c => c.new)
                    onMarkAllSeen: backend.markWorkSeen(backend.work.cards.filter(c => c.new).map(c => ({ id: c.id, through: c.through })))
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line; opacity: pane.sideInset > 0 ? 1 : list.contentY > -list.topMargin + 4 ? 1 : 0; Behavior on opacity { NumberAnimation { duration: Ui.normal } } }
        }

        // ---- uncommitted work stops "done" ----
        Rectangle {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20 + pane.sideInset
            Layout.topMargin: 10
            visible: pane.doneBlock !== null || pane.doneErr !== ""
            implicitHeight: visible ? dcol.implicitHeight + 24 : 0
            radius: Ui.cardCorner
            color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.08)
            border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.5)
            ColumnLayout {
                id: dcol
                x: 14; y: 12
                width: parent.width - 28
                spacing: 8
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: pane.doneBlock ? qsTr("%1 has work that isn't committed. Marking it done deletes its workspace, so this would be lost:").arg(pane.doneBlock.title)
                                         : pane.doneErr
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                }
                Repeater {
                    model: pane.doneBlock ? pane.doneBlock.uncommitted : []
                    delegate: Text {
                        required property var modelData
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAnywhere
                        maximumLineCount: 4
                        elide: Text.ElideRight
                        // (a helper's own helpers are marked done with it: say whose work it is)
                        text: (modelData.chat && modelData.chat !== pane.doneBlock.id ? (backend.helper(modelData.chat).title || modelData.chat) + " · " : "")
                              + modelData.repo + ":  " + (modelData.files || []).join("  ")
                        color: Ui.text
                        font.pixelSize: Ui.fontSmall
                        font.family: Ui.mono
                    }
                }
                RowLayout {
                    spacing: 8
                    visible: pane.doneBlock !== null
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: qsTr("Ask the agent to commit it, or discard it.")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                    PrimaryButton { text: qsTr("Keep it"); quiet: true; onClicked: pane.doneBlock = null }
                    ConfirmButton {
                        text: qsTr("Discard and mark done")
                        confirmText: qsTr("Discard for good?")
                        onConfirmed: pane.markDone(pane.doneBlock.id, pane.doneBlock.title, true)
                    }
                }
                PrimaryButton { visible: pane.doneBlock === null; text: qsTr("Dismiss"); quiet: true; onClicked: pane.doneErr = "" }
            }
        }

        // ---- transcript ----
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.rightMargin: pane.sideInset
            Layout.fillHeight: true
            clip: true
            model: backend.chat
            spacing: 6
            topMargin: 12
            bottomMargin: 12
            boundsBehavior: Flickable.StopAtBounds
            flickDeceleration: 2600
            maximumFlickVelocity: 5000
            cacheBuffer: 1600
            ScrollBar.vertical: ScrollBar { id: vbar; policy: ScrollBar.AsNeeded }
            // Mouse-wheel notches scroll at once (TranscriptWheel). Scrolling up: leave the
            // end-pin BEFORE the write and flag the write as the user's step. A direct write never
            // sets `moving`, so onContentYChanged would not read it as the user without wheelStep;
            // and writing contentY realizes rows, which changes contentHeight and fires
            // onContentHeightChanged -> stickToEnd() mid-write, whose !atEnd guard only holds
            // because the pin is cleared first. Coming back down re-pins through atBottom().
            TranscriptWheel {
                view: list
                onStepping: (up) => {
                    if (!up)
                        return
                    list.atEnd = false
                    list.latestPinned = false
                    list.wheelStep = true
                }
                onStepped: list.wheelStep = false
            }
            // Stick to the bottom while the user is there; leave them alone when they
            // scroll up (by wheel, drag, flick or the scrollbar).
            property bool atEnd: true
            // Once the user deliberately reaches the bottom (via the pill or by scrolling
            // there), never show the pill again on later scrolling.
            property bool latestPinned: false
            // Set by the wheel handler around its own contentY write: a direct write never sets
            // `moving`, so without the flag onContentYChanged could not tell the user's step from
            // the view moving by itself — and a step smaller than atBottom()'s margin would fall
            // into its re-pin branch instead of leaving the end.
            property bool wheelStep: false
            // Only the user scrolling up leaves the end (a wheel or touchpad, a drag, a flick, the
            // scrollbar). The view also moves by itself: it springs back into bounds when it grows
            // (the composer shrinking after a send), and rows arriving meanwhile don't count as
            // the user scrolling away (the "Latest" pill would show instead of the view following).
            property real lastY: 0
            function atBottom() { return contentY + height >= contentHeight + originY - 40 }
            onContentYChanged: {
                const up = contentY < lastY
                const springing = lastY + height > contentHeight + originY + bottomMargin + 1 // (it was past the end)
                lastY = contentY
                // The user's own step up comes first, however small: a touchpad scrolls in
                // pixels, less in one step than atBottom()'s margin, so asking "still near the
                // bottom?" first would swallow every step and stickToEnd would undo it — the
                // chat couldn't be scrolled up by touchpad at all. The wheel handler's writes
                // carry no `moving` (a direct write isn't a flick), so it flags them with
                // wheelStep; the view moving by itself isn't the user — springing back into
                // bounds sets neither.
                if (up && !springing && (moving || vbar.pressed || wheelStep)) {
                    atEnd = false
                    latestPinned = false
                } else if (atBottom()) {
                    atEnd = true
                    latestPinned = true
                }
                olderNear()
            }
            onMovementEnded: {
                if (atBottom()) { atEnd = true; latestPinned = true }
                else if (atEnd) Qt.callLater(stickToEnd) // (what came while it moved is below)
            }
            // (not while the user holds or flings it; it springing back doesn't wait)
            readonly property bool held: dragging || flicking || vbar.pressed
            property bool sticking: false // (positionViewAtEnd lays out, which can grow it again)
            function stickToEnd() {
                if (!atEnd || held || sticking)
                    return
                sticking = true
                positionViewAtEnd()
                sticking = false
            }
            // At once, so no frame shows the gap (a row growing as its text wraps, the working
            // dots coming in), and again on the next pass for the heights that follow it:
            // callLater coalesces calls of the same function (a new arrow each time would not).
            onContentHeightChanged: { stickToEnd(); Qt.callLater(stickToEnd) }
            onCountChanged: { stickToEnd(); Qt.callLater(stickToEnd) }
            // the view itself changes size (the composer grows or shrinks as it's written in and
            // sent, a banner comes or goes): the end stays in sight
            onHeightChanged: if (atEnd && !held) positionViewAtEnd() // (at once: it animates, frame by frame)
            // A whole chat at once (opened, or from its copy) is laid out from its top: it's
            // shown once it sits at its end, so its top never flashes by first.
            property bool settling: false
            opacity: settling ? 0 : 1
            function settle() { positionViewAtEnd(); settling = false; olderNear() }
            function arrived() { atEnd = true; latestPinned = false; settling = true; Qt.callLater(list.settle) }
            // A chat opens at its end; within a screen of the top (as a view of no rows yet is), the
            // page before it is read.
            function olderNear() {
                if (backend.historyOlder && !backend.historyOlderLoading && !settling && place === null
                        && contentY - originY < height)
                    backend.loadOlderHistory()
            }
            // That page joins above (the model is built again): the rows in sight stay where they
            // were. They're found again by the event that made them; the first of them that's
            // still a row of its own (a run of steps cut by the page's edge isn't) decides.
            property var place: null
            function keepPlace() {
                const rows = []
                let i = indexAt(width / 2, contentY + 8)
                if (i < 0)
                    i = indexAt(width / 2, contentY + 24) // (between two rows)
                for (; i >= 0 && i < count && rows.length < 8; ++i) {
                    const it = itemAtIndex(i)
                    if (!it || it.y > contentY + height)
                        break
                    rows.push({ origin: backend.chat.originAt(i), dy: it.y - contentY, fromEnd: count - i })
                }
                place = { end: atEnd, rows: rows }
            }
            // (the view empties and fills again before this: what it made of atEnd meanwhile isn't the user's)
            function restorePlace() {
                const rows = place.rows
                atEnd = place.end
                place = null
                if (atEnd || rows.length === 0) {
                    positionViewAtEnd()
                    Qt.callLater(list.olderNear) // (a page of no rows, or too few to fill the view)
                    return
                }
                let row = -1, dy = rows[0].dy
                for (const r of rows) {
                    row = backend.chat.rowOf(r.origin)
                    if (row >= 0) {
                        dy = r.dy
                        break
                    }
                }
                if (row < 0)
                    row = Math.max(0, count - rows[0].fromEnd)
                positionViewAtIndex(row, ListView.Beginning)
                const it = itemAtIndex(row)
                if (it)
                    contentY = it.y - dy
                Qt.callLater(list.olderNear) // (still near the top: the page before that)
            }
            Connections {
                target: backend
                function onThreadSelected() { list.place = null; list.arrived() }
                function onHistoryExtending() { list.keepPlace() }
            }
            Connections {
                target: backend.chat
                function onModelReset() {
                    if (list.place === null)
                        list.arrived()
                }
                // (the model says its count after every reset, once it's through, the view's part of it too)
                function onCountChanged() {
                    if (list.place !== null)
                        list.restorePlace()
                }
            }
            // older history on its way: dots where it will show
            header: Item {
                width: list.width
                height: backend.historyOlder ? 40 : 0
                PulseDots {
                    anchors.centerIn: parent
                    visible: backend.historyOlderLoading
                    running: visible
                    color: Ui.muted
                }
            }
            // a live message's entrance (MessageDelegate), made for it alone and gone after
            Component {
                id: entranceAnim
                ParallelAnimation {
                    id: rise
                    property Item row
                    property Item lift
                    NumberAnimation { target: rise.row; property: "opacity"; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
                    NumberAnimation { target: rise.lift; property: "y"; to: 0; duration: Ui.slow; easing.type: Easing.OutCubic }
                    onFinished: rise.destroy()
                }
            }
            delegate: MessageDelegate {
                columnWidth: 760
                entrance: entranceAnim
                working: pane.working
                onOpenThread: (id) => backend.selectThread(id)
                onMarkDone: (id, title) => pane.markDone(id, title, false)
                onEndConsult: (id) => pane.endConsult(id)
                onOpenImage: (items, index) => pane.openImage(items, index)
                onOpenDocument: (doc) => pane.openDocument(doc)
                onSaveImage: (item) => pane.saveImage(item)
            }
            footer: Column {
                width: list.width
                ResourceCard { // the chat's Docker getting ready the first time on its machine, step by step
                    id: resCard
                    width: parent.width
                    columnWidth: 760
                    animated: !list.settling
                }
                BrowserCantCard { // the project's browser is on, and this chat's machine can't run one
                    width: parent.width
                    columnWidth: 760
                    lean: pane.isLean || pane.isConsult
                }
                WorkingIndicator { // until the agent's first step shows in its own row
                    id: footerDots
                    width: parent.width
                    columnWidth: 760
                    // (not while the chat's history loads: its last step may be running, and the dots
                    // would show, then fold away as it arrives; nor while the start shows its steps)
                    active: pane.working && !backend.chat.tailWorking && !backend.historyLoading && !startSteps.shown
                    text: pane.t.status === "starting" ? Ui.startLabel(pane.t.start) : ""
                    animated: !list.settling // opening a chat: as it is, at once
                }
                StartProgress { // a start that takes a while, step by step
                    id: startSteps
                    width: parent.width
                    columnWidth: 760
                    start: pane.t.start || null
                    starting: pane.t.status === "starting" && !backend.historyLoading
                    animated: !list.settling
                }
            }

            // jump-to-latest pill
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: (list.atEnd || list.latestPinned) ? -40 : 14
                opacity: (list.atEnd || list.latestPinned) ? 0 : 1
                width: jl.implicitWidth + 26; height: 30
                radius: height / 2
                color: Ui.raised
                border.color: Ui.line
                Behavior on anchors.bottomMargin { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                Row {
                    id: jl
                    anchors.centerIn: parent
                    spacing: 6
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "arrow-down"; size: 14; color: Ui.strong }
                    Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Latest"); color: Ui.strong; font.pixelSize: Ui.fontSmall }
                }
                TapHandler { onTapped: { list.atEnd = true; list.latestPinned = true; list.positionViewAtEnd() } }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }

            // a chat whose history takes a moment: its shape, breathing (none for a quick load:
            // it shows only after 150 ms, then fades in and out)
            TranscriptSkeleton {
                id: skeleton
                objectName: "transcriptSkeleton"
                parent: list
                anchors.fill: parent
                columnWidth: 760
                property bool late: false
                Timer {
                    interval: 150
                    running: backend.historyLoading
                    onTriggered: skeleton.late = true
                }
                Connections {
                    target: backend
                    function onHistoryLoadingChanged() { if (!backend.historyLoading) skeleton.late = false }
                }
                opacity: late && backend.historyLoading ? 1 : 0
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
            }

            // empty chat: a calm welcome with ways to start
            Column {
                objectName: "chatWelcome"
                anchors.centerIn: parent
                width: Math.min(560, parent.width - 48)
                spacing: 14
                // (not while it loads, nor while what's read of it so far makes no rows)
                visible: list.count === 0 && !pane.working && !backend.historyLoading && !backend.historyOlder
                opacity: visible ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Ui.slow } }
                AppIcon { // the coordinator's chat is Switchboard's own
                    visible: pane.isLean
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 52
                }
                Rectangle {
                    visible: !pane.isLean
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 52; height: 52; radius: Ui.cardCorner
                    gradient: Gradient {
                        GradientStop { position: 0; color: Qt.lighter(Ui.accent, 1.2) }
                        GradientStop { position: 1; color: Ui.accent }
                    }
                    Icon { anchors.centerIn: parent; name: pane.isHelper ? "bot" : "message-square"; size: 26; color: Ui.accentText }
                }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: pane.isHelper ? Ui.agentLabel(pane.t.role) : pane.isMain ? (backend.project.name || "") : (pane.t.title || backend.project.name || "")
                    color: Ui.strong
                    font.pixelSize: Ui.fontHead
                    font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: pane.isHelper
                          ? qsTr("An agent started by the project's coordinator. It works in its own container on branch %1 and reports back when done; you can message it here.").arg(pane.t.branch || "sb/…")
                          : pane.isLean
                          ? (pane.isMain ? qsTr("Your project's coordinator.") : qsTr("Another coordinator in this project, outside the main chat's team."))
                            + " " + qsTr("It plans and delegates: agents do the work in parallel, each in its own container on its own branch, starting from the project base sb/main. It keeps project memory.")
                          : qsTr("A chat of its own in this project, outside the coordinator's team. It works in its own container on branch %1.").arg(pane.t.branch || "sb/…")
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                    lineHeight: 1.2
                }
                Flow {
                    width: parent.width
                    spacing: 8
                    visible: !pane.isHelper
                    Repeater {
                        model: [
                            qsTr("Explain how this codebase is organised"),
                            qsTr("Find and fix failing tests"),
                            qsTr("Plan a new feature as a plan artifact"),
                            qsTr("Review recent changes for bugs")
                        ]
                        delegate: Rectangle {
                            required property string modelData
                            width: sugg.implicitWidth + 26
                            height: 34
                            radius: height / 2
                            color: sHover.hovered ? Ui.selection : Ui.surface
                            border.color: sHover.hovered ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5) : Ui.line
                            scale: sTap.pressed ? 0.97 : 1
                            Behavior on color { ColorAnimation { duration: Ui.fast } }
                            Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                            Behavior on scale { NumberAnimation { duration: Ui.fast } }
                            Text { textFormat: Text.PlainText; id: sugg; anchors.centerIn: parent; text: modelData; color: Ui.text; font.pixelSize: Ui.fontBody }
                            HoverHandler { id: sHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { id: sTap; onTapped: { pane.composer.text = modelData; pane.composer.forceActiveFocus(); pane.composer.cursorPosition = pane.composer.length } }
                        }
                    }
                }
            }
        }

        // ---- an ended consult agent's chat: read only ----
        Item {
            Layout.fillWidth: true
            Layout.rightMargin: pane.sideInset
            visible: pane.consultEnded
            implicitHeight: endedRow.implicitHeight + 36
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 8
                width: Math.min(800, parent.width - 40)
                height: endedRow.implicitHeight + 20
                radius: Ui.windowCorner
                color: Ui.surface
                border.color: Ui.line
                RowLayout {
                    id: endedRow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 10
                    Icon { name: "lock"; size: 16; color: Ui.muted }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: qsTr("This consult agent has ended: its chat is a read-only record. Its report and changes are with the chat that asked it.")
                        color: Ui.muted
                        font.pixelSize: Ui.fontBody
                        wrapMode: Text.Wrap
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Open that chat")
                        color: backHover.hovered ? Ui.accentInk : Ui.text
                        font.pixelSize: Ui.fontBody
                        HoverHandler { id: backHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: backend.selectThread(pane.t.parent_id) }
                    }
                }
            }
        }

        // ---- the plan's ribbon (its stepper opens over the transcript) ----
        TodoPanel {
            id: plan
            objectName: "chatPlan"
            Layout.fillWidth: true
            Layout.rightMargin: pane.sideInset
            Layout.preferredHeight: implicitHeight
            z: 2
            maxHeight: Math.max(160, list.height - 40)
        }

        // ---- composer ----
        Composer {
            id: composerBox
            Layout.fillWidth: true
            Layout.rightMargin: pane.sideInset
            visible: !pane.consultEnded
            overlay: pane
            working: pane.working
            closed: pane.consultEnded
            coordinator: pane.isLean
            modelChip: true
            onPickModel: pane.pickModel()
            modelPickerOpen: pane.modelPickerOpen
            chatId: backend.threadId // each chat keeps its own files
            placeholder: pane.working ? qsTr("Queued until the agent's current step ends")
                                      : pane.isConsult ? qsTr("Message this consult agent")
                                      : pane.isHelper ? qsTr("Message this agent") : qsTr("What should we work on?")
            onOpenImage: (items, index) => pane.openImage(items, index)
            onStopRequested: backend.stop(true)
            onSubmitted: (text, push, pr, attachments, mentions, now) => {
                backend.sendMessage(text, push, pr, attachments, mentions, now)
                list.atEnd = true; list.latestPinned = true
            }
        }
    }

    Connections {
        target: backend
        function onThreadSelected() { composerBox.sendQueued = false } // a waiting send stays with its chat
        // A failed send gives the text, its mentions and files back instead of losing them.
        // Into the chat it was sent to: when that isn't the open one any more, its draft (when it
        // has none) and its files; never into another chat.
        function onMessageFailed(text, error, attachments, mentions, chat) {
            const files = attachments && attachments.length > 0
            if (chat && chat !== backend.threadId) {
                if (!pane.drafts[chat] && backend.knowsThread(chat)) pane.drafts[chat] = { text: text, mentions: mentions || [] }
                if (files && composerBox.strip.countFor(chat) === 0) composerBox.strip.restoreTo(attachments, chat)
                return
            }
            const input = composerBox.input
            if (input.text.trim() === "") {
                input.text = text
                composerBox.tokens.mentions = mentions || []
                input.cursorPosition = input.length
                pane.resetLists()
            }
            if (files && composerBox.strip.count === 0) composerBox.strip.restore(attachments)
        }
    }

    // Files dragged over the chat attach to the message being written.
    DropOverlay {
        anchors.fill: parent
        anchors.rightMargin: pane.sideInset
        z: 50
        visible: backend.threadId !== "" && !pane.consultEnded
        onDropped: (urls) => composerBox.addFiles(urls)
    }

    // ---- opening the project's chat (or why it can't) ----
    Column {
        anchors.centerIn: parent
        width: Math.min(440, parent.width - 48)
        spacing: 12
        visible: backend.threadId === "" && backend.projectId !== ""
        Spinner { anchors.horizontalCenter: parent.horizontalCenter; size: 18; running: backend.mainError === "" }
        Text {
            textFormat: Text.PlainText
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: backend.mainError === "" ? qsTr("Opening %1…").arg(backend.project.name || "")
                                           : qsTr("This project can't start its agent yet: %1").arg(backend.mainError)
            color: backend.mainError === "" ? Ui.muted : Ui.text
            font.pixelSize: Ui.fontBody
        }
        PrimaryButton {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: backend.mainError !== ""
            text: qsTr("Open project settings")
            onClicked: pane.editProject()
        }
    }

    // ---- the hidden sidebar's way back (also with no chat open: the header is gone then) ----
    IconButton {
        objectName: "showSidebar"
        visible: !pane.sidebarOpen
        anchors.left: parent.left
        anchors.leftMargin: 14
        y: 16
        z: 60
        icon: "panel-left"
        tip: Ui.needCount ? qsTr("Show the sidebar: %1 waiting for you").arg(Ui.needCount)
                          : qsTr("Show the sidebar")
        onClicked: pane.showSidebar()
        Rectangle { // something needs the user: the sidebar's "needs you" is out of sight
            visible: Ui.needCount > 0
            x: parent.width - 8; y: 1
            width: 8; height: 8; radius: height / 2
            color: Ui.warn
            border.width: 1.5
            border.color: Ui.bg
        }
    }
}
