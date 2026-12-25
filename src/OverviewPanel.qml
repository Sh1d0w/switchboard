import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// The coordinator's Overview panel: a static column at the right of a project's coordinator
// chat (Main.qml shows it; agents' chats, consult agents and the Dashboard don't have it, and
// nothing hides it). Live, at a glance: what needs the user, the coordinator's agents, their
// open pull requests and the project's latest 10 artifacts; on a server with Work cards
// (backend.work) one Work section in place of the agents and their requests. Every figure is
// data the app already holds (backend.inbox, rawThreads, pendingSpawns, pulls, artifacts,
// work): no request of its own but loadDashboardTodos' cached reads and loadWork.
// Scopes: Agents and Pull requests are this chat's tree (as the dock's Pull requests pill
// counts them); Needs you and Artifacts are the project's (an item with no chat, a sign-in,
// belongs to the project, and the coordinator's Artifacts pill counts the project's).
// Keyboard: Up and Down move across the sections'
// rows and links, Home and End, Enter or Space acts, Esc goes back to the composer.
// The contract for the other clients: switchboard-core: docs/site/reference/client-contract.md
// ("The coordinator's Overview panel").
FocusScope {
    id: panel
    objectName: "overviewPanel"
    // the artifact the Artifacts view is opening (its row shows a loader meanwhile)
    property string openingArtifact: ""
    signal openInbox()
    signal openInboxAt(string id)
    signal openPulls()
    signal openPull(var pr) // one request, in the app's preview
    signal openWork()
    signal openWorkCard(string id)
    signal openArtifacts()
    signal openMemory()
    signal closeView() // the Overview tab: back from the view that shows
    property string openTab: "" // the chat's view showing over the window ("" none: Overview's tab is the current one)
    signal leave() // Esc: the focus goes back to the composer

    readonly property string root: backend.threadId
    property var now: Date.now()
    Timer { interval: 30000; repeat: true; running: panel.visible; onTriggered: panel.now = Date.now() }
    // the agents' plans (cached, bounded to the active chats); Show all is not remembered
    function refresh() {
        if (!visible) return
        now = Date.now()
        backend.loadDashboardTodos()
        backend.loadWork()
    }
    onVisibleChanged: refresh()
    onRootChanged: { showAllAgents = false; refresh() }

    // ---- data ----
    // Work cards stand in for Agents and Pull requests on a server that has them (backend.work)
    readonly property bool withWork: backend.workSupported
    onWithWorkChanged: refresh()
    readonly property var cards: withWork ? backend.work.cards || [] : []
    readonly property var workCounts: withWork && backend.work.counts ? backend.work.counts : ({ needs: 0, ready: 0, "new": 0, working: 0 })
    readonly property var workRows: ["ready", "new", "working"].reduce((all, g) => all.concat(cards.filter(c => c.group === g)), [])
    readonly property int workCap: 6
    readonly property var pendingRows: agentRows.filter(r => r.type === "pending")
    readonly property var newAsks: cards.filter(c => c.new && ["question", "approval"].includes(c.new_kind)).reduce((all, c) => all.concat(c.asks.map(a => a.id)), [])
    // Needs you: the project's inbox items (chat-less ones too), newest first
    readonly property var needs: backend.inbox.filter(i => i.project_id === backend.projectId)
                                              .sort((a, b) => (b.created || 0) - (a.created || 0))
    // the sidebar's order of states, then the latest change first
    function stateRank(st) {
        // (waiting for its model: it carries on by itself, after the ones waiting for a slot)
        return ({ needs: 0, working: 1, queued: 2, pending: 3, waiting: 4, error: 5, stopped: 6, idle: 7, done: 8 })[st] ?? 9
    }
    // Agents: the chats under this one (not archived, the sidebar's rule: an archived agent,
    // or one under an archived agent, shows while it works, needs you or waits to run), and
    // the spawns the agent limit refused, asked for by this chat or one under it
    readonly property var agentRows: {
        const inbox = backend.inbox // (a state depends on the inbox: needs you)
        const all = backend.rawThreads
        const byId = {}
        for (const t of all) byId[t.id] = t
        const archivedUp = (t) => { // itself or an agent above it, below this chat
            for (let c = t, n = 0; c && c.id !== panel.root && n < 64; c = byId[c.parent_id], ++n)
                if (c.archived) return true
            return false
        }
        const out = []
        for (const t of all) {
            if (!t.id || t.id === panel.root || !backend.isUnder(t.id, panel.root))
                continue
            const st = backend.chatState(t.id)
            if (archivedUp(t) && st !== "working" && st !== "needs" && st !== "queued")
                continue
            out.push({ key: "t:" + t.id, type: "agent", id: t.id, t: t, st: st, rank: stateRank(st), updated: t.updated || 0 })
        }
        for (const ps of backend.pendingSpawns) {
            if (ps.project_id !== backend.projectId || !backend.isUnder(ps.thread_id, panel.root))
                continue
            out.push({ key: "w:" + ps.id, type: "pending", id: ps.id, st: "pending", rank: stateRank("pending"),
                       updated: ps.updated || ps.created || 0, role: ps.role || "", task: ps.task || "", created: ps.created || 0 })
        }
        return out.sort((a, b) => a.rank - b.rank || b.updated - a.updated || (a.key < b.key ? -1 : a.key > b.key ? 1 : 0)) // (a tie: by key, as every client)
    }
    readonly property int agentCap: 5
    property bool showAllAgents: false
    readonly property int working: withWork ? workCounts.working : agentRows.filter(r => r.st === "working").length
    readonly property int queued: agentRows.filter(r => r.st === "queued").length
    // Pull requests: this chat's tree's open ones (the dock pill's number), worst first, then
    // the newest. (backend.threads: a chat's parent can arrive after its requests.)
    readonly property var pulls: (backend.threads, backend.pulls.filter(pr => pr.state === "open" && panel.root !== "" && backend.isUnder(pr.thread_id, panel.root))
                                  .sort((a, b) => {
                                      const ga = Ui.prGlyph(a), gb = Ui.prGlyph(b)
                                      return (gb ? gb.rank : 0) - (ga ? ga.rank : 0) || (b.number || 0) - (a.number || 0)
                                  }))
    readonly property int pullsElsewhere: Math.max(0, backend.openPulls - pulls.length)
    // Resources: what this chat's tree runs that isn't stopped (its Docker…; switchboard-core:
    // client-contract.md, "Chat resources"), the worst first (failed, getting ready, starting,
    // running), then the most memory
    readonly property var resources: (backend.resources, backend.threads, backend.chatResources(panel.root, true).filter(r => r.state !== "stopped").sort(Res.byWorst))
    // the state word of a row (no uptime: the row stays still)
    function resWord(r) {
        return ({ preparing: qsTr("Getting ready"), starting: qsTr("Starting"), running: qsTr("Running"), stopping: qsTr("Stopping"),
                  failed: qsTr("Couldn't start") })[r.state] || r.state || ""
    }
    // a resource row: its chat, with its Resources list open
    signal openResources(string threadId)
    // Artifacts: the project's 10 changed last (the list isn't promised in that order)
    readonly property var artifacts: backend.artifacts.slice().sort((a, b) => (b.updated || 0) - (a.updated || 0)).slice(0, 10)

    // a row's chat, as the Needs you rows name it
    function whoOf(item) {
        if (!item.thread_id)
            return item.kind === "mcp_auth" ? qsTr("Connected tools") : qsTr("Automations")
        if (item.thread_id === panel.root)
            return qsTr("Coordinator")
        return backend.chatTitle(item.thread_id) || qsTr("a chat")
    }

    // ---- keyboard ----
    // every row and header link, top to bottom
    function stops() {
        const out = []
        const walk = (i) => {
            for (const c of i.children) {
                if (!c.visible) continue
                if (c.glanceStop === true) out.push(c)
                walk(c)
            }
        }
        walk(body)
        return out.map(s => ({ s: s, y: s.mapToItem(body, 0, 0).y })).sort((a, b) => a.y - b.y).map(x => x.s)
    }
    // the first row (a section's link is a stop for the arrows, not where the key lands)
    function focusFirst() {
        const s = stops()
        const row = s.find(x => x.actionable !== undefined)
        if (row || s.length) focusStop(row || s[0])
        else forceActiveFocus()
    }
    function focusStop(s) {
        s.forceActiveFocus()
        reveal(s)
    }
    // the focused row scrolls into view
    function reveal(s) {
        const y = s.mapToItem(body, 0, 0).y
        if (y < flick.contentY) flick.contentY = Math.max(0, y - 8)
        else if (y + s.height > flick.contentY + flick.height) flick.contentY = Math.min(flick.contentHeight - flick.height, y + s.height - flick.height + 8)
    }
    function step(by) {
        const s = stops()
        if (!s.length) return
        const at = s.findIndex(x => x.activeFocus)
        const next = by === Infinity ? s.length - 1 : by === -Infinity ? 0 : at < 0 ? 0 : Math.max(0, Math.min(s.length - 1, at + by))
        focusStop(s[next])
    }
    Keys.onPressed: (event) => {
        if (event.key === Qt.Key_Down) { step(1); event.accepted = true }
        else if (event.key === Qt.Key_Up) { step(-1); event.accepted = true }
        else if (event.key === Qt.Key_Home) { step(-Infinity); event.accepted = true }
        else if (event.key === Qt.Key_End) { step(Infinity); event.accepted = true }
        else if (event.key === Qt.Key_Escape) { panel.leave(); event.accepted = true }
    }

    component NewDot: Rectangle { width: 6; height: 6; implicitWidth: 6; implicitHeight: 6; radius: 3; color: Ui.accent }

    Rectangle { anchors.fill: parent; color: Ui.sidebar }
    // the rule on the chat's side (mirrored: the right)
    Rectangle { anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 1; color: Ui.line }

    // ---- header: the views as tabs (the header's row has their icons), and the counts ----
    Item {
        id: head
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.leftMargin: 1
        height: 72
        Column {
            anchors.left: parent.left; anchors.right: parent.right
            anchors.leftMargin: 12; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Row {
                id: tabs
                objectName: "overviewTabs"
                spacing: 2
                // a narrow panel: the padding gives way, then the counts (the sections show them too)
                readonly property real room: parent.width - (tabKeys.length - 1) * spacing
                readonly property var tabKeys: panel.withWork ? ["", "work", "pulls", "artifacts", "memory"] : ["", "pulls", "artifacts", "memory"]
                readonly property real namesW: { let w = 0; for (const c of children) w += (c.nameW || 0) + (c.dotW || 0); return w }
                readonly property real countsW: { let w = 0; for (const c of children) w += c.countW || 0; return w }
                readonly property bool withCounts: room >= namesW + countsW + tabKeys.length * 6
                readonly property real pad: Math.max(6, Math.min(16, (room - namesW - (withCounts ? countsW : 0)) / tabKeys.length))
                Repeater {
                    model: tabs.tabKeys
                    delegate: Rectangle {
                        id: tabItem
                        required property string modelData
                        readonly property string key: modelData
                        readonly property string text: ({ work: qsTr("Work"), pulls: qsTr("PRs"), artifacts: qsTr("Artifacts"), memory: qsTr("Memory") })[key] || qsTr("Overview")
                        readonly property int n: key === "pulls" ? panel.pulls.length : key === "artifacts" ? backend.artifactsTotal : 0
                        readonly property bool dot: key === "work" && panel.workCounts.new > 0
                        readonly property bool current: panel.openTab === key
                        objectName: "overviewTab"
                        readonly property real nameW: nameText.implicitWidth
                        readonly property real countW: n > 0 ? countText.implicitWidth + tabRow.spacing : 0
                        readonly property real dotW: dot ? 6 + tabRow.spacing : 0
                        implicitWidth: nameW + dotW + (tabs.withCounts ? countW : 0) + tabs.pad
                        implicitHeight: 28
                        radius: Math.max(Ui.smallRadius, 6)
                        color: current ? Ui.selection : tabHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                        Row {
                            id: tabRow
                            anchors.centerIn: parent
                            spacing: 5
                            Text {
                                id: nameText
                                textFormat: Text.PlainText
                                text: tabItem.text
                                color: current ? Ui.strong : Ui.muted
                                font.pixelSize: panel.withWork ? Ui.fontSmall : Ui.fontSmall + 1 // (five tabs in the panel's width)
                                font.weight: current ? Font.DemiBold : Font.Normal
                            }
                            Text {
                                id: countText
                                visible: n > 0 && tabs.withCounts
                                textFormat: Text.PlainText
                                text: String(tabItem.n)
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                                font.features: { "tnum": 1 }
                            }
                            NewDot { objectName: "overviewWorkDot"; visible: dot; anchors.verticalCenter: parent.verticalCenter }
                        }
                        HoverHandler { id: tabHover; cursorShape: current ? Qt.ArrowCursor : Qt.PointingHandCursor }
                        TapHandler {
                            onTapped: {
                                const k = key
                                if (k === "") { if (panel.openTab !== "") panel.closeView() }
                                else if (k === "work") panel.openWork()
                                else if (k === "pulls") panel.openPulls()
                                else if (k === "artifacts") panel.openArtifacts()
                                else if (k === "memory") panel.openMemory()
                            }
                        }
                        Accessible.role: Accessible.PageTab
                        Accessible.name: text + (n > 0 ? ", " + n : dot ? ", " + qsTr("new") : "")
                    }
                }
            }
            Row {
                id: counts
                objectName: "overviewCounts"
                leftPadding: 8
                spacing: 12
                readonly property int needN: panel.needs.length
                Row {
                    visible: counts.needN > 0
                    spacing: 4
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "circle-alert"; size: 12; color: Ui.ink(Ui.bad) }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: counts.needN === 1 ? qsTr("1 needs you") : qsTr("%1 need you").arg(counts.needN)
                        color: Ui.ink(Ui.bad); font.pixelSize: Ui.fontSmall
                    }
                }
                Row {
                    visible: panel.workCounts.ready > 0
                    spacing: 4
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "git-merge"; size: 12; color: Ui.ink(Ui.ok) }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: qsTr("%1 to merge").arg(panel.workCounts.ready)
                        color: Ui.ink(Ui.ok); font.pixelSize: Ui.fontSmall
                    }
                }
                Row {
                    visible: panel.working > 0
                    spacing: 4
                    Item { width: 12; height: 14; anchors.verticalCenter: parent.verticalCenter; StatusLamp { anchors.centerIn: parent; status: "running" } }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: qsTr("%1 working").arg(panel.working)
                        color: Ui.ink(Ui.accent); font.pixelSize: Ui.fontSmall
                    }
                }
                Row {
                    visible: panel.queued > 0
                    spacing: 4
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "clock"; size: 12; color: Ui.ink(Ui.warn) }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: qsTr("%1 queued").arg(panel.queued)
                        color: Ui.ink(Ui.warn); font.pixelSize: Ui.fontSmall
                    }
                }
                Text {
                    visible: counts.needN === 0 && panel.working === 0 && panel.queued === 0 && panel.workCounts.ready === 0
                    textFormat: Text.PlainText
                    text: qsTr("All quiet")
                    color: Ui.muted; font.pixelSize: Ui.fontSmall
                }
            }
        }
    }

    // ---- the sections, one scroll ----
    Flickable {
        id: flick
        objectName: "overviewScroll"
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: head.bottom; anchors.bottom: parent.bottom
        anchors.leftMargin: 1
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: body.implicitHeight
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 6 }
        // the wheel, as the transcript's: a notch at once, a touchpad by its travel
        // (Hyprland reports its seat's wheel as a TouchPad device: both are accepted)
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                const touch = event.phase !== Qt.NoScrollPhase && event.pixelDelta.y !== 0
                const dy = touch ? event.pixelDelta.y : event.angleDelta.y
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
            }
        }

        ColumnLayout {
            id: body
            width: flick.width
            spacing: 0

            // ---- Needs you ----
            GlanceSection {
                id: needsSec
                objectName: "overviewNeeds"
                Layout.fillWidth: true
                title: qsTr("Needs you")
                icon: "inbox"
                tint: Ui.bad
                count: panel.needs.length
                linkText: qsTr("Inbox")
                linkTip: qsTr("Every project's questions and approvals")
                onLinkClicked: panel.openInbox()
                empty: panel.needs.length === 0
                emptyText: qsTr("Nothing waiting on you.")
                emptyIcon: "check-check"
                emptyTint: Ui.ok
                Repeater {
                    model: KeyedModel { key: "id"; rows: panel.needs.slice(0, 3) }
                    delegate: GlanceRow {
                        id: needRow
                        objectName: "overviewNeedRow"
                        required property var modelData
                        readonly property var item: modelData
                        readonly property var look: Ui.inboxLook(item)
                        readonly property string title: Ui.inboxTitle(item)
                        width: parent ? parent.width : 0
                        accessibleName: title + ", " + panel.whoOf(item) + ", " + look.action
                        onTapped: panel.openInboxAt(item.id)
                        Rectangle {
                            Layout.preferredWidth: 26; Layout.preferredHeight: 26
                            radius: Ui.smallRadius
                            color: Qt.rgba(needRow.look.tint.r, needRow.look.tint.g, needRow.look.tint.b, 0.14)
                            Icon { anchors.centerIn: parent; name: needRow.look.icon; size: 14; color: Ui.ink(needRow.look.tint) }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Text {
                                    id: needTitle
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: Math.ceil(implicitWidth)
                                    textFormat: Text.PlainText // (agent-written)
                                    text: needRow.title
                                    color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.Medium
                                    elide: Text.ElideRight
                                }
                                NewDot { visible: panel.newAsks.indexOf(needRow.item.id) >= 0 }
                                Item { Layout.fillWidth: true; Layout.preferredWidth: 0 }
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: (backend.threads, panel.whoOf(needRow.item)) + " · " + schedule.ago(needRow.item.created || 0, panel.now)
                                color: Ui.muted; font.pixelSize: Ui.fontSmall
                                elide: Text.ElideRight
                            }
                        }
                        // the Dashboard's Answer pill: everything is answered in the Needs you sheet
                        Rectangle {
                            radius: Ui.smallRadius
                            color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.14)
                            border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.45)
                            implicitWidth: pillText.implicitWidth + 16
                            implicitHeight: 22
                            Text {
                                id: pillText
                                anchors.centerIn: parent
                                textFormat: Text.PlainText
                                text: needRow.look.action
                                color: Ui.accentInk; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold
                            }
                        }
                        ToolTip.visible: needRow.lit && needTitle.truncated
                        ToolTip.text: needRow.title
                        ToolTip.delay: 600
                    }
                }
            }

            // ---- Work: what the agents did, one row each (those that need the user are above) ----
            GlanceSection {
                id: workSec
                objectName: "overviewWork"
                Layout.fillWidth: true
                visible: panel.withWork
                title: qsTr("Work")
                icon: "list-checks"
                tint: Ui.accent
                count: panel.workCounts.new
                badge: qsTr("%1 new").arg(count)
                linkText: qsTr("Open")
                onLinkClicked: panel.openWork()
                empty: panel.cards.length === 0 && panel.pendingRows.length === 0
                emptyText: qsTr("No agents yet. The coordinator starts them when work can run side by side.")
                Repeater {
                    model: KeyedModel { key: "id"; rows: panel.workRows.slice(0, panel.workCap) }
                    delegate: GlanceRow {
                        id: workRow
                        objectName: "overviewWorkRow"
                        required property var modelData
                        readonly property var c: modelData
                        readonly property bool busy: c.group === "working"
                        readonly property var glyph: Ui.workGlyph(c)
                        readonly property int ready: c.pulls.filter(p => p.ready).length
                        readonly property string title: c.title
                        width: parent ? parent.width : 0
                        accessibleName: title + (c.new ? ", " + Ui.workNew(c.new_kind) : "") + (c.outcome ? ", " + c.outcome : "") + (ready ? ", " + qsTr("%1 to merge").arg(ready) : "")
                        onTapped: panel.openWorkCard(c.id)
                        Item {
                            Layout.preferredWidth: 14; Layout.preferredHeight: 14
                            StatusLamp { anchors.centerIn: parent; visible: workRow.busy; status: "running" }
                            Icon { anchors.centerIn: parent; visible: !workRow.busy; name: workRow.glyph.icon; size: 14; color: Ui.ink(workRow.glyph.tint) }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Text {
                                    id: workTitle
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: Math.ceil(implicitWidth)
                                    textFormat: Text.PlainText
                                    text: workRow.title
                                    color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.Medium
                                    elide: Text.ElideRight
                                }
                                NewDot { objectName: "overviewWorkNew"; visible: workRow.c.new }
                                Item { Layout.fillWidth: true; Layout.preferredWidth: 0 }
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: text !== ""
                                textFormat: Text.PlainText // (the agent's words)
                                text: Ui.workLine(workRow.c)
                                color: Ui.muted; font.pixelSize: Ui.fontSmall
                                elide: Text.ElideRight
                            }
                        }
                        Row {
                            visible: workRow.ready > 0
                            spacing: 4
                            Icon { anchors.verticalCenter: parent.verticalCenter; name: "git-merge"; size: 12; color: Ui.ink(Ui.ok) }
                            Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: qsTr("%1 to merge").arg(workRow.ready); color: Ui.ink(Ui.ok); font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold }
                        }
                        WorkPic {
                            visible: !workRow.busy && workRow.ready === 0 && workRow.c.proof.length > 0
                            Layout.preferredWidth: 46; Layout.preferredHeight: 29
                            media: workRow.c.proof[0] || ({})
                            interactive: false
                        }
                        ColumnLayout {
                            visible: workRow.busy
                            spacing: 3
                            RowLayout {
                                Layout.alignment: Qt.AlignRight
                                spacing: 5
                                AgentState { wordOnly: true; agentState: "working" }
                                ResourceKinds { visible: backend.resourcesSupported && ks.length > 0; summary: (backend.threads, backend.threadRow(workRow.c.id).resources) || [] }
                            }
                            RowLayout {
                                Layout.alignment: Qt.AlignRight
                                visible: !!workRow.c.steps
                                spacing: 5
                                Meter { Layout.preferredWidth: 36; implicitHeight: 3; share: workRow.c.steps ? workRow.c.steps.done / Math.max(1, workRow.c.steps.total) : 0 }
                                Text { textFormat: Text.PlainText; text: workRow.c.steps ? workRow.c.steps.done + "/" + workRow.c.steps.total : ""; color: Ui.muted; font.pixelSize: Ui.fontSmall - 1; font.family: Ui.mono }
                            }
                        }
                        ToolTip.visible: workRow.lit && workTitle.truncated
                        ToolTip.text: workRow.title
                        ToolTip.delay: 600
                    }
                }
                Repeater {
                    model: KeyedModel { key: "key"; rows: panel.withWork ? panel.pendingRows : [] }
                    delegate: GlanceRow {
                        id: waitRow
                        objectName: "overviewPendingRow"
                        required property var modelData
                        width: parent ? parent.width : 0
                        actionable: false
                        accessibleName: qsTr("%1, waiting for a free agent slot").arg(modelData.role)
                        Icon { name: "circle-dashed"; size: 14; color: Ui.muted }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: waitRow.modelData.role; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.Medium; elide: Text.ElideRight }
                            Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: (waitRow.modelData.task || "").trim().split("\n")[0]; color: Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight }
                        }
                        Text { textFormat: Text.PlainText; text: qsTr("waiting · %1").arg(schedule.ago(waitRow.modelData.created || 0, panel.now)); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1 }
                        ToolTip.visible: lit
                        ToolTip.text: qsTr("Waiting for a free agent slot. Drop it from the sidebar.")
                        ToolTip.delay: 600
                    }
                }
                Text {
                    objectName: "overviewWorkRest"
                    readonly property int more: Math.max(0, panel.workRows.length - panel.workCap)
                    readonly property int earlier: panel.cards.filter(c => c.group === "earlier").length
                    visible: text !== ""
                    leftPadding: 8; topPadding: 4; bottomPadding: 4
                    textFormat: Text.PlainText
                    text: [more > 0 ? qsTr("%1 more").arg(more) : "", earlier > 0 ? qsTr("%1 earlier, already seen").arg(earlier) : ""].filter(x => x).join(" · ")
                          || (panel.workRows.length + panel.pendingRows.length === 0 ? qsTr("Nothing else under way.") : "")
                    color: Ui.muted; font.pixelSize: Ui.fontSmall
                }
            }

            // ---- Agents ----
            GlanceSection {
                id: agentsSec
                objectName: "overviewAgents"
                Layout.fillWidth: true
                visible: !panel.withWork
                title: qsTr("Agents")
                icon: "bot"
                tint: Ui.accent
                count: panel.agentRows.length
                linkText: panel.agentRows.length <= panel.agentCap ? "" : panel.showAllAgents ? qsTr("Show fewer") : qsTr("Show all")
                linkIcon: panel.showAllAgents ? "chevron-up" : "chevron-down"
                link.objectName: "overviewAgentsMore"
                onLinkClicked: panel.showAllAgents = !panel.showAllAgents
                empty: panel.agentRows.length === 0
                emptyText: qsTr("No agents yet. The coordinator starts them when work can run side by side.")
                Repeater {
                    model: KeyedModel { key: "key"; rows: panel.showAllAgents ? panel.agentRows : panel.agentRows.slice(0, panel.agentCap) }
                    delegate: GlanceRow {
                        id: agentRow
                        required property var modelData
                        readonly property var r: modelData
                        readonly property bool pending: r.type === "pending"
                        readonly property var t: r.t || ({}) // (the chat as the list read it: no lookup per row)
                        // (re-read per helperRev: a todo_update repaints the step and the meter in place)
                        readonly property var h: pending ? ({ total: 0, done: 0, current: "", stage: "", subject: "" }) : (backend.helperRev, backend.helper(r.id))
                        readonly property string shownState: !pending && r.st === "working" && t.status === "starting" ? "starting" : r.st
                        readonly property color tint: pending ? Ui.muted : ({ working: Ui.accent, needs: Ui.bad, queued: Ui.warn, done: Ui.ok, error: Ui.bad })[r.st] || Ui.muted
                        readonly property string title: pending ? r.role : (backend.chatTitle(r.id) || qsTr("Agent"))
                        readonly property string detail: {
                            if (pending) return (r.task || "").trim().split("\n")[0]
                            if (h.current) return h.current
                            if (h.stage) return h.stage + (h.subject ? " · " + h.subject : "")
                            if (r.st === "needs") return qsTr("Waiting for you")
                            if (shownState === "starting") return Ui.startLabel(t.start)
                            if (r.st === "queued") return (t.pending || 0) === 1 ? qsTr("1 message waiting") : qsTr("%1 messages waiting").arg(t.pending || 0)
                            if (r.st === "working") return ""
                            return qsTr("last message %1 ago").arg(schedule.ago(t.updated || 0, panel.now))
                        }
                        objectName: pending ? "overviewPendingRow" : "overviewAgentRow"
                        width: parent ? parent.width : 0
                        implicitHeight: 42
                        actionable: !pending
                        accessibleName: pending ? qsTr("%1, waiting for a free agent slot").arg(title)
                                      : h.total > 0 ? qsTr("%1, %2, %3 of %4").arg(title).arg(wordState.word).arg(h.done).arg(h.total)
                                      : qsTr("%1, %2").arg(title).arg(wordState.word)
                        onTapped: backend.selectThread(r.id)
                        Item {
                            Layout.preferredWidth: 14; Layout.preferredHeight: 14
                            Layout.alignment: Qt.AlignVCenter
                            AgentState { anchors.centerIn: parent; visible: !agentRow.pending; compact: true; agentState: agentRow.shownState }
                            Icon { anchors.centerIn: parent; visible: agentRow.pending; name: "circle-dashed"; size: 14; color: Ui.muted }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 5
                                Icon { visible: !agentRow.pending && !!agentRow.t.consult; name: "messages-square"; size: 13; color: Ui.muted }
                                Text {
                                    id: agentTitle
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: agentRow.title
                                    color: agentRow.pending ? Ui.muted : Ui.strong
                                    font.pixelSize: Ui.fontSmall + 1; font.weight: Font.Medium
                                    elide: Text.ElideRight
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: text !== ""
                                textFormat: Text.PlainText // (the agent's plan, its words)
                                text: agentRow.detail
                                color: Ui.muted; font.pixelSize: Ui.fontSmall
                                elide: Text.ElideRight
                            }
                        }
                        ColumnLayout {
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 3
                            RowLayout { // the state word, and what it runs beside it
                                Layout.alignment: Qt.AlignRight
                                spacing: 5
                                AgentState {
                                    id: wordState
                                    visible: !agentRow.pending
                                    wordOnly: true
                                    agentState: agentRow.shownState
                                }
                                ResourceKinds { visible: !agentRow.pending && backend.resourcesSupported && ks.length > 0; summary: (backend.threads, backend.threadRow(agentRow.r.id).resources) || [] }
                            }
                            Text {
                                Layout.alignment: Qt.AlignRight
                                visible: agentRow.pending
                                textFormat: Text.PlainText
                                text: qsTr("waiting · %1").arg(schedule.ago(agentRow.r.created || 0, panel.now))
                                color: Ui.muted; font.pixelSize: Ui.fontSmall - 1
                            }
                            RowLayout {
                                Layout.alignment: Qt.AlignRight
                                visible: agentRow.h.total > 0
                                spacing: 5
                                Meter {
                                    Layout.preferredWidth: 36
                                    implicitHeight: 3
                                    share: agentRow.h.total ? agentRow.h.done / agentRow.h.total : 0
                                    fill: agentRow.tint
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    text: agentRow.h.done + "/" + agentRow.h.total
                                    color: Ui.muted; font.pixelSize: Ui.fontSmall - 1; font.family: Ui.mono
                                }
                            }
                        }
                        ToolTip.visible: agentRow.lit && (agentRow.pending || agentTitle.truncated)
                        ToolTip.text: agentRow.pending ? qsTr("Waiting for a free agent slot. Drop it from the sidebar.") : agentRow.title
                        ToolTip.delay: 600
                    }
                }
            }

            // ---- Pull requests ----
            GlanceSection {
                id: pullsSec
                objectName: "overviewPulls"
                Layout.fillWidth: true
                visible: !panel.withWork
                title: qsTr("Pull requests")
                icon: "git-pull-request"
                tint: panel.pulls.some(pr => Ui.prTrouble(pr)) ? Ui.bad : Ui.ok
                count: panel.pulls.length
                linkText: qsTr("All")
                linkTip: panel.pullsElsewhere === 0 ? "" : panel.pullsElsewhere === 1 ? qsTr("1 open elsewhere in the project")
                                                                                      : qsTr("%1 open elsewhere in the project").arg(panel.pullsElsewhere)
                onLinkClicked: panel.openPulls()
                empty: panel.pulls.length === 0
                emptyText: qsTr("No open pull requests. Agents open a draft when their work is ready.")
                Repeater {
                    model: KeyedModel { key: "repo,number"; rows: panel.pulls.slice(0, 3) }
                    delegate: GlanceRow {
                        id: prRow
                        objectName: "overviewPullRow"
                        required property var modelData
                        readonly property var pr: modelData
                        readonly property var look: Ui.prLook(pr.state, pr.draft)
                        readonly property var glyph: Ui.prGlyph(pr)
                        readonly property string title: pr.title || qsTr("Untitled request") // (as the Pull requests view)
                        // Right (Left, mirrored) moves the keyboard to its chat button
                        property bool chatKey: false
                        onActiveFocusChanged: if (!activeFocus) chatKey = false
                        readonly property bool rtl: Qt.application.layoutDirection === Qt.RightToLeft
                        Keys.onPressed: (event) => {
                            if (event.key === (rtl ? Qt.Key_Left : Qt.Key_Right) && (pr.thread_id || "") !== "") { chatKey = true; event.accepted = true }
                            else if (event.key === (rtl ? Qt.Key_Right : Qt.Key_Left)) { chatKey = false; event.accepted = true }
                            else if (chatKey && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space)) {
                                backend.selectThread(pr.thread_id)
                                event.accepted = true
                            }
                        }
                        width: parent ? parent.width : 0
                        accessibleName: prRow.title + ", " + prRow.pr.repo + " #" + prRow.pr.number + (prRow.glyph ? ", " + prRow.glyph.word : "") + (prRow.pr.draft ? ", " + qsTr("Draft") : "")
                        onTapped: panel.openPull(pr)
                        Icon { name: prRow.look.icon; size: 15; color: Ui.ink(prRow.look.tint) }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                id: prTitle
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: prRow.title
                                color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.Medium
                                elide: Text.ElideRight
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 5
                                Text {
                                    textFormat: Text.PlainText
                                    text: prRow.pr.repo + " #" + prRow.pr.number
                                    color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                                    elide: Text.ElideRight
                                    Layout.maximumWidth: prRow.width * 0.45
                                }
                                Icon { visible: !!prRow.glyph; name: prRow.glyph ? prRow.glyph.icon : ""; size: 12; color: prRow.glyph ? Ui.ink(prRow.glyph.tint) : Ui.muted }
                                Text {
                                    visible: !!prRow.glyph
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: prRow.glyph ? prRow.glyph.word : ""
                                    color: prRow.glyph ? Ui.ink(prRow.glyph.tint) : Ui.muted
                                    font.pixelSize: Ui.fontSmall
                                    elide: Text.ElideRight
                                }
                                Item { visible: !prRow.glyph; Layout.fillWidth: true }
                            }
                        }
                        // the Draft tag; on hover or focus it gives way to the agent's chat
                        Item {
                            readonly property bool swap: (prRow.lit || prRow.activeFocus) && (prRow.pr.thread_id || "") !== ""
                            visible: prRow.pr.draft || swap
                            implicitWidth: swap ? 28 : draftTag.implicitWidth
                            implicitHeight: 28
                            Tag { id: draftTag; anchors.centerIn: parent; visible: !parent.swap; text: qsTr("Draft"); tone: Ui.muted }
                            IconButton {
                                objectName: "overviewPullChat"
                                anchors.centerIn: parent
                                visible: parent.swap
                                icon: "message-square"
                                iconSize: 14
                                active: prRow.chatKey
                                tip: qsTr("Open the agent's chat")
                                onClicked: backend.selectThread(prRow.pr.thread_id)
                            }
                        }
                        ToolTip.visible: prRow.lit && prTitle.truncated
                        ToolTip.text: prRow.title
                        ToolTip.delay: 600
                    }
                }
            }

            // ---- Resources: what runs beside this chat's tree (its agents' Docker…), the worst first ----
            GlanceSection {
                id: resSec
                objectName: "overviewResources"
                Layout.fillWidth: true
                visible: backend.resourcesSupported
                title: qsTr("Resources")
                icon: "container"
                tint: panel.resources.some(r => r.state === "failed") ? Ui.warn : Ui.accent
                count: panel.resources.length
                linkText: qsTr("All")
                linkTip: qsTr("Everything the project's agents run and keep: Project settings → Docker & devices")
                onLinkClicked: backend.openProjectSettings(backend.projectId, "resources")
                empty: panel.resources.length === 0
                emptyText: qsTr("Nothing extra is running.")
                Repeater {
                    model: KeyedModel { key: "id"; rows: panel.resources.slice(0, 3) }
                    delegate: GlanceRow {
                        id: resRow
                        objectName: "overviewResourceRow"
                        required property var modelData
                        readonly property var res: modelData
                        readonly property string title: res.thread_id === panel.root ? qsTr("Coordinator") : (backend.chatTitle(res.thread_id) || qsTr("an agent"))
                        width: parent ? parent.width : 0
                        implicitHeight: 28
                        accessibleName: qsTr("%1, %2, %3").arg(Res.kindName(res.kind)).arg(title).arg(panel.resWord(res))
                        onTapped: panel.openResources(res.thread_id)
                        Icon { name: Res.kindIcon(resRow.res.kind); size: 14; color: resRow.res.state === "failed" ? Ui.ink(Ui.warn) : Ui.ink(Ui.accent) }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: resRow.title
                            color: Ui.text; font.pixelSize: Ui.fontSmall + 1
                            elide: Text.ElideRight
                        }
                        Text {
                            textFormat: Text.PlainText
                            // the state word (no uptime: the row stays still), and the memory it holds
                            text: [panel.resWord(resRow.res),
                                   Res.memUsed(resRow.res) > 0 ? Res.bytes(Res.memUsed(resRow.res)) : ""].filter(x => x).join(" · ")
                            color: resRow.res.state === "failed" ? Ui.ink(Ui.warn) : Ui.muted
                            font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                        }
                        ToolTip.visible: resRow.lit
                        // (read as the pointer comes: when it stops is counted from now, not from when the panel was made)
                        ToolTip.text: resRow.lit ? [Res.kindName(resRow.res.kind) + " · " + resRow.title, Res.holdLine(resRow.res),
                                                    Res.stopLine(resRow.res, Date.now() + backend.resourceOffset)].filter(x => x).join("\n") : ""
                        ToolTip.delay: 600
                    }
                }
            }

            // ---- Artifacts ----
            GlanceSection {
                id: artifactsSec
                objectName: "overviewArtifacts"
                Layout.fillWidth: true
                title: qsTr("Artifacts")
                icon: "layers"
                tint: Ui.accent
                count: backend.artifactsTotal
                linkText: qsTr("All %1").arg(backend.artifactsTotal)
                linkTip: qsTr("Every artifact of the project")
                onLinkClicked: panel.openArtifacts()
                empty: panel.artifacts.length === 0
                emptyText: qsTr("No artifacts yet. Plans, documents and designs the agents write show here, newest first.")
                Repeater {
                    model: KeyedModel { key: "id"; rows: panel.artifacts }
                    delegate: GlanceRow {
                        id: artRow
                        objectName: "overviewArtifactRow"
                        required property var modelData
                        readonly property var a: modelData
                        readonly property bool coming: panel.openingArtifact === a.id
                        readonly property string when: schedule.ago(a.updated || 0, panel.now)
                        width: parent ? parent.width : 0
                        implicitHeight: 28
                        accessibleName: a.title
                        onTapped: backend.openArtifact(a.id, 0, false, true)
                        Icon { name: artRow.coming ? "loader" : Ui.artifactIcon(artRow.a.kind); size: 14; color: Ui.ink(Ui.accent) }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText // (an agent's title)
                            text: artRow.a.title
                            color: Ui.text; font.pixelSize: Ui.fontSmall + 1
                            elide: Text.ElideRight
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: ((artRow.a.version || 1) > 1 ? qsTr("v%1 · ").arg(artRow.a.version) : "") + artRow.when
                            color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                        }
                        ToolTip.visible: artRow.lit
                        ToolTip.text: qsTr("%1 · version %2 · updated %3 ago").arg(artRow.a.kind).arg(artRow.a.version || 1).arg(artRow.when)
                        ToolTip.delay: 600
                    }
                }
            }
            Item { Layout.preferredHeight: 8 }
        }
    }
    // more below: a fade to the panel's colour
    Rectangle {
        anchors.left: flick.left; anchors.right: flick.right; anchors.bottom: parent.bottom
        height: 36
        visible: flick.contentY + flick.height < flick.contentHeight - 1
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(Ui.sidebar.r, Ui.sidebar.g, Ui.sidebar.b, 0) }
            GradientStop { position: 1; color: Ui.sidebar }
        }
    }
}
