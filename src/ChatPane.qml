import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Effects
import QtQuick.Layouts
import Switchboard

// The open chat: header, the dock (its views with their state, ChatDock.qml),
// live todos, the transcript, and the composer.
Rectangle {
    id: pane
    objectName: "chatPane"
    color: Ui.bg
    signal pickModel()
    signal openImage(var items, int index) // pictures for the viewer, and the one to show first
    signal openDocument(var doc)           // a document for the page viewer (DocumentCard.documentInfo())
    signal saveImage(var item) // a picture's Download, for the window's saver
    signal editProject()
    signal inspect(string tab) // a dock pill: its view large over the window (or closed, when it shows)
    signal showSidebar()
    property bool sidebarOpen: true // (hidden: a button at the top corner brings it back)
    property string openTab: "" // the dock view showing ("" none)
    property alias composer: input
    readonly property bool skillListOpen: skillPicker.shown || mentionPicker.shown || artifactPicker.shown // Esc closes it, nothing else
    property alias mentions: tokens // the composer's @model tokens
    readonly property bool mentionListOpen: mentionPicker.shown
    readonly property bool artifactListOpen: artifactPicker.shown
    property alias colorPicker: colorPicker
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
    // The chat's reasoning effort (MODEL-006), merged into the model chip: its own level, else the project's default.
    readonly property var effortLevels: (((backend.models, backend.modelInfo(pane.t.model_id || "")).caps || {}).efforts) || []
    readonly property string effortOwn: pane.t.effort && effortLevels.indexOf(pane.t.effort) >= 0 ? pane.t.effort : ""
    readonly property string effortProject: {
        const d = backend.project.default_effort || ""
        return d !== "" && effortLevels.indexOf(d) >= 0 ? d : ""
    }
    readonly property string effortShown: effortOwn || effortProject
    readonly property string effortText: effortShown ? Ui.effortName(effortShown) : qsTr("Default")
    // the chat's Resources list (the Overview's rows): under the chip, or under ••• when it has none
    // (after the chat has opened: opening one closes the lists)
    function openResources() { Qt.callLater(() => resChip.visible ? resChip.openList() : overflow.openResources()) }
    function endConsult(id) {
        backend.request("POST", "/threads/" + id + "/end-consult", null, (e) => { if (e) backend.toast(e) })
    }

    // Permission carried by the message itself. When the text mentions pushing or a PR/MR,
    // the composer offers the permission as chips; it is only given when the user clicks
    // them (words alone never grant anything: "don't push yet" mentions push too).
    readonly property bool mentionsGit: /\b(push|publish|pull request|merge request)\b/i.test(input.text) || /\b(PR|MR)s?\b/.test(input.text)
    property bool grantPush: false
    property bool grantPR: false
    function resetGrants() { grantPush = false; grantPR = false }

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
    Connections { target: backend; function onThreadSelected() { pane.resetGrants(); colorPicker.close(); pane.swapDraft() } } // (the colour picker is its chat's message's)

    // Each chat keeps the message being written in it, with its @model tokens (as its files
    // are kept by AttachmentStrip): leaving a chat keeps its draft, coming back brings it back.
    property var drafts: ({}) // chat id -> {text, mentions}
    property string draftChat: ""
    function swapDraft() {
        if (backend.threadId === draftChat) return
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
        mentionPicker.reset() // (an "@word" in the draft doesn't open the list)
        artifactPicker.reset() // (nor a "#word")
    }
    // deleted chats' drafts go with them
    Connections {
        target: backend
        function onThreadsChanged() {
            for (const id of Object.keys(pane.drafts))
                if (!backend.knowsThread(id)) delete pane.drafts[id]
        }
    }
    // a token whose model is gone: the message can't go until it's replaced
    readonly property bool goneMention: backend.modelsLoaded && tokens.mentions.some(m => !backend.models.some(x => x.id === m.model_id))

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
            // One slim row: title · compact status · speed · model chip · settings · •••. The title
            // gives way first; at the tight form the effort and the timers chip leave for the ••• menu.
            readonly property real room: width - (pane.sidebarOpen ? 24 : 52) - 16
            readonly property bool hasTimers: (backend.timers, backend.timers.length) > 0
            FontMetrics { id: chipFm; font.pixelSize: Ui.fontSmall }
            // a chip's width with its whole text (Chip's own making): the measuring below stays
            // level-independent, so a level-dependent width can't feed the level back (a loop)
            function chipFullW(text) { return 14 + 12 + 4 + Math.ceil(chipFm.advanceWidth(text)) }
            // stable: the status pill at its narrowest word and the speed readout at three figures,
            // whatever they show (the form's measure: a state word or a speed changing never
            // flips the form; a wider word than measured takes its pixels from the model chip's
            // name); else at their widths now (the title's room, which takes every pixel there is)
            function titleRoom(stable) {
                let w = (stable ? statusPill.compactNarrowest : statusPill.implicitWidth) + modelChip.implicitWidth + overflow.implicitWidth
                let n = 4 // (those three and the title: the gaps between them)
                const take = (on, width) => { if (on) { w += width; ++n } }
                take(crumbRow.visible, crumbRow.implicitWidth)
                take(parentCrumbRow.visible, parentCrumbRow.implicitWidth)
                take(speed.visible, stable ? speed.compactWidest : speed.implicitWidth) // (hidden without stats: no room, no gap)
                take(autoChip.visible, chipFullW(autoChip.fullText))
                take(untestedChip.visible, chipFullW(untestedChip.fullText))
                take(consultChip.visible, consultChip.implicitWidth)
                take(resChip.visible, resChip.widestWidth) // (at its widest for this chat: a state change never flips the form)
                take(hasTimers, timersChip.implicitWidth) // (counted while they exist: at the tight form the chip leaves for •••)
                take(stopBtn.visible, stopBtn.implicitWidth)
                take(gearBtn.visible, gearBtn.implicitWidth)
                take(true, 0) // (the spacer takes the slack, and its gaps too)
                return room - w - 12 * (n - 1)
            }
            // the title's room in this form: at level 1 the effort, the timers chip and the
            // icon-only chips free width, and the title takes what they freed
            function titleRoomAtLevel() {
                return titleRoom(false) + (level === 1 ? modelChip.effortRoom + (hasTimers ? timersChip.implicitWidth + 12 : 0)
                    + (autoChip.visible ? chipFm.advanceWidth(autoChip.fullText) : 0)
                    + (untestedChip.visible ? chipFm.advanceWidth(untestedChip.fullText) : 0)
                    + (resChip.visible ? resChip.widestWidth - resChip.implicitWidth : 0) : 0)
            }
            // 0: everything in the bar; 1: tight — those leave for •••, the contextual chips keep their icons
            readonly property real levelRoom: titleRoom(true) // (what the form is chosen by)
            readonly property int level: levelRoom >= 48 ? 0 : 1
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: pane.sidebarOpen ? 24 : 52 // (room for the sidebar's button)
                anchors.rightMargin: 16
                spacing: 12
                Row { // the way back to the project's main chat
                    id: crumbRow
                    visible: !pane.isMain
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 4
                    Text {
                        textFormat: Text.PlainText
                        anchors.verticalCenter: parent.verticalCenter
                        text: backend.project.name || ""
                        color: crumbHover.hovered ? Ui.accent : Ui.muted
                        font.pixelSize: Ui.fontLarge
                        width: Math.min(implicitWidth, 120)
                        elide: Text.ElideRight
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                    }
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevron-right"; size: 16; color: crumbHover.hovered ? Ui.accent : Ui.muted }
                    HoverHandler { id: crumbHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: backend.openMain() }
                }
                Row { // a consult agent: the way back to the chat that asked it
                    id: parentCrumbRow
                    visible: pane.isConsult
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 4
                    Text {
                        textFormat: Text.PlainText
                        anchors.verticalCenter: parent.verticalCenter
                        text: (backend.helperRev, backend.helper(pane.t.parent_id || "").title) || qsTr("The chat that asked it")
                        color: parentCrumbHover.hovered ? Ui.accent : Ui.muted
                        font.pixelSize: Ui.fontLarge
                        elide: Text.ElideRight
                        width: Math.min(implicitWidth, 120)
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                    }
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevron-right"; size: 16; color: parentCrumbHover.hovered ? Ui.accent : Ui.muted }
                    HoverHandler { id: parentCrumbHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: backend.selectThread(pane.t.parent_id) }
                }
                Text { // the chat's title: it gives way first (eliding, never hiding)
                    id: titleText
                    Layout.alignment: Qt.AlignVCenter
                    // the row's room for it, never past its text, never below the stub; under a real
                    // deficit the model chip (the row's other fill item) gives its name up instead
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
                    ToolTip.visible: titleHover.hovered && titleText.truncated
                    ToolTip.text: titleText.text
                    ToolTip.delay: 500
                }
                StatusPill {
                    id: statusPill
                    objectName: "statusPill"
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
                    Layout.alignment: Qt.AlignVCenter
                    compact: true
                    stats: backend.stats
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
                    tint: Ui.accent
                    clickable: !!auto.id
                    tip: auto.id ? qsTr("Started by this automation: open it") : qsTr("Started by an automation that was deleted")
                    onClicked: backend.openAutomation(auto.id)
                }
                Item { Layout.fillWidth: true } // (the slack: the right cluster stays at the pane's end)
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
                    tip: testing ? qsTr("Testing what this model can do (tools, images, reasoning). The chat picks up the result by itself.")
                                 : qsTr("This model hasn't been tested yet, so this chat can't see images. Switchboard tests it on its own; click to test it now.")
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
                    text: pane.consultEnded ? qsTr("Consult agent · ended") : qsTr("Consult agent")
                    icon: pane.consultEnded ? "lock" : "messages-square"
                    tint: pane.consultEnded ? Ui.muted : Ui.agent
                    tip: pane.consultEnded ? qsTr("It reported (or was ended) and was freed: this chat is a read-only record")
                                           : qsTr("Asked with @ in another chat: it works in that chat's container and workspace and reports back to it")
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
                Rectangle { // model chip: the model, and the effort merged in (MODEL-006)
                    id: modelChip
                    objectName: "modelChip"
                    // the dot, the gaps, the chevron and the padding: a tight header (the
                    // coordinator's chat at 636 px with the sidebar's button) elides the name
                    readonly property real fixed: 24 + 6 + 7 + (pane.isConsult ? 0 : 7 + 14)
                    // the effort segment's room, counted always so the measuring doesn't follow the level
                    readonly property real effortRoom: pane.effortLevels.length === 0 || pane.isConsult ? 0 : 7 + effortSeg.implicitWidth
                    implicitWidth: Math.ceil(fixed + effortRoom + modelText.implicitWidth)
                    // (a layout holds an item that doesn't fill at its preferred width: this one
                    // may fill, up to its own width, so it can give way, never grow)
                    Layout.fillWidth: true
                    Layout.minimumWidth: Math.min(implicitWidth, fixed + 40)
                    // (at the tight form the effort segment hides: the chip shrinks to its name)
                    Layout.preferredWidth: effortSeg.visible ? implicitWidth : fixed + modelText.implicitWidth
                    Layout.maximumWidth: implicitWidth
                    implicitHeight: 32
                    radius: 16
                    color: mHover.hovered ? Ui.selection : Ui.surface
                    border.color: Ui.line
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    Row {
                        id: mrow
                        anchors.centerIn: parent
                        spacing: 7
                        Rectangle { width: 6; height: 6; radius: 3; color: Ui.ok; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            id: modelText
                            objectName: "modelChipText"
                            width: Math.max(0, Math.min(implicitWidth, modelChip.width - modelChip.fixed - (effortSeg.visible ? effortSeg.width : 0)))
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            anchors.verticalCenter: parent.verticalCenter
                            text: (backend.models, backend.providers, backend.modelLabel(pane.t.model_id || ""))
                            color: Ui.strong
                            font.pixelSize: Ui.fontSmall + 1
                        }
                        Row { // the effort in effect; at a tight form it leaves for the ••• menu
                            id: effortSeg
                            visible: header.level === 0 && pane.effortLevels.length > 0 && !pane.isConsult
                            width: implicitWidth // (the row beside it measures with this)
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            Rectangle { width: 1; height: 12; radius: 0.5; color: Ui.line; anchors.verticalCenter: parent.verticalCenter }
                            EffortMeter { anchors.verticalCenter: parent.verticalCenter; level: pane.effortShown; tint: pane.effortOwn ? Ui.accent : Ui.muted }
                            Text {
                                objectName: "modelEffortText"
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: pane.effortText
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall + 1
                            }
                        }
                        Icon { visible: !pane.isConsult; anchors.verticalCenter: parent.verticalCenter; name: "chevron-down"; size: 14; color: mHover.hovered ? Ui.strong : Ui.muted }
                    }
                    // a consult agent is the model it was asked of: no switching (the server refuses it)
                    HoverHandler { id: mHover; cursorShape: pane.isConsult ? Qt.ArrowCursor : Qt.PointingHandCursor }
                    TapHandler { enabled: !pane.isConsult; onTapped: pane.pickModel() }
                    ToolTip.visible: mHover.hovered
                    ToolTip.text: pane.isConsult ? qsTr("The model this consult agent was asked of")
                                     : pane.effortLevels.length === 0 ? qsTr("Switch model (Ctrl+K)")
                                     : qsTr("Switch model or effort (Ctrl+K)")
                    ToolTip.delay: 500
                    // a screen reader hears the model and the effort in effect, at either form
                    // (the effort segment hides at the tight one)
                    Accessible.role: pane.isConsult ? Accessible.StaticText : Accessible.Button
                    Accessible.name: pane.effortLevels.length === 0 || pane.isConsult ? qsTr("Model: %1").arg(modelText.text)
                                   : qsTr("Model: %1, reasoning effort: %2").arg(modelText.text).arg(pane.effortText)
                    Accessible.description: pane.isConsult ? "" : pane.effortLevels.length === 0 ? qsTr("Switch model (Ctrl+K)") : qsTr("Switch model or effort (Ctrl+K)")
                    Accessible.onPressAction: if (!pane.isConsult) pane.pickModel()
                }
                IconButton {
                    id: stopBtn
                    icon: "square"
                    tint: Ui.bad
                    tip: pane.isConsult ? qsTr("Stop: ends this consult agent (Ctrl+.)") : pane.isHelper ? qsTr("Stop this agent (Ctrl+.)") : qsTr("Stop this chat and its agents (Ctrl+Shift+>)")
                    visible: pane.working && !pane.consultEnded
                    Layout.alignment: Qt.AlignVCenter
                    onClicked: backend.stop(!pane.isHelper)
                }
                IconButton {
                    id: gearBtn
                    objectName: "chatProjectSettings"
                    icon: "settings"
                    tip: qsTr("Project settings (Ctrl+,)")
                    visible: !pane.isHelper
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
                    hasEffort: pane.effortLevels.length > 0
                    effortText: pane.effortText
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
                    onPickModel: pane.pickModel()
                    onEditProject: pane.editProject()
                    onStopChat: backend.stop(!pane.isHelper)
                    onMarkChatDone: pane.markDone(pane.t.id, pane.t.title || pane.t.role, false)
                    onEndChatConsult: pane.endConsult(pane.t.id)
                }
            }
        }

        // ---- the dock: the views, each with its state; one opens large over the window ----
        ChatDock {
            id: dock
            Layout.fillWidth: true
            leftPad: pane.sidebarOpen ? 24 : 52 // (as the header)
            endRoom: plan.has && plan.docked ? Math.ceil(plan.pillWidth) + 22 : 0 // (the plan's pill, at the row's end)
            lean: pane.isLean
            openTab: pane.openTab
            onInspect: (tab) => pane.inspect(tab)
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line; opacity: list.contentY > -list.topMargin + 4 ? 1 : 0; Behavior on opacity { NumberAnimation { duration: Ui.normal } } }
        }

        // ---- uncommitted work stops "done" ----
        Rectangle {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.topMargin: 10
            visible: pane.doneBlock !== null || pane.doneErr !== ""
            implicitHeight: visible ? dcol.implicitHeight + 24 : 0
            radius: 12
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
            // Mouse-wheel notches scroll at once. The flickable's own wheel handling animates a
            // ~300 ms timeline per notch, and contentHeight churn (rows realizing and wrapping as
            // the view moves) cancels that timeline mid-notch — so the first notches from the end
            // stall instead of moving. Writing contentY directly is immune to that. Touch, flicks
            // and the scrollbar are not wheel events, so they keep the native handling.
            WheelHandler {
                // Not only Mouse (the default): Hyprland reports its seat's wheel as a TouchPad
                // device, and a handler left at the default declined every notch — the
                // flickable's own animated wheel took them, and its small steps from the end
                // were pulled back to it (the "stuck for a few notches" after opening a chat).
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (event) => {
                    // A touchpad gesture comes in phases and its pixel delta is the finger's
                    // travel (its angle delta is a stand-in, pixels × 12). A wheel notch has no
                    // phase, and on Wayland carries a pixel delta too (15 a notch) besides its
                    // angle (120): the angle is the notch, 120 px. (Flickable's own rule.)
                    const touch = event.phase !== Qt.NoScrollPhase && event.pixelDelta.y !== 0
                    const dy = touch ? event.pixelDelta.y : event.angleDelta.y
                    if (dy === 0)
                        return
                    const hi = list.contentHeight + list.originY - list.height
                    const y = Math.max(list.originY, Math.min(hi, Math.round(list.contentY - dy)))
                    if (y === list.contentY)
                        return
                    // Scrolling up: leave the end-pin BEFORE the write and flag the write as the
                    // user's step. A direct write never sets `moving`, so onContentYChanged would
                    // not read it as the user without wheelStep; and writing contentY realizes
                    // rows, which changes contentHeight and fires onContentHeightChanged ->
                    // stickToEnd() mid-write, whose !atEnd guard only holds because the pin is
                    // cleared first. Coming back down re-pins through atBottom().
                    if (y < list.contentY) {
                        list.atEnd = false
                        list.latestPinned = false
                        list.wheelStep = true
                    }
                    list.contentY = y
                    list.wheelStep = false
                }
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
                radius: 15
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
                    width: 52; height: 52; radius: 16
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
                    font.pixelSize: Ui.fontTitle + 4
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
                            radius: 17
                            color: sHover.hovered ? Ui.selection : Ui.surface
                            border.color: sHover.hovered ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5) : Ui.line
                            scale: sTap.pressed ? 0.97 : 1
                            Behavior on color { ColorAnimation { duration: Ui.fast } }
                            Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                            Behavior on scale { NumberAnimation { duration: Ui.fast } }
                            Text { textFormat: Text.PlainText; id: sugg; anchors.centerIn: parent; text: modelData; color: Ui.text; font.pixelSize: Ui.fontSmall + 1 }
                            HoverHandler { id: sHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { id: sTap; onTapped: { input.text = modelData; input.forceActiveFocus(); input.cursorPosition = input.length } }
                        }
                    }
                }
            }
        }

        // ---- an ended consult agent's chat: read only ----
        Item {
            Layout.fillWidth: true
            visible: pane.consultEnded
            implicitHeight: endedRow.implicitHeight + 36
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 8
                width: Math.min(800, parent.width - 40)
                height: endedRow.implicitHeight + 20
                radius: Math.max(Ui.radius, 16)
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
                        font.pixelSize: Ui.fontSmall + 1
                        wrapMode: Text.Wrap
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Open that chat")
                        color: backHover.hovered ? Ui.accent : Ui.text
                        font.pixelSize: Ui.fontSmall + 1
                        HoverHandler { id: backHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: backend.selectThread(pane.t.parent_id) }
                    }
                }
            }
        }

        // ---- composer ----
        Item {
            Layout.fillWidth: true
            visible: !pane.consultEnded
            implicitHeight: card.height + 30
            Rectangle {
                id: glow // focus halo behind the card
                anchors.fill: card
                anchors.margins: -3
                radius: card.radius + 3
                color: "transparent"
                border.width: 3
                border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.22)
                opacity: input.activeFocus ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
            }
            // A real soft shadow, drawn behind the card (no offscreen layer).
            SoftShadow {
                anchors.fill: card
                radius: card.radius
                offsetY: 6
                blur: input.activeFocus ? 28 : 18
                color: Qt.rgba(0, 0, 0, input.activeFocus ? 0.5 : 0.35)
                Behavior on blur { NumberAnimation { duration: Ui.normal } }
            }
            Rectangle {
                id: card
                anchors.horizontalCenter: parent.horizontalCenter
                y: 8
                width: Math.min(800, parent.width - 40)
                height: Math.min(Math.max(input.implicitHeight, 24), 200) + 56 + (strip.count > 0 ? strip.implicitHeight + 6 : 0)
                radius: Math.max(Ui.radius, 16)
                color: Ui.surface
                border.color: input.activeFocus ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.75) : Ui.line
                Behavior on border.color { ColorAnimation { duration: Ui.normal } }
                Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                AttachmentStrip {
                    id: strip
                    chatId: backend.threadId // each chat keeps its own files
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    anchors.topMargin: count > 0 ? 6 : 0
                    height: implicitHeight
                    opacity: count > 0 ? 1 : 0
                    Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                    onOpenImage: (items, index) => pane.openImage(items, index)
                    onUploadingChanged: if (uploading === 0 && pane.sendQueued) pane.send()
                }
                ScrollView {
                    id: inputScroll
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: strip.bottom
                    anchors.bottom: tools.top
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    anchors.topMargin: 8
                    TextArea {
                        id: input
                        objectName: "composerInput"
                        // Material hides its own placeholder in a background-less field; draw ours.
                        Text {
                            textFormat: Text.PlainText
                            visible: input.text === "" && !input.preeditText
                            y: input.topPadding
                            text: pane.working ? qsTr("Queued until the agent's current step ends")
                                               : pane.isConsult ? qsTr("Message this consult agent")
                                               : pane.isHelper ? qsTr("Message this agent") : qsTr("What should we work on?")
                            color: Ui.muted
                            font: input.font
                        }
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody + 1
                        wrapMode: TextEdit.Wrap
                        readOnly: pane.sendQueued // what goes is what was there when Enter was pressed
                        background: null
                        selectionColor: Ui.selection
                        leftPadding: 0
                        rightPadding: 0
                        // the @model tokens and the artifact links ("#") in it: where they are, their
                        // look, and taking one out whole
                        Mentions {
                            id: tokens
                            document: input.textDocument
                            artifactLinks: true
                            linkMuted: Ui.muted
                            known: backend.models.map(m => m.id)
                            checkKnown: backend.modelsLoaded // (not before they're loaded)
                            tint: Ui.accent
                            fill: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.18)
                            goneTint: Ui.bad
                            goneUnderline: Ui.bad // its model is gone: the message won't go until it's replaced (goneMention)
                            swatches: true // hex colours get a swatch after them, drawn below
                            swatchRoom: input.swatchSize + 5 // (2 px before it, 3 after)
                        }
                        // A hex colour's swatch, in the room after its last digit (Mentions.swatches):
                        // a click opens the colour picker on it, to change it in place.
                        readonly property int swatchSize: Math.round(font.pixelSize * 0.8)
                        property int swatchesMoved: 0
                        Connections { target: tokens; function onSwatchesMoved() { input.swatchesMoved++ } }
                        Repeater {
                            model: tokens.swatchList
                            Image {
                                id: sw
                                required property var modelData
                                objectName: "composerSwatch"
                                // (where the room ends: after the last digit, on its line)
                                readonly property rect last: (input.swatchesMoved, input.width, input.contentHeight, input.positionToRectangle(modelData.end - 1))
                                readonly property rect after: (input.swatchesMoved, input.width, input.contentHeight, input.positionToRectangle(modelData.end))
                                readonly property real roomEnd: after.y === last.y ? after.x : last.x + input.font.pixelSize * 0.6 + tokens.swatchRoom
                                x: roomEnd - tokens.swatchRoom + 2
                                y: last.y + (last.height - height) / 2
                                width: input.swatchSize
                                height: input.swatchSize
                                source: "image://swatch/" + modelData.color.slice(1) + "/" + String(Qt.rgba(Ui.strong.r, Ui.strong.g, Ui.strong.b, 0.4)).slice(1)
                                sourceSize.width: width
                                sourceSize.height: height
                                scale: swHover.hovered ? 1.15 : 1
                                Behavior on scale { NumberAnimation { duration: Ui.fast } }
                                HoverHandler { id: swHover; cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: pane.pickColor(sw.modelData.color, sw.modelData.start, sw.modelData.end, false) }
                                ToolTip.visible: swHover.hovered && !colorPicker.opened
                                ToolTip.delay: 500
                                ToolTip.text: qsTr("%1 · click to change it").arg(sw.modelData.color)
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Color %1, change it").arg(sw.modelData.color)
                                Accessible.onPressAction: pane.pickColor(sw.modelData.color, sw.modelData.start, sw.modelData.end, false)
                            }
                        }
                        Keys.onPressed: (e) => {
                            if (skillPicker.handleKey(e)) return // "/" opens the project's skills
                            if (mentionPicker.handleKey(e)) return // "@" opens the models
                            if (artifactPicker.handleKey(e)) return // "#" opens the project's artifacts
                            if ((e.key === Qt.Key_Backspace || e.key === Qt.Key_Delete) && !input.readOnly) { // a token goes whole
                                const r = tokens.deleteRange(input.cursorPosition, input.selectionStart, input.selectionEnd, e.key === Qt.Key_Backspace)
                                if (r.start >= 0) {
                                    input.remove(r.start, r.end)
                                    input.cursorPosition = r.start
                                    e.accepted = true
                                    return
                                }
                            }
                            if (e.matches(StandardKey.Paste) && strip.paste()) { // an image or files: attach them
                                e.accepted = true
                                return
                            }
                            if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && !(e.modifiers & Qt.ShiftModifier)) {
                                // Ctrl+Enter while the agent works: Send now (its current step stops for this)
                                pane.send(pane.working && (e.modifiers & Qt.ControlModifier))
                                e.accepted = true
                            }
                        }
                    }
                }
                RowLayout {
                    id: tools
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: 14
                    anchors.rightMargin: 8
                    anchors.bottomMargin: 8
                    height: 36
                    spacing: 8
                    AttachButton { onPicked: (urls) => { strip.addUrls(urls); input.forceActiveFocus() } }
                    Row {
                        spacing: 6
                        visible: pane.mentionsGit || pane.grantPush || pane.grantPR
                        opacity: visible ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                        Text { textFormat: Text.PlainText; text: qsTr("Allow:"); color: Ui.muted; font.pixelSize: Ui.fontSmall; anchors.verticalCenter: parent.verticalCenter }
                        Repeater {
                            model: [{ k: "push", t: qsTr("push") }, { k: "pr", t: qsTr("open PR/MR") }]
                            delegate: Chip {
                                required property var modelData
                                readonly property bool on: modelData.k === "push" ? pane.grantPush : pane.grantPR
                                text: modelData.t
                                icon: on ? "check" : ""
                                filled: on
                                tint: on ? Ui.ok : Ui.muted
                                clickable: true
                                implicitHeight: 24
                                onClicked: {
                                    if (modelData.k === "push") pane.grantPush = !on
                                    else { pane.grantPR = !on; if (!on) pane.grantPush = true } // a PR needs a push
                                }
                            }
                        }
                    }
                    Item { // the keys, or what holds the message back
                        Layout.fillWidth: true
                        implicitHeight: keys.implicitHeight
                        clip: true
                        readonly property string note: pane.sendQueued ? qsTr("Sends when the upload finishes")
                                                     : strip.failed > 0 ? qsTr("Remove the files that couldn't be attached to send")
                                                     : pane.goneMention ? qsTr("A mentioned model is gone: replace it to send") : ""
                        Row {
                            id: keys
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 5
                            visible: parent.note === ""
                            opacity: input.activeFocus ? 0.9 : 0.55
                            Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                            Repeater {
                                model: pane.working ? [{ k: qsTr("Enter"), t: qsTr("queue") }, { k: qsTr("Ctrl+Enter"), t: qsTr("send now") }, { k: qsTr("Shift+Enter"), t: qsTr("new line") }]
                                                    : [{ k: qsTr("Enter"), t: qsTr("send") }, { k: qsTr("Shift+Enter"), t: qsTr("new line") }].concat(pane.isConsult ? [] : [{ k: "Ctrl+K", t: qsTr("model") }])
                                delegate: Row {
                                    required property var modelData
                                    spacing: 4
                                    rightPadding: 6
                                    KeyCap { text: modelData.k; tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
                                    Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: modelData.t; color: Ui.muted; font.pixelSize: Ui.fontSmall - 1 }
                                }
                            }
                        }
                        Text {
                            textFormat: Text.PlainText
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            visible: parent.note !== ""
                            text: parent.note
                            elide: Text.ElideRight
                            color: strip.failed > 0 || pane.goneMention ? Ui.bad : Ui.muted
                            font.pixelSize: Ui.fontSmall - 1
                        }
                    }
                    SendButton {
                        hasText: (input.text.trim() !== "" || strip.count > 0) && strip.failed === 0 && !pane.goneMention
                        working: pane.working
                        queued: pane.sendQueued
                        onSend: pane.send(false)
                        onStop: backend.stop(true)
                    }
                }
            }
        }
    }

    // The project's skills above the composer while a message starts with "/" (SkillPicker.qml).
    SkillPicker {
        id: skillPicker
        objectName: "skillPicker"
        input: input
        card: card
        locked: pane.sendQueued
        anchors.fill: parent
    }

    // The models above the composer while an @mention is typed (MentionPicker.qml).
    MentionPicker {
        id: mentionPicker
        input: input
        card: card
        tracker: tokens
        coordinator: pane.isLean
        locked: pane.sendQueued
        rivalAt: artifactPicker.contends ? artifactPicker.at : -1
        anchors.fill: parent
        colors: true // "@color": the colour picker
        onColorChosen: (at, end) => pane.pickColor("", at, end, true)
    }

    // A colour for the message, as its hex: for "@color" (replacing it), or for a colour's swatch
    // in the text (changing it). Over the caret; the text is changed only when one is picked.
    ColorPicker {
        id: colorPicker
        property int from: -1
        property int to: -1
        property string was: "" // the text it replaces, as it was: a text changed meanwhile isn't touched
        property bool spaced: false // a space after it ("@color": the message goes on)
        onPicked: (color) => {
            if (input.text.slice(from, to) === was && !input.readOnly) {
                input.remove(from, to)
                const space = spaced && input.text.charAt(from) !== " " ? " " : ""
                input.insert(from, color + space)
                input.cursorPosition = from + color.length + (spaced ? 1 : 0)
            }
            input.forceActiveFocus()
        }
        onCanceled: input.forceActiveFocus()
    }
    // Opens the colour picker on color ("" the last one picked) for the text from..to (the caret's
    // line: where it shows).
    function pickColor(color, from, to, spaced) {
        if (input.readOnly)
            return
        colorPicker.from = from
        colorPicker.to = to
        colorPicker.was = input.text.slice(from, to)
        colorPicker.spaced = spaced
        colorPicker.action = spaced ? qsTr("Insert") : qsTr("Change")
        const r = input.positionToRectangle(from)
        const p = input.mapToItem(pane, r.x, r.y)
        colorPicker.x = Math.max(8, Math.min(pane.width - colorPicker.width - 8, p.x - 24))
        colorPicker.y = p.y - colorPicker.implicitHeight - 10 >= 8 ? p.y - colorPicker.implicitHeight - 10 : p.y + r.height + 10
        colorPicker.openWith(color)
    }

    // The project's artifacts above the composer while a "#" reference is typed (ArtifactPicker.qml).
    ArtifactPicker {
        id: artifactPicker
        input: input
        card: card
        tracker: tokens
        locked: pane.sendQueued
        rivalAt: mentionPicker.live ? mentionPicker.at : -1
        anchors.fill: parent
    }

    // The plan floats at the transcript's top right: beside the text when there's room,
    // a pill that opens over it when there isn't. The pill never lies on a message: where it
    // doesn't clear the text's column either, it sits at the end of the dock's row (the dock
    // keeps that room free and drops its words first; the pill's step takes what the dock's
    // form 1 leaves).
    TodoPanel {
        id: plan
        objectName: "chatPlan"
        z: 2
        // the room beside the transcript's column
        readonly property real gutter: (list.width - Math.min(760, list.width - 48)) / 2
        anchors.top: parent.top
        anchors.topMargin: docked && !expanded ? dock.y : dock.y + dock.height + 12 // (in the dock's row, or under it)
        anchors.right: parent.right
        anchors.rightMargin: 22 // clear of the scrollbar
        roomy: gutter >= 300 + 34
        docked: widestWidth + 22 + 8 > gutter
        stepRoom: Math.max(0, Math.min(220, pane.width - dock.leftPad - dock.need(1) - dock.rightPad - baseWidth - 8 - 22))
        maxHeight: Math.max(160, list.height - 70)
    }

    Connections {
        target: backend
        function onThreadSelected() { pane.sendQueued = false } // a waiting send stays with its chat
        // A failed send gives the text, its mentions and files back instead of losing them.
        // Into the chat it was sent to: when that isn't the open one any more, its draft (when it
        // has none) and its files; never into another chat.
        function onMessageFailed(text, error, attachments, mentions, chat) {
            const files = attachments && attachments.length > 0
            if (chat && chat !== backend.threadId) {
                if (!pane.drafts[chat] && backend.knowsThread(chat)) pane.drafts[chat] = { text: text, mentions: mentions || [] }
                if (files && strip.countFor(chat) === 0) strip.restoreTo(attachments, chat)
                return
            }
            if (input.text.trim() === "") {
                input.text = text
                tokens.mentions = mentions || []
                input.cursorPosition = input.length
                mentionPicker.reset()
                artifactPicker.reset()
            }
            if (files && strip.count === 0) strip.restore(attachments)
        }
    }

    // Enter while files still upload sends once they're done.
    property bool sendQueued: false
    property bool sendNow: false // (what Enter asked for, kept while files upload)
    function send(now) {
        if (pane.consultEnded) // (read only: nothing takes a message)
            return
        if (now !== undefined)
            sendNow = !!now
        const text = input.text.trim()
        if (text === "" && strip.count === 0) {
            sendQueued = false
            return
        }
        if (skillPicker.takeTyped(text)) { // /compact, /clear: an action on the chat, not a message (files stay)
            sendQueued = false
            return
        }
        if (strip.failed > 0) {
            sendQueued = false
            backend.toast(qsTr("Remove the files that couldn't be attached first"))
            return
        }
        if (strip.uploading > 0) {
            sendQueued = true
            return
        }
        if (goneMention) { // (the note under the text says why)
            sendQueued = false
            return
        }
        sendQueued = false
        backend.sendMessage(text, grantPush, grantPR, strip.refs(), tokens.payload(text), sendNow && pane.working)
        sendNow = false
        input.text = ""
        tokens.clear()
        strip.clear()
        resetGrants()
        list.atEnd = true; list.latestPinned = true
    }

    // Files dragged over the chat attach to the message being written.
    DropOverlay {
        anchors.fill: parent
        z: 50
        visible: backend.threadId !== "" && !pane.consultEnded
        onDropped: (urls) => { strip.addUrls(urls); input.forceActiveFocus() }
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
        tip: backend.inbox.length ? qsTr("Show the sidebar: %1 waiting for you (Ctrl+Shift+B)").arg(backend.inbox.length)
                                  : qsTr("Show the sidebar (Ctrl+Shift+B)")
        onClicked: pane.showSidebar()
        Rectangle { // something needs the user: the sidebar's "needs you" is out of sight
            visible: backend.inbox.length > 0
            x: parent.width - 8; y: 1
            width: 8; height: 8; radius: 4
            color: Ui.warn
            border.width: 1.5
            border.color: Ui.bg
        }
    }
}
