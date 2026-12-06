import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The Dashboard: one overview across projects — who is working, what needs you, tasks in
// flight, machines, automations, pull requests and today's numbers. Opened from the sidebar
// entry or Ctrl+Shift+H; it stands in place of the chat, and selecting any chat leaves it.
// Every number here comes from what the server already answers (threads, inbox, automations,
// machines, /usage, per-project pulls); the todo steps fan out GET /threads/{id} per active
// chat (backend.loadDashboardTodos) and stay live from the stream's todo_update events.
Rectangle {
    id: page
    objectName: "dashboardPage"
    color: Ui.bg
    focus: true
    signal openInbox()
    // A row or "open chat →": Main closes the page and selects the chat (selectThread alone
    // does nothing for the chat already selected, so the page would stay over it).
    signal openChat(string threadId)
    readonly property alias scopePopup: scopeMenu // (the test opens and watches the scope menu through it)

    // "" every project, else a project id: the scope chip filters every widget.
    property string scope: ""
    property var now: Date.now()
    Timer { interval: 30000; repeat: true; running: page.visible; onTriggered: page.now = Date.now() }

    // ---- data ----
    readonly property var allChats: backend.rawThreads.filter(t => t.id && !t.archived)
    readonly property var chats: scope === "" ? allChats : allChats.filter(t => t.project_id === scope)
    readonly property var inbox: backend.inbox.filter(i => scope === "" || i.project_id === scope)
    readonly property var autos: backend.automations.filter(a => scope === "" || a.project_id === scope)
    readonly property real dayStart: new Date(page.now).setHours(0, 0, 0, 0)

    // The sidebar's order of states, from the backend's one rule (Backend::stateOf).
    function stateOf(t) { return backend.chatState(t.id) }
    function projectName(pid) {
        const p = backend.projects.find(x => x.id === pid)
        return p ? (p.name || p.id) : pid
    }
    function fmtTokens(n) {
        if (n >= 1e6) return (n / 1e6).toLocaleString(Qt.locale(), 'f', 2) + "M"
        if (n >= 1e3) return Math.round(n / 1e3).toLocaleString(Qt.locale(), 'f', 0) + "K"
        return Number(n).toLocaleString(Qt.locale(), 'f', 0)
    }
    function fmtCost(c) { return "$" + Number(c).toLocaleString(Qt.locale(), 'f', 2) }
    function fmtTime(ms) { return new Date(ms).toLocaleTimeString(Qt.locale(), Locale.ShortFormat) }
    function fmtBytes(bytes) { return Ui.fileSize(bytes) }
    // An inbox row's one line: a question's first line (its body is prose), an approval's
    // action (its body is the approval JSON the Inbox popup renders).
    function inboxTitle(item) {
        if (item.kind !== "approval")
            return (item.body || "").split("\n")[0]
        let action = ""
        try { action = (JSON.parse(item.body || "{}") || {}).action || "" } catch (e) { action = "" }
        if (action === "")
            return qsTr("Approval")
        const names = ({ push: qsTr("push"), pr: qsTr("pull request"), pull_request: qsTr("pull request"),
                         automation_save: qsTr("an automation"), automation_failed: qsTr("a failed automation"),
                         automations_paused: qsTr("paused automations"), bootstrap_save: qsTr("the bootstrap script"),
                         mcp_call: qsTr("a tool call") })
        return qsTr("Approval · %1").arg(names[action] || action)
    }
    function checksShort(state) {
        return ({ passing: qsTr("passing"), failing: qsTr("failing"), pending: qsTr("running"), none: qsTr("no checks") })[state] || ""
    }

    readonly property var workingChats: chats.filter(t => stateOf(t) === "working")
    readonly property var needsChats: chats.filter(t => stateOf(t) === "needs")
    readonly property var queuedChats: chats.filter(t => stateOf(t) === "queued")
    readonly property var idleChats: chats.filter(t => stateOf(t) === "idle")
    readonly property int doneToday: chats.filter(t => t.status === "done" && (t.updated || 0) >= page.dayStart).length
    // (the board above is per scope; the Today card below is server-wide like its tokens,
    //  cost and machines neighbours — one convention per widget, not per number)
    readonly property int doneTodayAll: allChats.filter(t => t.status === "done" && (t.updated || 0) >= page.dayStart).length
    readonly property var activeChats: workingChats.concat(needsChats).concat(queuedChats)
    readonly property var finishedToday: chats.filter(t => t.status === "done" && (t.updated || 0) >= page.dayStart)
                                              .sort((a, b) => (b.updated || 0) - (a.updated || 0))
    // (re-read per helperRev: a todo_update or a finished step repaints the rows)
    readonly property var inFlight: {
        const rev = backend.helperRev
        return chats.filter(t => { const h = backend.helper(t.id); return h.total > 0 && h.done < h.total })
    }
    readonly property var board: [
        { n: workingChats.length, label: qsTr("working"), icon: "", kind: "working" },
        { n: needsChats.length, label: qsTr("need you"), icon: "circle-alert", kind: "needs" },
        { n: queuedChats.length, label: qsTr("queued"), icon: "clock", kind: "queued" },
        { n: idleChats.length, label: qsTr("idle"), icon: "circle", kind: "idle" },
        { n: doneToday, label: qsTr("done today"), icon: "circle-check", kind: "done" }
    ]

    // ---- fetched on open, on the scope change and on the refresh chip ----
    property var usage: []
    property var pulls: []
    property var machUsage: ({})
    property int refreshGen: 0
    function refresh() {
        const gen = ++refreshGen
        page.now = Date.now()
        backend.request("GET", "/usage?days=1", null, (e, r) => { if (!e) page.usage = r || [] })
        const ps = scope === "" ? backend.projects : backend.projects.filter(p => p.id === scope)
        if (!ps.length) page.pulls = [] // (no projects: no pull requests, but machines still report)
        const acc = []
        let left = ps.length
        ps.forEach(p => backend.request("GET", "/projects/" + p.id + "/pulls", null, (e2, r2) => {
            if (!e2) (r2 || []).forEach(x => { const y = Object.assign({}, x); y.project_id = p.id; acc.push(y) })
            if (gen !== refreshGen) return // (a newer refresh counts its own replies)
            if (--left === 0) page.pulls = acc
        }))
        if (!backend.machines.length) return
        const mu = {}
        let mleft = backend.machines.length
        backend.machines.forEach(m => backend.request("GET", "/machines/" + encodeURIComponent(m.id) + "/usage", null, (e3, r3) => {
            if (!e3) mu[m.id] = r3
            if (gen !== refreshGen) return // (a newer refresh counts its own replies)
            if (--mleft === 0) page.machUsage = mu
        }))
    }
    onVisibleChanged: if (visible) { refresh(); backend.loadDashboardTodos(); forceActiveFocus() }
    // Escape cancels the scope menu first; with no menu open the window's shortcut closes
    // the page (the shortcut stands aside while the menu shows, via popupOpen).
    Keys.onEscapePressed: event => {
        if (scopeMenu.visible) { scopeMenu.close(); event.accepted = true }
    }
    onScopeChanged: refresh()

    readonly property real todayCost: usage.reduce((s, u) => s + (u.cost || 0), 0)
    readonly property int todayIn: usage.reduce((s, u) => s + (u.input || 0), 0)
    readonly property int todayOut: usage.reduce((s, u) => s + (u.output || 0), 0)
    readonly property int todayReq: usage.reduce((s, u) => s + (u.requests || 0), 0)
    readonly property int chatsToday: allChats.filter(t => (t.created || 0) >= page.dayStart).length

    // ---- the look: Omarchy's, from the live theme ----
    // Corners follow Hyprland's rounding (sharp on Omarchy's default), numbers and labels are
    // set in the monospace face, and each state keeps its one colour everywhere on the page.
    readonly property int r: Ui.radius
    readonly property int rs: Math.min(4, Ui.radius)
    function tint(kind) {
        return ({ working: Ui.accent, needs: Ui.bad, queued: Ui.warn, idle: Ui.muted, done: Ui.ok })[kind] || Ui.muted
    }
    function soft(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }
    readonly property string greeting: {
        const h = new Date(page.now).getHours()
        return h < 5 ? qsTr("Working late") : h < 12 ? qsTr("Good morning") : h < 18 ? qsTr("Good afternoon") : qsTr("Good evening")
    }

    // ---- pieces shared by the widgets ----
    component Card: Rectangle {
        id: card
        default property alias content: body.data
        property string title: ""
        property string icon: ""
        property string more: ""
        property string count: "" // a small number beside the title
        property color accent: Ui.accent
        signal moreClicked()
        color: Ui.surface
        border.color: Ui.line
        radius: page.r
        clip: true // (a full team or a long PR list must not push the card out of its row)
        // (the content is anchored, so the card carries its own implicit size: a layout
        //  asking for height gets the content's, not zero)
        implicitWidth: 320
        implicitHeight: head.height + body.implicitHeight + 30
        Item {
            id: head
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            height: 44
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14; anchors.rightMargin: 14
                spacing: 9
                Rectangle {
                    Layout.preferredWidth: 24; Layout.preferredHeight: 24
                    radius: page.rs
                    color: page.soft(card.accent, 0.14)
                    Icon { anchors.centerIn: parent; name: card.icon; size: 14; color: card.accent }
                }
                Text {
                    textFormat: Text.PlainText
                    text: card.title
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                }
                Rectangle {
                    visible: card.count !== "" && card.count !== "0"
                    radius: page.rs
                    color: page.soft(card.accent, 0.16)
                    implicitWidth: countText.implicitWidth + 10
                    implicitHeight: 18
                    Text {
                        id: countText
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: card.count
                        color: card.accent
                        font.pixelSize: Ui.fontSmall; font.family: Ui.mono; font.weight: Font.DemiBold
                    }
                }
                Item { Layout.fillWidth: true }
                Text {
                    visible: card.more !== ""
                    textFormat: Text.PlainText
                    text: card.more
                    color: moreHover.hovered ? Ui.strong : Ui.muted
                    font.pixelSize: Ui.fontSmall
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: card.moreClicked() }
                }
            }
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: Ui.line }
        }
        ColumnLayout {
            anchors.left: parent.left; anchors.right: parent.right
            anchors.top: head.bottom; anchors.bottom: parent.bottom
            anchors.margins: 8; anchors.topMargin: 8
            spacing: 0
            // (the height is bound, not left to the layout's stretch: a ColumnLayout body
            // inside this anchored one kept its implicit height and the rows never showed)
            ColumnLayout { id: body; Layout.fillWidth: true; spacing: 2 }
            // (a stretched card — rows equalise heights — keeps its content at the top)
            Item { Layout.fillHeight: true }
        }
    }
    // A row of a card: hover lights it, a tap acts.
    component Row_: Rectangle {
        id: rowItem
        default property alias content: rowBox.data
        signal tapped()
        Layout.fillWidth: true
        implicitHeight: 44
        radius: page.rs
        color: rowHover.hovered ? Ui.selection : "transparent"
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        RowLayout { id: rowBox; anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8; spacing: 10 }
        HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: rowItem.tapped() }
    }
    component Chip: Rectangle {
        id: chip
        default property alias content: row.data
        property string icon: ""
        radius: page.rs
        implicitWidth: row.implicitWidth + 22
        implicitHeight: 30
        color: chipHover.hovered ? Ui.raised : Ui.surface
        border.color: chipHover.hovered ? page.soft(Ui.accent, 0.6) : Ui.line
        Behavior on border.color { ColorAnimation { duration: Ui.fast } }
        RowLayout {
            id: row
            anchors.centerIn: parent
            spacing: 7
            Icon { visible: chip.icon !== ""; name: chip.icon; size: 13; color: Ui.muted }
        }
        HoverHandler { id: chipHover; cursorShape: Qt.PointingHandCursor }
    }
    // A small label in a tinted box: a role, a project, a state.
    component Tag: Rectangle {
        property string text: ""
        property color tone: Ui.muted
        property bool mono: false
        radius: page.rs
        color: page.soft(tone, 0.14)
        implicitWidth: tagText.implicitWidth + 12
        implicitHeight: 20
        Text {
            id: tagText
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: parent.text
            color: parent.tone
            font.pixelSize: Ui.fontSmall; font.family: parent.mono ? Ui.mono : font.family
        }
    }
    // A thin meter: share filled, in a colour.
    component Meter: Rectangle {
        property real share: 0
        property color fill: Ui.accent
        implicitHeight: 4
        radius: Math.min(2, page.rs)
        color: page.soft(Ui.muted, 0.22)
        Rectangle {
            width: parent.width * Math.max(0, Math.min(1, parent.share))
            height: parent.height; radius: parent.radius
            color: parent.fill
            Behavior on width { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
        }
    }
    component Empty: ColumnLayout {
        property string text: qsTr("Nothing here yet")
        property string icon: "circle-dashed"
        Layout.fillWidth: true
        Layout.topMargin: 14; Layout.bottomMargin: 14
        spacing: 6
        Icon { Layout.alignment: Qt.AlignHCenter; name: parent.icon; size: 18; color: page.soft(Ui.muted, 0.7) }
        Text {
            Layout.alignment: Qt.AlignHCenter
            textFormat: Text.PlainText
            text: parent.text
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
        }
    }
    component Stat: ColumnLayout {
        property string value: ""
        property string label: ""
        property color tone: Ui.strong
        spacing: 2
        Text { textFormat: Text.PlainText; text: value; color: tone; font.pixelSize: 22; font.family: Ui.mono; font.weight: Font.Bold }
        Text { textFormat: Text.PlainText; text: label; color: Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight; Layout.fillWidth: true }
    }

    // a faint wash of the accent behind the header
    Rectangle {
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        height: 260
        gradient: Gradient {
            GradientStop { position: 0; color: page.soft(Ui.accent, 0.07) }
            GradientStop { position: 1; color: "transparent" }
        }
    }

    // (the page grows with its content — a long team or a long pull list scrolls — inside a
    // Flickable, instead of fighting a ColumnLayout's stretch for room)
    Flickable {
        id: scroll
        objectName: "dashScroll"
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: rootCol.implicitHeight + 48
        ColumnLayout {
            id: rootCol
            width: scroll.width - 56
            x: 28; y: 24
            spacing: 14

        // ---- header ----
        RowLayout {
            Layout.fillWidth: true
            Layout.bottomMargin: 4
            spacing: 12
            ColumnLayout {
                spacing: 3
                Text {
                    textFormat: Text.PlainText
                    text: new Date(page.now).toLocaleDateString(Qt.locale(), "dddd · d MMMM").toUpperCase()
                    color: Ui.accent
                    font.pixelSize: Ui.fontSmall; font.family: Ui.mono; font.letterSpacing: 1.2
                }
                Text { textFormat: Text.PlainText; text: qsTr("Dashboard"); color: Ui.strong; font.pixelSize: 26; font.weight: Font.Bold }
                Text {
                    textFormat: Text.PlainText
                    text: page.needsChats.length > 0
                          ? qsTr("%1. %2 waiting on you, %3 at work.").arg(page.greeting).arg(page.needsChats.length).arg(page.workingChats.length)
                          : page.workingChats.length > 0
                            ? qsTr("%1. %2 at work, nothing waiting on you.").arg(page.greeting).arg(page.workingChats.length)
                            : qsTr("%1. All quiet.").arg(page.greeting)
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
            }
            Item { Layout.fillWidth: true }
            Chip {
                objectName: "scopeChip"
                Layout.alignment: Qt.AlignBottom
                icon: "layers"
                TapHandler { onTapped: scopeMenu.open() }
                Text { textFormat: Text.PlainText; text: page.scope === "" ? qsTr("All projects") : page.projectName(page.scope); color: Ui.text; font.pixelSize: Ui.fontSmall + 1 }
                Icon { name: "chevron-down"; size: 13; color: Ui.muted }
            }
            Chip {
                Layout.alignment: Qt.AlignBottom
                TapHandler { onTapped: page.refresh() }
                HoverHandler { id: refreshHover }
                ToolTip.visible: refreshHover.hovered; ToolTip.text: qsTr("Reload the dashboard"); ToolTip.delay: 500
                Icon { name: "refresh-cw"; size: 13; color: Ui.muted }
                Text { textFormat: Text.PlainText; text: page.fmtTime(page.now); color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono }
            }
        }

        // ---- status board ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Repeater {
                model: page.board
                delegate: Rectangle {
                    id: tile
                    required property var modelData
                    readonly property color tone: page.tint(modelData.kind)
                    readonly property bool lit: modelData.n > 0
                    objectName: "tile-" + modelData.kind
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    implicitHeight: tileCol.implicitHeight + 30
                    radius: page.r
                    clip: true
                    color: lit ? page.soft(tone, modelData.kind === "needs" ? 0.10 : 0.06) : Ui.surface
                    border.color: lit && modelData.kind === "needs" ? page.soft(tone, 0.55) : Ui.line
                    // the state's colour along the top edge, full when there's something in it
                    // (the top 3px of a copy of the tile, so it follows rounded corners: clip
                    //  cuts to the bounding box, and a square strip would poke out past them)
                    Item {
                        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                        height: 3
                        clip: true
                        Rectangle {
                            width: tile.width; height: tile.height
                            radius: tile.radius
                            color: tile.lit ? tile.tone : page.soft(Ui.muted, 0.3)
                        }
                    }
                    ColumnLayout {
                        id: tileCol
                        anchors.left: parent.left; anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: 1
                        anchors.leftMargin: 16; anchors.rightMargin: 16
                        spacing: 2
                        Text {
                            textFormat: Text.PlainText
                            text: tile.modelData.n
                            color: tile.lit ? Ui.strong : Ui.muted
                            font.pixelSize: 30; font.family: Ui.mono; font.weight: Font.Bold
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: tile.modelData.label
                            color: tile.lit ? tile.tone : Ui.muted
                            font.pixelSize: Ui.fontSmall; font.family: Ui.mono; font.letterSpacing: 0.6
                        }
                    }
                    Item {
                        anchors.right: parent.right; anchors.top: parent.top
                        anchors.rightMargin: 16; anchors.topMargin: 16
                        width: 18; height: 18
                        StatusLamp { anchors.centerIn: parent; visible: tile.modelData.kind === "working"; status: tile.lit ? "running" : "idle" }
                        Icon {
                            anchors.centerIn: parent
                            visible: tile.modelData.icon !== ""
                            name: tile.modelData.icon; size: 18
                            color: tile.lit ? tile.tone : page.soft(Ui.muted, 0.6)
                        }
                    }
                }
            }
        }

        // ---- middle: on it now | needs you, tasks, machines ----
        RowLayout {
            id: midRow
            Layout.fillWidth: true
            spacing: 12

            Card {
                id: onitCard
                objectName: "dashOnit"
                Layout.fillWidth: true
                Layout.fillHeight: true // (ends level with the column of cards beside it)
                title: qsTr("On it now")
                icon: "activity"
                count: String(page.activeChats.length)
                more: qsTr("open chat →")
                onMoreClicked: if (page.activeChats.length) page.openChat(page.activeChats[0].id)
                Empty { visible: page.activeChats.length === 0 && page.finishedToday.length === 0; text: qsTr("No agent at work"); icon: "bot" }
                Repeater {
                    model: page.activeChats.slice(0, 8)
                    delegate: Row_ {
                        id: onitRow
                        required property var modelData
                        readonly property var t: modelData
                        readonly property string st: page.stateOf(t)
                        readonly property var h: (backend.helperRev, backend.helper(t.id))
                        implicitHeight: h.total > 0 ? 58 : 50
                        onTapped: page.openChat(t.id)
                        // the state, in a column of its own so the rows line up
                        Item {
                            Layout.preferredWidth: 92
                            Layout.fillHeight: true
                            AgentState { anchors.verticalCenter: parent.verticalCenter; agentState: onitRow.st }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 3
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: backend.chatLabel(onitRow.t.id)
                                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: text !== ""
                                textFormat: Text.PlainText
                                text: onitRow.h.current !== "" ? onitRow.h.current
                                    : onitRow.h.stage !== "" ? onitRow.h.stage + (onitRow.h.subject !== "" ? " · " + onitRow.h.subject : "")
                                    : onitRow.st === "idle" ? qsTr("last message %1 ago").arg(schedule.ago(onitRow.t.updated || 0, page.now)) : ""
                                color: Ui.muted; font.pixelSize: Ui.fontSmall
                                elide: Text.ElideRight
                            }
                            Meter {
                                visible: onitRow.h.total > 0
                                Layout.fillWidth: true
                                Layout.maximumWidth: 260
                                Layout.topMargin: 2
                                implicitHeight: 3
                                share: onitRow.h.total ? onitRow.h.done / onitRow.h.total : 0
                                fill: page.tint(onitRow.st)
                            }
                        }
                        Tag { visible: (onitRow.t.role || "") !== ""; text: onitRow.t.role || ""; tone: Ui.agent }
                        Tag { text: page.projectName(onitRow.t.project_id); tone: Ui.link }
                        Text {
                            Layout.preferredWidth: 34
                            horizontalAlignment: Text.AlignRight
                            textFormat: Text.PlainText
                            text: schedule.ago(onitRow.t.updated || 0, page.now)
                            color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                        }
                    }
                }
                // what finished today, below what's at work (while there's room for it)
                RowLayout {
                    visible: page.finishedToday.length > 0 && page.activeChats.length < 8
                    Layout.fillWidth: true
                    Layout.topMargin: page.activeChats.length ? 10 : 2
                    Layout.leftMargin: 8; Layout.rightMargin: 8; Layout.bottomMargin: 2
                    spacing: 8
                    Text { textFormat: Text.PlainText; text: qsTr("finished today"); color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; font.letterSpacing: 0.6 }
                    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                }
                Repeater {
                    model: page.activeChats.length < 8 ? page.finishedToday.slice(0, 8 - page.activeChats.length) : []
                    delegate: Row_ {
                        id: doneRow
                        required property var modelData
                        readonly property var t: modelData
                        implicitHeight: 36
                        onTapped: page.openChat(t.id)
                        Item {
                            Layout.preferredWidth: 92
                            Layout.fillHeight: true
                            AgentState { anchors.verticalCenter: parent.verticalCenter; agentState: "done" }
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: backend.chatLabel(doneRow.t.id)
                            color: Ui.text; font.pixelSize: Ui.fontBody
                            elide: Text.ElideRight
                        }
                        Tag { visible: (doneRow.t.role || "") !== ""; text: doneRow.t.role || ""; tone: Ui.agent }
                        Tag { text: page.projectName(doneRow.t.project_id); tone: Ui.link }
                        Text {
                            Layout.preferredWidth: 34
                            horizontalAlignment: Text.AlignRight
                            textFormat: Text.PlainText
                            text: schedule.ago(doneRow.t.updated || 0, page.now)
                            color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                        }
                    }
                }
            }

            ColumnLayout {
                objectName: "dashRightCol"
                Layout.preferredWidth: 400
                Layout.maximumWidth: 400
                Layout.fillHeight: true
                spacing: 12

                Card {
                    Layout.fillWidth: true
                    title: qsTr("Needs you")
                    icon: "inbox"
                    accent: Ui.bad
                    count: String(page.inbox.length)
                    more: qsTr("Inbox (Ctrl+I) →")
                    onMoreClicked: page.openInbox()
                    Empty { visible: page.inbox.length === 0; text: qsTr("Nothing waiting on you"); icon: "check-check" }
                    Repeater {
                        model: page.inbox.slice(0, 4)
                        delegate: Row_ {
                            id: inboxRow
                            required property var modelData
                            readonly property var item: modelData
                            readonly property color tone: item.kind === "approval" ? Ui.warn : Ui.bad
                            onTapped: page.openInbox()
                            Rectangle {
                                Layout.preferredWidth: 26; Layout.preferredHeight: 26
                                radius: page.rs
                                color: page.soft(inboxRow.tone, 0.14)
                                Icon { anchors.centerIn: parent; name: inboxRow.item.kind === "approval" ? "shield-check" : "circle-help"; size: 14; color: inboxRow.tone }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: page.inboxTitle(inboxRow.item)
                                    color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.Medium
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: backend.chatLabel(inboxRow.item.thread_id) + " · " + schedule.ago(inboxRow.item.created || 0, page.now)
                                    color: Ui.muted; font.pixelSize: Ui.fontSmall
                                    elide: Text.ElideRight
                                }
                            }
                            Rectangle {
                                radius: page.rs
                                color: page.soft(Ui.accent, 0.14)
                                border.color: page.soft(Ui.accent, 0.45)
                                implicitWidth: answerText.implicitWidth + 16
                                implicitHeight: 22
                                Text {
                                    id: answerText
                                    anchors.centerIn: parent
                                    textFormat: Text.PlainText
                                    text: qsTr("Answer")
                                    color: Ui.accent; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold
                                }
                            }
                        }
                    }
                }

                Card {
                    Layout.fillWidth: true
                    title: qsTr("Tasks in flight")
                    icon: "list-todo"
                    count: String(page.inFlight.length)
                    Empty { visible: page.inFlight.length === 0; text: qsTr("No task lists running"); icon: "list-checks" }
                    Repeater {
                        model: page.inFlight.slice(0, 4)
                        delegate: ColumnLayout {
                            id: flightRow
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.leftMargin: 8; Layout.rightMargin: 8
                            Layout.topMargin: 6; Layout.bottomMargin: 6
                            spacing: 6
                            readonly property var t: modelData
                            readonly property var h: (backend.helperRev, backend.helper(t.id))
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: backend.chatLabel(flightRow.t.id)
                                    color: Ui.text; font.pixelSize: Ui.fontSmall + 1
                                    elide: Text.ElideRight
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    text: flightRow.h.done + "/" + flightRow.h.total
                                    color: Ui.accent; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; font.weight: Font.DemiBold
                                }
                            }
                            Meter {
                                Layout.fillWidth: true
                                implicitHeight: 6
                                share: flightRow.h.total ? flightRow.h.done / flightRow.h.total : 0
                            }
                        }
                    }
                }

                Card {
                    Layout.fillWidth: true
                    Layout.fillHeight: true // (the column ends level with "On it now" beside it)
                    title: qsTr("Machines")
                    icon: "server"
                    accent: Ui.link
                    count: String(backend.machines.filter(m => m.online).length) + "/" + backend.machines.length
                    Empty { visible: backend.machines.length === 0; text: qsTr("No machines yet"); icon: "hard-drive" }
                    Repeater {
                        model: backend.machines
                        delegate: Item {
                            id: machRow
                            required property var modelData
                            readonly property var m: modelData
                            readonly property var u: page.machUsage[m.id] || {}
                            readonly property real cpu: u.cpu ? (u.cpu.percent || 0) / 100 : 0
                            readonly property real mem: u.memory && u.memory.total ? (u.memory.used || 0) / u.memory.total : 0
                            readonly property int nChats: page.allChats.filter(t => (t.machine_id || "") === m.id).length
                            Layout.fillWidth: true
                            implicitHeight: m.online ? 60 : 38
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8; anchors.rightMargin: 8
                                anchors.topMargin: 6; anchors.bottomMargin: 6
                                spacing: 6
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Rectangle {
                                        Layout.preferredWidth: 7; Layout.preferredHeight: 7; radius: 3.5
                                        color: machRow.m.online ? Ui.ok : Ui.bad
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: machRow.m.name || machRow.m.hostname || machRow.m.id
                                        color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono; font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                    Text { textFormat: Text.PlainText; text: qsTr("%n chat(s)", "", machRow.nChats); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                                    Text {
                                        objectName: "machineOffline"
                                        visible: !machRow.m.online
                                        textFormat: Text.PlainText
                                        text: qsTr("offline")
                                        color: Ui.bad
                                        font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                                    }
                                }
                                RowLayout {
                                    visible: !!machRow.m.online
                                    Layout.fillWidth: true
                                    Layout.leftMargin: 15
                                    spacing: 8
                                    Text { textFormat: Text.PlainText; text: "cpu"; color: Ui.muted; font.pixelSize: Ui.fontSmall - 1; font.family: Ui.mono }
                                    Meter { Layout.fillWidth: true; share: machRow.cpu; fill: Ui.accent }
                                    Text {
                                        Layout.preferredWidth: 30; horizontalAlignment: Text.AlignRight
                                        textFormat: Text.PlainText; text: Math.round(machRow.cpu * 100) + "%"
                                        color: Ui.text; font.pixelSize: Ui.fontSmall - 1; font.family: Ui.mono
                                    }
                                    Item { implicitWidth: 6 }
                                    Text { textFormat: Text.PlainText; text: "mem"; color: Ui.muted; font.pixelSize: Ui.fontSmall - 1; font.family: Ui.mono }
                                    Meter { Layout.fillWidth: true; share: machRow.mem; fill: Ui.link }
                                    Text {
                                        Layout.preferredWidth: 30; horizontalAlignment: Text.AlignRight
                                        textFormat: Text.PlainText; text: Math.round(machRow.mem * 100) + "%"
                                        color: Ui.text; font.pixelSize: Ui.fontSmall - 1; font.family: Ui.mono
                                    }
                                }
                            }
                            ToolTip.visible: machHover.hovered && !!machRow.m.online
                            ToolTip.delay: 500
                            ToolTip.text: machRow.u.cpu || machRow.u.memory
                                ? qsTr("cpu %1%  ·  mem %2 of %3")
                                    .arg(Math.round(machRow.cpu * 100))
                                    .arg(page.fmtBytes(machRow.u.memory ? machRow.u.memory.used || 0 : 0))
                                    .arg(page.fmtBytes(machRow.u.memory ? machRow.u.memory.total || 0 : 0))
                                : qsTr("no reading yet")
                            HoverHandler { id: machHover }
                        }
                    }
                }
            }
        }

        // ---- bottom: automations | pull requests | today ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Card {
                objectName: "dashAutoCard"
                Layout.fillWidth: true
                Layout.preferredWidth: 1 // (all three share the row evenly)
                Layout.fillHeight: true
                title: qsTr("Automations")
                icon: "calendar-clock"
                accent: Ui.agent
                count: String(page.autos.length)
                more: qsTr("Open (Ctrl+Shift+T) →")
                onMoreClicked: backend.openAutomation("")
                Empty { visible: page.autos.length === 0; text: qsTr("No automations"); icon: "calendar-clock" }
                Repeater {
                    model: page.autos.slice(0, 4)
                    delegate: Row_ {
                        id: autoRow
                        required property var modelData
                        readonly property var auto: modelData
                        readonly property bool running: (auto.running_thread || "") !== ""
                        onTapped: backend.openAutomation(auto.id)
                        Item {
                            implicitWidth: 16; implicitHeight: 16
                            StatusLamp { anchors.centerIn: parent; visible: autoRow.running; status: "running" }
                            Icon {
                                anchors.centerIn: parent
                                visible: !autoRow.running
                                name: autoRow.auto.failing ? "circle-x" : "clock"
                                size: 14
                                color: autoRow.auto.failing ? Ui.bad : Ui.muted
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: autoRow.auto.name
                                color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.Medium
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: autoRow.running ? qsTr("running now") : autoRow.auto.failing ? qsTr("last run failed") : (autoRow.auto.describe || "")
                                color: autoRow.auto.failing && !autoRow.running ? Ui.bad : Ui.muted
                                font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                                elide: Text.ElideRight
                            }
                        }
                        Tag {
                            visible: (autoRow.auto.next || []).length > 0
                            mono: true
                            text: (autoRow.auto.next || []).length > 0 ? qsTr("next %1").arg(page.fmtTime(autoRow.auto.next[0])) : ""
                        }
                    }
                }
            }

            Card {
                objectName: "dashPullsCard"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                title: qsTr("Pull requests")
                icon: "git-pull-request"
                accent: Ui.ok
                count: String(page.pulls.filter(p => p.state === "open").length) // (the open ones)
                Empty { visible: page.pulls.length === 0; text: qsTr("No pull requests"); icon: "git-pull-request" }
                Repeater {
                    model: page.pulls.slice().sort((a, b) => {
                        const ord = { open: 0, merged: 1, closed: 2 }
                        const oa = ord[a.state], ob = ord[b.state]
                        return (oa === undefined ? 3 : oa) - (ob === undefined ? 3 : ob) || (b.number || 0) - (a.number || 0)
                    }).slice(0, 6)
                    delegate: Row_ {
                        id: prRow
                        required property var modelData
                        readonly property var pr: modelData
                        readonly property var look: Ui.prLook(pr.state, pr.draft)
                        onTapped: if (pr.url) backend.openLink(pr.url)
                        Icon { name: prRow.look.icon; size: 15; color: prRow.look.tint }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: prRow.pr.title
                                color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.Medium
                                elide: Text.ElideRight
                            }
                            RowLayout {
                                spacing: 6
                                Text { textFormat: Text.PlainText; text: page.projectName(prRow.pr.project_id) + "#" + prRow.pr.number; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                                Text {
                                    visible: page.checksShort(prRow.pr.checks) !== ""
                                    textFormat: Text.PlainText
                                    text: "· " + page.checksShort(prRow.pr.checks)
                                    color: prRow.pr.checks === "passing" ? Ui.ok : prRow.pr.checks === "failing" ? Ui.bad : Ui.muted
                                    font.pixelSize: Ui.fontSmall
                                }
                            }
                        }
                        Tag { text: prRow.look.text; tone: prRow.look.tint }
                    }
                }
            }

            Card {
                objectName: "dashTodayCard"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                title: qsTr("Today")
                icon: "zap"
                accent: Ui.warn
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: 8
                    spacing: 12
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 16
                        rowSpacing: 12
                        Stat { Layout.fillWidth: true; Layout.preferredWidth: 1; value: page.fmtCost(page.todayCost); label: qsTr("cost today"); tone: Ui.accent }
                        Stat { Layout.fillWidth: true; Layout.preferredWidth: 1; value: page.fmtTokens(page.todayIn + page.todayOut); label: qsTr("tokens") }
                    }
                    // input against output, as one bar
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        Meter {
                            Layout.fillWidth: true
                            implicitHeight: 4
                            share: (page.todayIn + page.todayOut) ? page.todayIn / (page.todayIn + page.todayOut) : 0
                            fill: Ui.link
                            color: page.soft(Ui.agent, 0.7)
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Text { textFormat: Text.PlainText; text: qsTr("in %1").arg(page.fmtTokens(page.todayIn)); color: Ui.link; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                            Item { Layout.fillWidth: true }
                            Text { textFormat: Text.PlainText; text: qsTr("out %1").arg(page.fmtTokens(page.todayOut)); color: Ui.agent; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                        }
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 16
                        rowSpacing: 12
                        Stat { Layout.fillWidth: true; Layout.preferredWidth: 1; value: String(page.chatsToday); label: qsTr("chats started") }
                        Stat { Layout.fillWidth: true; Layout.preferredWidth: 1; value: String(page.todayReq); label: qsTr("model requests") }
                        Stat { Layout.fillWidth: true; Layout.preferredWidth: 1; value: String(backend.machines.filter(m => m.online).length); label: qsTr("machines online") }
                        Stat { Layout.fillWidth: true; Layout.preferredWidth: 1; value: String(page.doneTodayAll); label: qsTr("chats finished") }
                    }
                }
            }
        }
        }
    }

    // The scope menu: every project, or all of them.
    Popup {
        id: scopeMenu
        objectName: "scopeMenu"
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay
        modal: true
        padding: 8
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45); Behavior on opacity { NumberAnimation { duration: Ui.normal } } }
        background: Rectangle { color: Ui.raised; radius: page.r; border.color: Ui.line }
        contentItem: Column {
            spacing: 2
            Repeater {
                model: [{ id: "", name: qsTr("All projects") }].concat(backend.projects.map(p => ({ id: p.id, name: p.name || p.id })))
                delegate: Item {
                    required property var modelData
                    width: 220; height: 32
                    readonly property bool on: page.scope === modelData.id
                    Rectangle {
                        anchors.fill: parent; radius: page.rs
                        color: smHover.hovered ? Ui.selection : "transparent"
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10; anchors.rightMargin: 10
                        spacing: 8
                        Icon { visible: on; name: "check"; size: 14; color: Ui.accent }
                        Item { visible: !on; implicitWidth: 14 }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: modelData.name
                            color: on ? Ui.strong : Ui.text
                            font.pixelSize: Ui.fontBody
                            font.weight: on ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }
                    }
                    HoverHandler { id: smHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: { page.scope = modelData.id; scopeMenu.close() } }
                }
            }
        }
    }
}