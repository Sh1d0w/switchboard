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

    // ---- pieces shared by the widgets ----
    component Card: Rectangle {
        id: card
        default property alias content: body.data
        property string title: ""
        property string icon: ""
        property string more: ""
        signal moreClicked()
        color: Ui.surface
        border.color: Ui.line
        radius: Math.max(Ui.radius, 9)
        clip: true // (a full team or a long PR list must not push the card out of its row)
        // (the content is anchored, so the card carries its own implicit size: a layout
        //  asking for height gets the content's, not zero)
        implicitWidth: 320
        implicitHeight: headRow.implicitHeight + body.implicitHeight + 32
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 8
            RowLayout {
                id: headRow
                Layout.fillWidth: true
                spacing: 7
                Icon { visible: card.title !== ""; name: card.icon; size: 14; color: Ui.muted }
                Text { textFormat: Text.PlainText; text: card.title; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                Item { Layout.fillWidth: true }
                Text {
                    visible: card.more !== ""
                    textFormat: Text.PlainText
                    text: card.more
                    color: Ui.link
                    font.pixelSize: Ui.fontSmall
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: card.moreClicked() }
                }
            }
            // (the height is bound, not left to the layout's stretch: a ColumnLayout body
            // inside this anchored one kept its implicit height and the rows never showed)
            ColumnLayout { id: body; Layout.fillWidth: true; spacing: 6 }
            // (a stretched card — rows equalise heights — would otherwise share the slack
            //  between header and body and push them apart; the spacer keeps content at top)
            Item { Layout.fillHeight: true }
        }
    }
    component Chip: Rectangle {
        id: chip
        default property alias content: row.data
        property string icon: ""
        radius: Math.max(Ui.smallRadius, 7)
        implicitWidth: row.implicitWidth + 20
        implicitHeight: 26
        color: chipHover.hovered ? Ui.raised : Ui.surface
        border.color: Ui.line
        RowLayout {
            id: row
            anchors.centerIn: parent
            spacing: 6
            Icon { visible: chip.icon !== ""; name: chip.icon; size: 13; color: Ui.muted }
        }
        HoverHandler { id: chipHover; cursorShape: Qt.PointingHandCursor }
    }
    component Empty: Text {
        textFormat: Text.PlainText
        text: qsTr("Nothing here yet")
        color: Ui.muted
        font.pixelSize: Ui.fontSmall
        topPadding: 4
    }
    component Stat: ColumnLayout {
        property string value: ""
        property string label: ""
        spacing: 1
        Text { textFormat: Text.PlainText; text: value; color: Ui.strong; font.pixelSize: Ui.fontLarge + 2; font.weight: Font.Bold }
        Text { textFormat: Text.PlainText; text: label; color: Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight; Layout.fillWidth: true }
    }

    // (the page grows with its content — a long team or a long pull list scrolls — inside a
    // Flickable, instead of fighting a ColumnLayout's stretch for room)
    Flickable {
        id: scroll
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: rootCol.implicitHeight
        ColumnLayout {
            id: rootCol
            width: scroll.width - 48
            x: 24; y: 18
            spacing: 12

        // ---- header ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Text { textFormat: Text.PlainText; text: qsTr("Dashboard"); color: Ui.strong; font.pixelSize: Ui.fontTitle; font.weight: Font.DemiBold }
            Text {
                textFormat: Text.PlainText
                text: qsTr("Everything running, waiting and finished — across all projects")
                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
            }
            Item { Layout.fillWidth: true }
            Chip {
                objectName: "scopeChip"
                TapHandler { onTapped: scopeMenu.open() }
                Text { textFormat: Text.PlainText; text: page.scope === "" ? qsTr("All projects") : page.projectName(page.scope); color: Ui.text; font.pixelSize: Ui.fontSmall + 1 }
                Icon { name: "chevron-down"; size: 13; color: Ui.muted }
            }
            Chip {
                TapHandler { onTapped: page.refresh() }
                HoverHandler { id: refreshHover }
                ToolTip.visible: refreshHover.hovered; ToolTip.text: qsTr("Reload the dashboard"); ToolTip.delay: 500
                Icon { name: "refresh-cw"; size: 13; color: Ui.muted }
                Text { textFormat: Text.PlainText; text: qsTr("Updated %1").arg(page.fmtTime(page.now)); color: Ui.text; font.pixelSize: Ui.fontSmall + 1 }
            }
        }

        // ---- status board ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Repeater {
                model: page.board
                delegate: Rectangle {
                    required property var modelData
                    objectName: "tile-" + modelData.kind
                    Layout.fillWidth: true
                    // (the tile sizes to its content: a fixed height squeezed the number
                    //  and label against the edges — same 12px padding as the cards)
                    implicitHeight: tileRow.implicitHeight + 24
                    radius: Math.max(Ui.radius, 9)
                    color: Ui.surface
                    border.color: Ui.line
                    RowLayout {
                        id: tileRow
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 12
                        Rectangle {
                            Layout.preferredWidth: 34; Layout.preferredHeight: 34
                            Layout.alignment: Qt.AlignVCenter
                            radius: Math.max(Ui.smallRadius, 8)
                            color: ({ working: Ui.accentSoft, needs: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.14),
                                       queued: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.14),
                                       idle: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.18),
                                       done: Qt.rgba(Ui.ok.r, Ui.ok.g, Ui.ok.b, 0.14) })[modelData.kind]
                            Item {
                                anchors.centerIn: parent
                                visible: modelData.kind === "working"
                                StatusLamp { anchors.centerIn: parent; status: "running" }
                            }
                            Icon {
                                anchors.centerIn: parent
                                visible: modelData.icon !== ""
                                name: modelData.icon; size: 18
                                color: ({ working: Ui.accent, needs: Ui.bad, queued: Ui.warn, idle: Ui.muted, done: Ui.ok })[modelData.kind]
                            }
                        }
                        ColumnLayout {
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 2
                            Text { textFormat: Text.PlainText; text: modelData.n; color: Ui.strong; font.pixelSize: 24; font.weight: Font.Bold }
                            Text { textFormat: Text.PlainText; text: modelData.label; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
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
                more: qsTr("open chat →")
                onMoreClicked: if (page.activeChats.length) page.openChat(page.activeChats[0].id)
                Empty { visible: page.activeChats.length === 0 }
                Repeater {
                    model: page.activeChats.slice(0, 8)
                    delegate: ColumnLayout {
                        id: onitRow
                        required property var modelData
                        width: parent.width
                        spacing: 0
                        readonly property var t: modelData
                        readonly property string st: page.stateOf(t)
                        readonly property var h: (backend.helperRev, backend.helper(t.id))
                        Item {
                            Layout.fillWidth: true
                            implicitHeight: 40
                            RowLayout {
                                anchors.fill: parent
                                spacing: 10
                                AgentState { agentState: onitRow.st; Layout.alignment: Qt.AlignVCenter }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 1
                                    Text {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: backend.chatLabel(t.id)
                                        color: Ui.strong; font.pixelSize: Ui.fontBody
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        visible: h.current !== "" || h.stage !== "" || st === "idle"
                                        textFormat: Text.PlainText
                                        text: h.current !== "" ? h.current
                                            : h.stage !== "" ? h.stage + (h.subject !== "" ? " · " + h.subject : "")
                                            : qsTr("last message %1 ago").arg(schedule.ago(t.updated || 0, page.now))
                                        color: Ui.muted; font.pixelSize: Ui.fontSmall
                                        elide: Text.ElideRight
                                    }
                                }
                                Rectangle {
                                    visible: (t.role || "") !== ""
                                    radius: Math.max(Ui.smallRadius, 5)
                                    color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.16)
                                    implicitWidth: roleText.implicitWidth + 8
                                    implicitHeight: roleText.implicitHeight + 4
                                    Text {
                                        id: roleText
                                        anchors.centerIn: parent
                                        textFormat: Text.PlainText
                                        text: t.role
                                        color: Ui.muted
                                        font.pixelSize: Ui.fontSmall
                                    }
                                }
                                Text { textFormat: Text.PlainText; text: page.projectName(t.project_id); color: Ui.link; font.pixelSize: Ui.fontSmall }
                                Text { textFormat: Text.PlainText; text: schedule.ago(t.updated || 0, page.now); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                            }
                            HoverHandler { cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: page.openChat(t.id) }
                        }
                    }
                }
            }

            ColumnLayout {
                objectName: "dashRightCol"
                Layout.preferredWidth: 380
                Layout.fillHeight: true
                spacing: 12

                Card {
                    Layout.fillWidth: true
                    title: qsTr("Needs you")
                    icon: "inbox"
                    more: qsTr("Inbox (Ctrl+I) →")
                    onMoreClicked: page.openInbox()
                    Empty { visible: page.inbox.length === 0 }
                    Repeater {
                        model: page.inbox.slice(0, 4)
                        delegate: Item {
                            id: inboxRow
                            required property var modelData
                            readonly property var item: modelData
                            Layout.fillWidth: true
                            implicitHeight: 34
                            RowLayout {
                                anchors.fill: parent
                                spacing: 9
                                Icon {
                                    name: item.kind === "approval" ? "external-link" : "circle-help"
                                    size: 15
                                    color: item.kind === "approval" ? Ui.warn : Ui.bad
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 1
                                    Text {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: page.inboxTitle(item)
                                        color: Ui.strong; font.pixelSize: Ui.fontSmall + 1
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: backend.chatLabel(item.thread_id) + " · " + schedule.ago(item.created || 0, page.now)
                                        color: Ui.muted; font.pixelSize: Ui.fontSmall
                                        elide: Text.ElideRight
                                    }
                                }
                                Text { textFormat: Text.PlainText; text: qsTr("Answer"); color: Ui.accent; font.pixelSize: Ui.fontSmall }
                            }
                            HoverHandler { cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: page.openInbox() }
                        }
                    }
                }

                Card {
                    Layout.fillWidth: true
                    title: qsTr("Tasks in flight")
                    icon: "list-todo"
                    Empty { visible: page.inFlight.length === 0 }
                    Repeater {
                        model: page.inFlight.slice(0, 4)
                        delegate: ColumnLayout {
                            id: flightRow
                            required property var modelData
                            width: parent.width
                            spacing: 4
                            readonly property var t: modelData
                            readonly property var h: (backend.helperRev, backend.helper(t.id))
                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: backend.chatLabel(t.id)
                                    color: Ui.text; font.pixelSize: Ui.fontSmall + 1
                                    elide: Text.ElideRight
                                }
                                Text { textFormat: Text.PlainText; text: h.done + "/" + h.total; color: Ui.muted; font.pixelSize: Ui.fontSmall }
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 5; radius: 2.5
                                color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.25)
                                Rectangle {
                                    width: parent.width * (flightRow.h.total ? flightRow.h.done / flightRow.h.total : 0)
                                    height: parent.height; radius: 2.5
                                    color: Ui.accent
                                    Behavior on width { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                                }
                            }
                        }
                    }
                }

                Card {
                    Layout.fillWidth: true
                    Layout.fillHeight: true // (the column ends level with "On it now" beside it)
                    title: qsTr("Machines")
                    icon: "server"
                    Empty { visible: backend.machines.length === 0 }
                    Repeater {
                        model: backend.machines
                        delegate: Item {
                            id: machRow
                            required property var modelData
                            readonly property var m: modelData
                            readonly property var u: page.machUsage[m.id] || {}
                            readonly property int nChats: page.allChats.filter(t => (t.machine_id || "") === m.id).length
                            Layout.fillWidth: true
                            implicitHeight: 30
                            RowLayout {
                                anchors.fill: parent
                                spacing: 8
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: machRow.m.name || machRow.m.hostname || machRow.m.id
                                    color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }
                                Text { textFormat: Text.PlainText; text: qsTr("%n chat(s)", "", machRow.nChats); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                                Text {
                                    objectName: "machineOffline"
                                    visible: !machRow.m.online
                                    Layout.preferredWidth: 90
                                    textFormat: Text.PlainText
                                    text: qsTr("offline")
                                    color: Ui.bad
                                    font.pixelSize: Ui.fontSmall
                                    horizontalAlignment: Text.AlignRight
                                }
                                ColumnLayout {
                                    visible: !!machRow.m.online
                                    Layout.preferredWidth: 90
                                    spacing: 2
                                    Rectangle {
                                        Layout.fillWidth: true; implicitHeight: 5; radius: 2.5
                                        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.25)
                                        Rectangle {
                                            width: parent.width * ((machRow.u.cpu ? machRow.u.cpu.percent || 0 : 0) / 100)
                                            height: parent.height; radius: 2.5; color: Ui.accent
                                        }
                                    }
                                    Rectangle {
                                        Layout.fillWidth: true; implicitHeight: 5; radius: 2.5
                                        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.25)
                                        Rectangle {
                                            readonly property var mem: machRow.u.memory || {}
                                            width: mem.total ? parent.width * (mem.used || 0) / mem.total : 0
                                            height: parent.height; radius: 2.5; color: Ui.link
                                        }
                                    }
                                }
                            }
                            ToolTip.visible: machHover.hovered && !!machRow.m.online
                            ToolTip.delay: 500
                            ToolTip.text: machRow.u.cpu || machRow.u.memory
                                ? qsTr("cpu %1%  ·  mem %2 of %3")
                                    .arg(Math.round(machRow.u.cpu ? machRow.u.cpu.percent || 0 : 0))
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
                more: qsTr("Open (Ctrl+Shift+T) →")
                onMoreClicked: backend.openAutomation("")
                Empty { visible: page.autos.length === 0 }
                Repeater {
                    model: page.autos.slice(0, 4)
                    delegate: Item {
                        id: autoRow
                        required property var modelData
                        readonly property var auto: modelData
                        Layout.fillWidth: true
                        implicitHeight: 34
                        RowLayout {
                            anchors.fill: parent
                            spacing: 9
                            Item {
                                implicitWidth: 14; implicitHeight: 14
                                StatusLamp { anchors.centerIn: parent; visible: (auto.running_thread || "") !== ""; status: "running" }
                                Icon {
                                    anchors.centerIn: parent
                                    visible: (auto.running_thread || "") === ""
                                    name: auto.failing ? "circle-x" : "clock"
                                    size: 13
                                    color: auto.failing ? Ui.bad : Ui.muted
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: auto.name
                                    color: Ui.strong; font.pixelSize: Ui.fontSmall + 1
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: (auto.running_thread || "") !== "" ? qsTr("running now") : (auto.describe || "")
                                    color: Ui.muted; font.pixelSize: Ui.fontSmall
                                    elide: Text.ElideRight
                                }
                            }
                            Text {
                                visible: (auto.next || []).length > 0
                                textFormat: Text.PlainText
                                text: qsTr("next %1").arg(page.fmtTime(auto.next[0]))
                                color: Ui.muted; font.pixelSize: Ui.fontSmall
                            }
                        }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: backend.openAutomation(auto.id) }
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
                more: qsTr("%1 open").arg(page.pulls.filter(p => p.state === "open").length)
                Empty { visible: page.pulls.length === 0 }
                Repeater {
                    model: page.pulls.slice().sort((a, b) => {
                        const ord = { open: 0, merged: 1, closed: 2 }
                        const oa = ord[a.state], ob = ord[b.state]
                        return (oa === undefined ? 3 : oa) - (ob === undefined ? 3 : ob) || (b.number || 0) - (a.number || 0)
                    }).slice(0, 6)
                    delegate: Item {
                        id: prRow
                        required property var modelData
                        readonly property var pr: modelData
                        readonly property var look: Ui.prLook(pr.state, pr.draft)
                        Layout.fillWidth: true
                        implicitHeight: 30
                        RowLayout {
                            anchors.fill: parent
                            spacing: 8
                            Icon { name: look.icon; size: 14; color: look.tint }
                            Text { textFormat: Text.PlainText; text: page.projectName(pr.project_id) + "#" + pr.number; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: pr.title
                                color: Ui.text; font.pixelSize: Ui.fontSmall + 1
                                elide: Text.ElideRight
                            }
                            Text {
                                visible: page.checksShort(pr.checks) !== ""
                                textFormat: Text.PlainText
                                text: page.checksShort(pr.checks)
                                color: pr.checks === "passing" ? Ui.ok : pr.checks === "failing" ? Ui.bad : Ui.warn
                                font.pixelSize: Ui.fontSmall - 1
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: look.text
                                color: look.tint
                                font.pixelSize: Ui.fontSmall - 1; font.weight: Font.DemiBold
                            }
                        }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: if (pr.url) backend.openLink(pr.url) }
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
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 14
                    rowSpacing: 10
                    Stat { value: String(page.chatsToday); label: qsTr("chats started") }
                    Stat { value: page.fmtTokens(page.todayIn + page.todayOut); label: qsTr("tokens · in %1 / out %2").arg(page.fmtTokens(page.todayIn)).arg(page.fmtTokens(page.todayOut)) }
                    Stat { value: page.fmtCost(page.todayCost); label: qsTr("cost today") }
                    Stat { value: String(page.todayReq); label: qsTr("model requests") }
                    Stat { value: String(backend.machines.filter(m => m.online).length); label: qsTr("machines online") }
                    Stat { value: String(page.doneTodayAll); label: qsTr("chats finished") }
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
        background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 8); border.color: Ui.line }
        contentItem: Column {
            spacing: 2
            Repeater {
                model: [{ id: "", name: qsTr("All projects") }].concat(backend.projects.map(p => ({ id: p.id, name: p.name || p.id })))
                delegate: Item {
                    required property var modelData
                    width: 220; height: 32
                    readonly property bool on: page.scope === modelData.id
                    Rectangle {
                        anchors.fill: parent; radius: Math.max(Ui.smallRadius, 6)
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