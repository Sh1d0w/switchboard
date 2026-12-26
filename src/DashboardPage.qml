import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// The Dashboard: one overview across projects — what needs you, what's moving (chats at work,
// plans under way, failed automations), machines, pull requests and today's numbers. Opened from the sidebar
// entry or Ctrl+D; it stands in place of the chat, and selecting any chat leaves it.
// Every number here comes from what the server already answers (threads, inbox, automations,
// machines, /usage, per-project pulls); the todo steps fan out GET /threads/{id} per active
// chat (backend.loadDashboardTodos) and stay live from the stream's todo_update events.
Rectangle {
    id: page
    objectName: "dashboardPage"
    color: Ui.bg
    focus: true
    signal openInbox()
    // A row: Main closes the page and selects the chat (selectThread alone
    // does nothing for the chat already selected, so the page would stay over it).
    signal openChat(string threadId)
    signal openAutomations()
    signal openPull(var pr)
    readonly property alias scopePopup: scopeMenu // (the test opens and watches the scope menu through it)

    // "" every project, else a project id: the scope chip filters every widget.
    property string scope: ""
    property var now: Date.now()
    // (the server sends no event when it meters a request: the clock re-reads today's usage too)
    Timer { interval: 30000; repeat: true; running: page.visible && page.live; onTriggered: { page.now = Date.now(); page.readUsage() } }
    // minimized, nothing is read; back on screen, it catches up
    readonly property bool live: Window.visibility !== Window.Minimized
    property bool wasMinimized: false
    onLiveChanged: {
        if (live && wasMinimized && visible) { now = Date.now(); readUsage() }
        wasMinimized = !live
    }

    // ---- data ----
    readonly property var allChats: backend.rawThreads.filter(t => t.id && !t.archived)
    readonly property var chats: scope === "" ? allChats : allChats.filter(t => t.project_id === scope)
    // what happened today counts archived chats too: finishing a chat archives it, so without
    // them "done today" read 0 on a day of finished work
    readonly property var everyChat: backend.rawThreads.filter(t => t.id)
    readonly property var everyScoped: scope === "" ? everyChat : everyChat.filter(t => t.project_id === scope)
    readonly property var inbox: backend.inbox.filter(i => i.kind !== "mcp_auth" && i.kind !== "resource" && (scope === "" || i.project_id === scope))
    // what waits on the server itself, whatever the scope: other Owner devices' changes, then
    // sign-ins and machine notices
    readonly property var serverRows: backend.approvalRequests.map(c => ({ id: c.id, approval: c, item: null }))
        .concat(Ui.serverItems.map(i => ({ id: i.id, approval: null, item: i })))
    property real serverNow: Date.now() + backend.clockOffset // (the approvals count down on the server's clock)
    Timer {
        interval: 1000; repeat: true; triggeredOnStart: true
        running: page.visible && page.live && backend.approvalRequests.length > 0
        onTriggered: {
            page.serverNow = Date.now() + backend.clockOffset
            const over = c => c.expires_at <= page.serverNow && c.expires_at > page.serverNow - interval
            if (backend.approvalRequests.some(over)) backend.refreshApprovals()
        }
    }
    readonly property var autos: backend.automations.filter(a => scope === "" || a.project_id === scope)
    readonly property real dayStart: new Date(page.now).setHours(0, 0, 0, 0)

    // ---- the second row: the feed beside Moving now ----
    // Both cards have this one height and scroll inside themselves: their content never
    // stretches the row, so nothing below them moves. Side by side while the page has room
    // for the pair beside the 400 px column (page.width 1200: each card 354+); narrower,
    // they stack, each keeping the height.
    readonly property int rowH: 440
    readonly property bool feedWide: page.width >= 1200
    // (an older server has no feed: its card goes, and a line at the foot says so)
    readonly property int midCards: backend.feedSupported ? 3 : 2
    readonly property int pairH: page.feedWide ? page.rowH : page.rowH * midCards + 12 * (midCards - 1)
    property bool feedUnreadOnly: false

    readonly property var feedItems: backend.feed.filter(i => scope === "" || i.project_id === scope)
    // the server's count for the scope shown (it covers every page, not just the one loaded)
    readonly property int feedNew: backend.feedProject === page.scope ? backend.feedUnread : feedItems.filter(i => !i.read).length
    function feedIcon(kind) {
        return ({ digest: "notebook-pen", list: "tag", alert: "triangle-alert", reminder: "alarm-clock", note: "message-square-text" })[kind] || "notebook-pen"
    }
    function feedTint(kind) {
        return ({ digest: Ui.accent, list: Ui.link, alert: Ui.bad, reminder: Ui.warn, note: Ui.muted })[kind] || Ui.muted
    }
    function dayLabel(day) {
        const t = new Date(page.now); t.setHours(0, 0, 0, 0)
        if (day === t.getTime()) return qsTr("TODAY")
        if (day === t.getTime() - 86400000) return qsTr("YESTERDAY")
        return new Date(day).toLocaleDateString(Qt.locale(), "ddd d MMM").toUpperCase()
    }
    // Needs a look (every unread alert), Pinned, then a day each; unread before read in a
    // group. Nothing here reads page.now: the 30 s clock changes a due time or a label, not
    // the groups, so a tick never rebuilds the list (the labels are drawn by the delegates).
    readonly property var feedGroups: {
        const all = feedItems.filter(i => !page.feedUnreadOnly || !i.read)
        const byTime = (a, b) => (b.updated || 0) - (a.updated || 0)
        const looks = all.filter(i => !i.read && i.kind === "alert").sort(byTime)
        const pinned = all.filter(i => looks.indexOf(i) < 0 && i.pinned).sort(byTime)
        const rest = all.filter(i => looks.indexOf(i) < 0 && pinned.indexOf(i) < 0)
        const out = []
        if (looks.length) out.push({ key: "looks", kind: "looks", tone: Ui.bad, items: looks })
        if (pinned.length) out.push({ key: "pinned", kind: "pinned", tone: Ui.accent, items: pinned })
        const days = []
        rest.forEach(i => {
            const d = new Date(i.updated || 0); d.setHours(0, 0, 0, 0)
            let g = days.find(x => x.day === d.getTime())
            if (!g) { g = { key: "d" + d.getTime(), kind: "day", day: d.getTime(), tone: Ui.muted, items: [] }; days.push(g) }
            g.items.push(i)
        })
        days.sort((a, b) => b.day - a.day)
        days.forEach(g => {
            g.items.sort((a, b) => (a.read ? 1 : 0) - (b.read ? 1 : 0) || byTime(a, b))
            out.push(g)
        })
        return out
    }
    // One flat list for the card: a header row per group, then its items, keyed by the item's
    // id (group headers "g/…") so KeyedModel keeps a row's delegate — its markdown and its
    // hover state — while another item or a tick changes the rest.
    readonly property var feedRows: {
        const out = []
        for (const g of feedGroups) {
            out.push({ id: "g/" + g.key, group: true, gkey: g.key, kind: g.kind, day: g.day || 0, tone: g.tone, count: g.items.length })
            for (const it of g.items)
                out.push({ id: it.id, group: false, item: it })
        }
        return out
    }
    function feedGroupLabel(row) {
        if (row.kind === "looks") return qsTr("NEEDS A LOOK")
        if (row.kind === "pinned") return qsTr("PINNED")
        return page.dayLabel(row.day)
    }
    // The toast's Undo puts a dismissed item back; the event patches it home.
    function dismissFeed(item) {
        backend.patchFeed(item.id, { dismissed: true })
        feedToast.show(qsTr("Dismissed \u201c%1\u201d").arg(item.title), qsTr("Undo"), () => backend.patchFeed(item.id, { dismissed: false }))
    }

    // The sidebar's order of states, from the backend's one rule (Backend::stateOf). It reads
    // the inbox and the chats here, so every binding that asks is redone when either changes:
    // chatState is a call, and an answered question changes the inbox, not the chat's record
    // (the row read "needs you" until the chat itself changed).
    function stateOf(t) { return (backend.inbox, backend.rawThreads, backend.chatState(t.id)) }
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
    // a reminder's due time: "Due today · 17:00", "2 h late", "Due 14 Dec · 09:00"
    function fmtDue(item) {
        const due = item.due || 0
        if (!due) return ""
        const d = new Date(due), at = d.toLocaleTimeString(Qt.locale(), "HH:mm")
        const start = new Date(due); start.setHours(0, 0, 0, 0)
        const today = new Date(page.now); today.setHours(0, 0, 0, 0)
        const day = start.getTime() === today.getTime() ? qsTr("today")
                  : start.getTime() === today.getTime() + 86400000 ? qsTr("tomorrow")
                  : new Date(due).toLocaleDateString(Qt.locale(), "d MMM")
        if (due < page.now) {
            const late = page.now - due
            return late < 3600000 ? qsTr("Due %1 · %2 · late").arg(day).arg(at)
                                  : qsTr("%1 h late").arg(Math.floor(late / 3600000))
        }
        return qsTr("Due %1 · %2").arg(day).arg(at)
    }
    function fmtBytes(bytes) { return Ui.fileSize(bytes) }
    function lastMessage(ms) {
        return page.now - ms < 60000 ? qsTr("last message just now") // (ago() says "just now" itself)
                                     : qsTr("last message %1 ago").arg(schedule.ago(ms, page.now))
    }
    readonly property var workingChats: chats.filter(t => stateOf(t) === "working")
    readonly property var needsChats: chats.filter(t => stateOf(t) === "needs")
    readonly property var queuedChats: chats.filter(t => stateOf(t) === "queued")
    readonly property int doneToday: finishedToday.length
    // (the board above is per scope; the Today card below is server-wide like its tokens,
    //  cost and machines neighbours — one convention per widget, not per number)
    readonly property int doneTodayAll: everyChat.filter(t => t.status === "done" && (t.updated || 0) >= page.dayStart).length
    readonly property var finishedToday: everyScoped.filter(t => t.status === "done" && (t.updated || 0) >= page.dayStart)
                                              .sort((a, b) => (b.updated || 0) - (a.updated || 0))
    // (re-read per helperRev: a todo_update or a finished step repaints the rows)
    readonly property var inFlight: {
        const rev = backend.helperRev
        return chats.filter(t => { const h = backend.helper(t.id); return h.total > 0 && h.done < h.total })
    }
    // Moving now: chats at work or queued, any other chat with a plan under way, then the
    // automations whose last run failed (still marked failed: the row is the only place for it)
    readonly property var failedAutos: autos.filter(a => a.failing && (a.running_thread || "") === "")
    readonly property var movingChats: {
        const order = { working: 0, queued: 1 }
        const flying = inFlight
        const rank = {}
        chats.forEach(t => { const r = order[stateOf(t)] ?? (flying.indexOf(t) >= 0 ? 2 : -1); if (r >= 0) rank[t.id] = r })
        return chats.filter(t => t.id in rank)
                    .sort((a, b) => rank[a.id] - rank[b.id] || (b.updated || 0) - (a.updated || 0))
    }
    readonly property var movingRows: movingChats.map(t => ({ id: t.id, auto: null, t: t }))
        .concat(failedAutos.map(a => ({ id: "auto/" + a.id, auto: a, t: null })))
    // what finished today fills the list with, up to 8 rows (a done chat with steps left is moving already)
    readonly property var finishedFill: movingRows.length < 8
        ? finishedToday.filter(t => movingChats.indexOf(t) < 0).slice(0, 8 - movingRows.length) : []
    readonly property int needCount: inbox.length + serverRows.length
    // what the Need you tile counts, by kind: "1 approval, 1 question"
    readonly property string needReason: {
        let ap = backend.approvalRequests.length, q = 0, si = 0, no = 0
        inbox.concat(Ui.serverItems).forEach(i => { if (i.kind === "question") ++q; else if (i.kind === "mcp_auth") ++si
                             else if (i.kind === "automation" || i.kind === "resource") ++no; else ++ap })
        const parts = []
        if (ap) parts.push(ap === 1 ? qsTr("1 approval") : qsTr("%1 approvals").arg(ap))
        if (q) parts.push(q === 1 ? qsTr("1 question") : qsTr("%1 questions").arg(q))
        if (si) parts.push(si === 1 ? qsTr("1 sign-in") : qsTr("%1 sign-ins").arg(si))
        if (no) parts.push(no === 1 ? qsTr("1 notice") : qsTr("%1 notices").arg(no))
        return parts.length ? parts.join(", ") : qsTr("nothing waiting")
    }
    readonly property var board: [
        { n: needCount, label: qsTr("Need you"), kind: "needs", reason: needReason },
        { n: workingChats.length + queuedChats.length, label: qsTr("At work"), kind: "working",
          reason: queuedChats.length ? qsTr("%1 queued for a slot").arg(queuedChats.length)
                : workingChats.length ? qsTr("none queued") : qsTr("no agent at work") },
        { n: doneToday, label: qsTr("Done today"), kind: "done",
          reason: fmtCost(scopedCost) + " · " + (scopedTokens === 1 ? qsTr("1 token") : qsTr("%1 tokens").arg(fmtTokens(scopedTokens))) }
    ]

    // ---- fetched on open, on the scope change and on the refresh chip (usage also on the
    //      clock and when a chat changes: readUsage) ----
    property var usage: []
    property var pulls: []
    property var machUsage: ({})
    property int refreshGen: 0
    // the first fan-out's answer is in: until then the PRs card loads, it does not say empty
    property bool pullsLoaded: false
    // why the fan-out showed nothing although there was something to ask for ("" when it worked
    // or there was nothing to ask): the card says so instead of reading as no pull requests
    property string pullsError: ""
    // the card shows its error state: the reads all failed, or the projects list they iterate
    // never arrived (its own read failed) and there is nothing to ask
    readonly property bool pullsErrored: pullsError !== "" || (pullsPending && backend.projectsFailed)
    // a fan-out ran before the lists it iterates had arrived (a cold start shows the page while
    // the backend is still reading them): run it again when they land, or the empties stand
    property bool pullsPending: false
    property bool machPending: false
    // the pulls fan-out: one read per project in scope. A cold start composes the page before
    // the backend has the projects, so it reads nothing then and says it is waiting (pullsPending)
    function pullsFanout(gen) {
        const ps = scope === "" ? backend.projects : backend.projects.filter(p => p.id === scope)
        pullsPending = ps.length === 0 && !backend.projectsLoaded
        if (!ps.length) { page.pulls = []; page.pullsLoaded = backend.projectsLoaded; page.pullsError = "" } // (no projects: no pull requests, but machines still report)
        const acc = []
        let left = ps.length
        let errs = 0
        let firstErr = ""
        ps.forEach(p => backend.request("GET", "/projects/" + p.id + "/pulls", null, (e2, r2) => {
            if (gen !== refreshGen) return // (a newer refresh counts its own replies)
            if (e2) { ++errs; if (firstErr === "") firstErr = e2 }
            if (!e2) (r2 || []).forEach(x => { const y = Object.assign({}, x); y.project_id = p.id; acc.push(y) })
            if (--left === 0) {
                page.pulls = acc
                page.pullsLoaded = true
                page.pullsError = errs === ps.length ? (firstErr !== "" ? firstErr : qsTr("The server didn't answer.")) : ""
            }
        }))
    }
    // the machines' usage, the same way: nothing to ask for until the machines have arrived
    function machFanout(gen) {
        // (no loaded flag needed here: loadMachines emits only on change, so a server with none
        //  never re-fires, and until then there is no usage to show)
        machPending = !backend.machines.length
        if (!backend.machines.length) return
        const mu = {}
        let mleft = backend.machines.length
        backend.machines.forEach(m => backend.request("GET", "/machines/" + encodeURIComponent(m.id) + "/usage", null, (e3, r3) => {
            if (!e3) mu[m.id] = r3
            if (gen !== refreshGen) return // (a newer refresh counts its own replies)
            if (--mleft === 0) page.machUsage = mu
        }))
    }
    // today's usage; an older read's answer never replaces a newer one's (and a slow server
    // still lands each answer: none is dropped for a read started after it)
    property int usageGen: 0
    property int usageLanded: 0
    function readUsage() {
        const gen = ++usageGen
        backend.request("GET", "/usage?days=1", null, (e, r) => {
            if (e || gen <= page.usageLanded) return
            page.usageLanded = gen
            page.usage = r || []
        })
    }
    // A chat changing (a turn ending, one finishing: its `updated` moves on) re-reads it, so the
    // tokens move with the counts beside them; at most once per interval while agents stream.
    // (the list's first load, and rebuilds that change no chat, meter nothing)
    Timer { id: usageSoon; interval: 1500; onTriggered: if (page.visible && page.live) page.readUsage() }
    property real chatsAt: 0
    function newestChange() {
        let at = 0
        for (const t of backend.rawThreads) at = Math.max(at, t.updated || 0, t.created || 0)
        return at
    }
    function refresh() {
        const gen = ++refreshGen
        page.now = Date.now()
        backend.loadFeed(page.scope) // (the scope's page: its events are ephemeral, so a reconnect reloads too)
        readUsage()
        pullsFanout(gen)
        machFanout(gen)
        // (the projects list's own read failed: ask it again — the refresh is the user's retry)
        if (pullsPending && backend.projectsFailed)
            backend.refresh()
    }
    // The app opens on this page, so it shows from the first frame and visibleChanged never
    // fires: load once from here too. The fan-outs iterate lists the backend reads on its own
    // (projects, machines, chats), which a cold start has not yet: the connections below run
    // them again when those land, instead of the empties standing for the answer.
    Component.onCompleted: {
        chatsAt = newestChange()
        if (visible) { refresh(); backend.loadDashboardTodos() }
    }
    onVisibleChanged: if (visible) { refresh(); backend.loadDashboardTodos(); forceActiveFocus() }
    Connections {
        target: backend
        // (only the fan-out that was waiting runs again: usage and feed were already asked once)
        function onProjectsChanged() { if (page.visible && page.pullsPending) page.pullsFanout(page.refreshGen) }
        function onMachinesChanged() { if (page.visible && page.machPending) page.machFanout(page.refreshGen) }
        function onThreadsChanged() {
            const at = page.newestChange(), seen = page.chatsAt
            page.chatsAt = Math.max(seen, at)
            if (!page.visible) return
            backend.loadDashboardTodos() // (a no-op once every chat's steps are read)
            if (seen > 0 && at > seen && !usageSoon.running) usageSoon.start()
        }
    }
    // Escape cancels the scope menu first; with no menu open the window's shortcut closes
    // the page (the shortcut stands aside while the menu shows, via popupOpen).
    Keys.onEscapePressed: event => {
        if (scopeMenu.visible) { scopeMenu.close(); event.accepted = true }
    }
    // (the new scope's answer is on its way: the old scope's PRs and error go now, so nothing
    //  from the last scope stands under this one's header until it lands)
    onScopeChanged: { page.pulls = []; page.pullsLoaded = false; page.pullsError = ""; refresh() }

    readonly property real todayCost: usage.reduce((s, u) => s + (u.cost || 0), 0)
    // (the Done today tile is per scope like its count; the Today card stays server-wide)
    readonly property var scopedUsage: scope === "" ? usage : usage.filter(u => u.project_id === scope)
    readonly property real scopedCost: scopedUsage.reduce((s, u) => s + (u.cost || 0), 0)
    readonly property real scopedTokens: scopedUsage.reduce((s, u) => s + Ui.usageTokens(u), 0)
    readonly property real todayTokens: usage.reduce((s, u) => s + Ui.usageTokens(u), 0)
    readonly property real todayOut: usage.reduce((s, u) => s + (u.output || 0), 0)
    readonly property real todayCached: usage.reduce((s, u) => s + (u.cached || 0), 0)
    // input as Settings → Usage counts it: cache writes in, cache reads apart
    readonly property real todayIn: todayTokens - todayOut - todayCached
    readonly property int todayReq: usage.reduce((s, u) => s + (u.requests || 0), 0)
    readonly property int chatsToday: everyChat.filter(t => (t.created || 0) >= page.dayStart).length

    // ---- the look: Omarchy's, from the live theme ----
    // Numbers and labels are set in the monospace face, and each state keeps its one colour
    // everywhere on the page.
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
        // shown, centred under the header, while the card has nothing to list
        property bool empty: false
        property string emptyText: qsTr("Nothing here yet")
        property string emptyIcon: "circle-dashed"
        signal moreClicked()
        color: Ui.surface
        border.color: Ui.line
        radius: Ui.cardCorner
        clip: true // (a full team or a long PR list must not push the card out of its row)
        // (the content is anchored, so the card carries its own implicit size: a layout
        //  asking for height gets the content's, not zero)
        implicitWidth: 320
        implicitHeight: head.height + (empty ? 108 : body.implicitHeight + 30)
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
                    radius: Ui.thumbCorner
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
                    radius: height / 2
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
                // the card's link, with the Overview panel's arrow (an icon, not a glyph in the text)
                Row {
                    visible: card.more !== ""
                    spacing: 4
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: card.more
                        color: moreHover.hovered ? Ui.strong : Ui.muted
                        font.pixelSize: Ui.fontSmall
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                    }
                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "arrow-right"
                        size: 12
                        color: moreHover.hovered ? Ui.strong : Ui.muted
                        mirror: Qt.application.layoutDirection === Qt.RightToLeft
                    }
                    HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: card.moreClicked() }
                }
            }
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: Ui.line }
        }
        // The rows: one ColumnLayout, in a Flickable, so a card given a fixed height (the
        // second row's cards, on the page or in the column beside) scrolls inside itself
        // instead of stretching the page. Its width is the view's: rows keep fillWidth.
        Flickable {
            id: view
            anchors.left: parent.left; anchors.right: parent.right
            anchors.top: head.bottom; anchors.bottom: parent.bottom
            anchors.margins: 8; anchors.topMargin: 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            contentHeight: body.implicitHeight
            interactive: contentHeight > height
            ColumnLayout { id: body; width: view.width; spacing: 2 }
        }
        Column {
            visible: card.empty
            anchors.horizontalCenter: parent.horizontalCenter
            // (in the middle of the room under the header, however tall the row made the card)
            y: head.height + (card.height - head.height - height) / 2
            spacing: 8
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 36; height: 36
                radius: Ui.rowCorner
                color: page.soft(card.accent, 0.08)
                border.color: page.soft(card.accent, 0.18)
                Icon { anchors.centerIn: parent; name: card.emptyIcon; size: 18; color: page.soft(card.accent, 0.75) }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                textFormat: Text.PlainText
                text: card.emptyText
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
    }
    // A row of a card (GlanceRow.qml: hover lights it, a tap acts; KeyedModel rows keep it)
    component Row_: GlanceRow { objectName: "dashRow" }
    // something that waits for an answer: what it is, a line about it, and what answering takes
    component AskRow: Row_ {
        id: ask
        property var look // Ui.inboxLook
        property string title
        property string note
        Rectangle {
            Layout.preferredWidth: 26; Layout.preferredHeight: 26
            radius: Ui.rowCorner
            color: page.soft(ask.look.tint, 0.14)
            Icon { anchors.centerIn: parent; name: ask.look.icon; size: 14; color: ask.look.tint }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: ask.title
                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: ask.note
                color: Ui.muted; font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
            }
        }
        Rectangle {
            radius: height / 2
            color: page.soft(Ui.accent, 0.14)
            border.color: page.soft(Ui.accent, 0.45)
            implicitWidth: action.implicitWidth + 16
            implicitHeight: 22
            Text {
                id: action
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: ask.look.action
                color: Ui.accentInk; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold
            }
        }
    }
    component Chip: Rectangle {
        id: chip
        default property alias content: row.data
        property string icon: ""
        readonly property bool hovered: chipHover.hovered
        radius: height / 2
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
    // Moving now, in the second row: one height, scrolling inside itself.
    component MovingCard: Card {
        objectName: "dashMoving"
        title: qsTr("Moving now")
        icon: "activity"
        count: String(page.movingRows.length)
        empty: page.movingRows.length === 0 && page.finishedFill.length === 0
        emptyText: qsTr("Nothing moving")
        emptyIcon: "bot"
        Repeater {
            model: KeyedModel { key: "id"; rows: page.movingRows.slice(0, 8) }
            delegate: Row_ {
                id: movRow
                required property var modelData
                readonly property var t: modelData.t
                readonly property var auto: modelData.auto
                readonly property string st: t ? page.stateOf(t) : "error"
                readonly property var h: t ? (backend.helperRev, backend.helper(t.id)) : ({ total: 0, done: 0, current: "", stage: "", subject: "" })
                implicitHeight: 50
                onTapped: auto ? backend.openAutomation(auto.id) : page.openChat(t.id)
                Item {
                    Layout.preferredWidth: 16
                    Layout.fillHeight: true
                    StatusLamp { anchors.centerIn: parent; visible: movRow.st === "working"; status: "running" }
                    Rectangle {
                        anchors.centerIn: parent
                        visible: !movRow.auto && movRow.st !== "working"
                        width: 8; height: 8; radius: height / 2
                        color: page.tint(movRow.st)
                    }
                    Icon { anchors.centerIn: parent; visible: !!movRow.auto; name: "circle-x"; size: 14; color: Ui.bad }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 3
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: movRow.auto ? movRow.auto.name : backend.chatLabel(movRow.t.id)
                        color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: text !== ""
                        textFormat: Text.PlainText
                        text: movRow.auto ? qsTr("Automation · last run failed")
                            : movRow.h.current !== "" ? movRow.h.current
                            : movRow.h.stage !== "" ? movRow.h.stage + (movRow.h.subject !== "" ? " · " + movRow.h.subject : "")
                            : movRow.st === "queued" ? qsTr("Queued: waiting for a free slot")
                            : movRow.st === "needs" ? qsTr("Waiting on you")
                            : movRow.st === "idle" ? page.lastMessage(movRow.t.updated || 0) : ""
                        color: movRow.auto ? Ui.bad : Ui.muted; font.pixelSize: Ui.fontSmall
                        elide: Text.ElideRight
                    }
                }
                Meter {
                    visible: movRow.h.total > 0
                    Layout.preferredWidth: Math.round(Math.min(120, Math.max(48, movRow.width * 0.15))) // (the title keeps its room in a narrow column)
                    implicitHeight: 4
                    share: movRow.h.total ? movRow.h.done / movRow.h.total : 0
                    fill: page.tint(movRow.st)
                }
                Text {
                    visible: text !== ""
                    textFormat: Text.PlainText
                    text: movRow.auto ? page.projectName(movRow.auto.project_id)
                        : [movRow.h.total > 0 ? movRow.h.done + "/" + movRow.h.total : "", movRow.t.role || ""].filter(x => x !== "").join(" · ")
                    color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                }
                Rectangle {
                    visible: !!movRow.auto
                    objectName: "dashMovingOpen"
                    radius: height / 2
                    color: openHover.hovered ? Ui.raised : Ui.surface
                    border.color: Ui.line
                    implicitWidth: openText.implicitWidth + 18
                    implicitHeight: 24
                    Text { id: openText; anchors.centerIn: parent; textFormat: Text.PlainText; text: qsTr("Open"); color: Ui.text; font.pixelSize: Ui.fontSmall }
                    HoverHandler { id: openHover; cursorShape: Qt.PointingHandCursor }
                }
                Text {
                    visible: !movRow.auto
                    Layout.minimumWidth: 34 // (the column lines up; a longer one, "just now", takes its room)
                    Layout.preferredWidth: Math.max(34, implicitWidth)
                    horizontalAlignment: Text.AlignRight
                    textFormat: Text.PlainText
                    text: movRow.t ? schedule.ago(movRow.t.updated || 0, page.now) : ""
                    color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                }
            }
        }
        // what finished today, below what's moving (while there's room for it)
        RowLayout {
            visible: page.finishedFill.length > 0
            Layout.fillWidth: true
            Layout.topMargin: page.movingRows.length ? 10 : 2
            Layout.leftMargin: 8; Layout.rightMargin: 8; Layout.bottomMargin: 2
            spacing: 8
            Text { textFormat: Text.PlainText; text: qsTr("finished today"); color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; font.letterSpacing: 0.6 }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
        }
        Repeater {
            model: KeyedModel { key: "id"; rows: page.finishedFill }
            delegate: Row_ {
                id: doneRow
                required property var modelData
                readonly property var t: modelData
                implicitHeight: 36
                onTapped: page.openChat(t.id)
                Item {
                    Layout.preferredWidth: 16
                    Layout.fillHeight: true
                    Icon { anchors.centerIn: parent; name: "circle-check"; size: 14; color: Ui.ok }
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: backend.chatLabel(doneRow.t.id)
                    color: Ui.text; font.pixelSize: Ui.fontBody
                    elide: Text.ElideRight
                }
                Text {
                    visible: text !== ""
                    textFormat: Text.PlainText
                    text: doneRow.t.role || ""
                    color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                }
                Text {
                    Layout.minimumWidth: 34 // (the column lines up; a longer one, "just now", takes its room)
                    Layout.preferredWidth: Math.max(34, implicitWidth)
                    horizontalAlignment: Text.AlignRight
                    textFormat: Text.PlainText
                    text: schedule.ago(doneRow.t.updated || 0, page.now)
                    color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                }
            }
        }
    }
    // The column beside (Needs you, machines): one height, scrolling as one.
    component RightColumn: Flickable {
        objectName: "dashRightCol"
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: rightCol.implicitHeight
        interactive: contentHeight > height
        ColumnLayout {
            id: rightCol
            width: parent.width
            spacing: 12

    Card {
        Layout.fillWidth: true
        title: qsTr("Needs you")
        icon: "inbox"
        accent: Ui.bad
        count: String(page.inbox.length)
        more: qsTr("Inbox")
        onMoreClicked: page.openInbox()
        empty: page.inbox.length === 0
        emptyText: qsTr("Nothing waiting on you")
        emptyIcon: "check-check"
        Repeater {
            model: KeyedModel { key: "id"; rows: page.inbox.slice(0, 4) }
            delegate: AskRow {
                required property var modelData
                look: Ui.inboxLook(modelData)
                title: Ui.inboxTitle(modelData)
                note: backend.chatLabel(modelData.thread_id) + " · " + schedule.ago(modelData.created || 0, page.now)
                onTapped: page.openInbox()
            }
        }
    }

    Card {
        objectName: "dashMachines"
        Layout.fillWidth: true
        Layout.fillHeight: true // (the column ends level with "Moving now" beside it)
        title: qsTr("Machines")
        icon: "server"
        accent: Ui.link
        count: qsTr("%1 of %2 online").arg(backend.machines.filter(m => m.online).length).arg(backend.machines.length)
        empty: backend.machines.length === 0
        emptyText: qsTr("No machines yet")
        emptyIcon: "hard-drive"
        Repeater {
            model: KeyedModel { key: "id"; rows: backend.machines }
            delegate: Item {
                id: machRow
                required property var modelData
                readonly property var m: modelData
                readonly property var u: page.machUsage[m.id] || {}
                readonly property real cpu: u.cpu ? (u.cpu.percent || 0) / 100 : 0
                readonly property real mem: u.memory && u.memory.total ? (u.memory.used || 0) / u.memory.total : 0
                // the disk images and chats go on (Docker's), else the system's
                readonly property var dk: (u.disks || []).find(d => (d.roles || []).indexOf("docker") >= 0) || (u.disks || [])[0] || null
                readonly property real disk: dk && dk.total ? 1 - (dk.free || 0) / dk.total : 0
                readonly property bool diskLow: !!dk && dk.total > 0 && dk.free < Math.min(Math.max(dk.total * 0.15, 5 * 1073741824), 100 * 1073741824) // (the server's floor: switchboard-core: internal/core/placement.go lowDisk)
                readonly property bool known: !!(u.cpu || u.memory)
                readonly property int nChats: page.allChats.filter(t => (t.machine_id || "") === m.id).length
                // what agents run there beside their chats: "2 Docker · 9.4 GB"
                readonly property string resLine: backend.resourcesSupported ? (backend.resources, Res.machineLine(m)) : ""
                Layout.fillWidth: true
                implicitHeight: 44
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8; anchors.rightMargin: 8
                    spacing: 10
                    Rectangle {
                        Layout.preferredWidth: 7; Layout.preferredHeight: 7; radius: height / 2
                        color: machRow.m.outdated ? Ui.warn : machRow.m.online ? Ui.ok : Ui.bad
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: machRow.m.id === "local" ? qsTr("Control Plane") : (machRow.m.name || machRow.m.hostname || machRow.m.id)
                            color: machRow.m.online ? Ui.strong : Ui.muted
                            font.pixelSize: Ui.fontBody; font.family: Ui.mono; font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            objectName: "dashMachineRes"
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: (machRow.nChats === 1 ? qsTr("1 chat") : qsTr("%1 chats").arg(machRow.nChats)) + (machRow.resLine !== "" ? " · " + machRow.resLine : "")
                            color: Ui.muted; font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                    Text {
                        objectName: "machineOffline"
                        visible: !machRow.m.online || !!machRow.m.outdated
                        textFormat: Text.PlainText
                        // (another build than the server's: updating, or to update by hand)
                        text: machRow.m.outdated ? (machRow.m.outdated.self_update ? qsTr("updating itself") : qsTr("outdated: update it by hand"))
                            : machRow.m.last_seen ? qsTr("offline %1").arg(schedule.ago(machRow.m.last_seen, page.now)) : qsTr("offline")
                        color: machRow.m.outdated ? Ui.warn : Ui.muted
                        font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                    }
                    // the three readings in a line; only one in trouble takes a colour
                    Text {
                        objectName: "dashMachineLoad"
                        visible: !!machRow.m.online && !machRow.m.outdated
                        textFormat: Text.StyledText
                        function part(label, share, bad) {
                            const s = label + " " + Math.round(share * 100) + "%"
                            return bad ? "<font color=\"" + Ui.bad + "\">" + s + "</font>" : s
                        }
                        text: !machRow.known ? qsTr("no reading yet")
                            : [part(qsTr("CPU"), machRow.cpu, machRow.cpu >= 0.9), part(qsTr("RAM"), machRow.mem, machRow.mem >= 0.9),
                               machRow.dk ? part(qsTr("disk"), machRow.disk, machRow.diskLow) : qsTr("disk –")].join(" · ")
                        color: Ui.text; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                    }
                }
                Tip.shown: machHover.hovered && !!machRow.m.online
                Tip.text: machRow.known && machRow.u.memory
                    ? qsTr("%1 of %2 memory").arg(page.fmtBytes(machRow.u.memory.used || 0)).arg(page.fmtBytes(machRow.u.memory.total || 0))
                      + (machRow.dk ? " · " + qsTr("%1 disk free").arg(page.fmtBytes(machRow.dk.free || 0)) : "")
                    : ""
                HoverHandler { id: machHover }
            }
        }
    }
        }
    }
    // The feed's card: its own header (all/unread, mark all read) and one scrolling column of
    // groups. It shares the second row's fixed height with Moving now, so it never grows.
    component FeedCard: Rectangle {
        id: feedCard
        objectName: "dashFeed"
        color: Ui.surface
        border.color: Ui.line
        radius: Ui.cardCorner
        clip: true

        Item {
            id: feedHead
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            height: 44
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14; anchors.rightMargin: 14
                spacing: 9
                Rectangle {
                    Layout.preferredWidth: 24; Layout.preferredHeight: 24
                    radius: Ui.thumbCorner
                    color: page.soft(Ui.accent, 0.14)
                    Icon { anchors.centerIn: parent; name: "notebook-pen"; size: 14; color: Ui.accentInk }
                }
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Feed")
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                }
                Rectangle {
                    visible: page.feedNew > 0
                    radius: height / 2
                    color: page.soft(Ui.accent, 0.16)
                    implicitWidth: feedNewText.implicitWidth + 10
                    implicitHeight: 18
                    Text {
                        id: feedNewText
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: page.feedNew + " " + qsTr("new")
                        color: Ui.accentInk
                        font.pixelSize: Ui.fontSmall; font.family: Ui.mono; font.weight: Font.DemiBold
                    }
                }
                Item { Layout.fillWidth: true }
                RowLayout {
                    spacing: 2
                    visible: backend.feedSupported
                    Repeater {
                        model: [{ all: true, label: qsTr("All") }, { all: false, label: qsTr("Unread") }]
                        delegate: Rectangle {
                            id: seg
                            required property var modelData
                            readonly property bool on: page.feedUnreadOnly !== modelData.all
                            implicitWidth: segText.implicitWidth + 14
                            implicitHeight: 22
                            radius: height / 2
                            color: seg.on ? page.soft(Ui.accent, 0.14) : (segHover.hovered ? Ui.raised : "transparent")
                            border.color: seg.on ? page.soft(Ui.accent, 0.45) : "transparent"
                            Text {
                                id: segText
                                anchors.centerIn: parent
                                textFormat: Text.PlainText
                                text: seg.modelData.label
                                color: seg.on ? Ui.accentInk : Ui.muted
                                font.pixelSize: Ui.fontSmall; font.weight: seg.on ? Font.DemiBold : Font.Normal
                            }
                            HoverHandler { id: segHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: page.feedUnreadOnly = !seg.modelData.all }
                        }
                    }
                }
                Text {
                    id: markAll
                    visible: backend.feedSupported
                    textFormat: Text.PlainText
                    text: qsTr("Mark all read")
                    color: markAllHover.hovered ? Ui.strong : Ui.muted
                    font.pixelSize: Ui.fontSmall
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    HoverHandler { id: markAllHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: backend.feedReadAll(page.scope) }
                }
            }
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: Ui.line }
        }

        Flickable {
            id: feedView
            anchors.left: parent.left; anchors.right: parent.right
            anchors.top: feedHead.bottom; anchors.bottom: parent.bottom
            anchors.margins: 8; anchors.topMargin: 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            contentHeight: feedCol.implicitHeight
            interactive: contentHeight > height
            ColumnLayout {
                id: feedCol
                width: feedView.width
                spacing: 2

                // the read failed (an unreachable server, a refused route): say so, and offer it again
                Column {
                    visible: backend.feedSupported && backend.feedError !== ""
                    Layout.fillWidth: true
                    width: feedCol.width
                    spacing: 8
                    topPadding: 30
                    Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "circle-alert"; size: 18; color: page.soft(Ui.bad, 0.85) }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        textFormat: Text.PlainText
                        text: qsTr("The feed couldn't be read")
                        color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                    }
                    Text {
                        width: Math.min(parent.width - 40, 420)
                        anchors.horizontalCenter: parent.horizontalCenter
                        horizontalAlignment: Text.AlignHCenter
                        textFormat: Text.PlainText
                        text: backend.feedError
                        color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
                    }
                    Chip {
                        anchors.horizontalCenter: parent.horizontalCenter
                        implicitHeight: 26
                        TapHandler { onTapped: backend.loadFeed(page.scope) }
                        Text { textFormat: Text.PlainText; text: qsTr("Try again"); color: Ui.text; font.pixelSize: Ui.fontSmall }
                    }
                }

                // while the first page is on its way: rows of the item's shape, so nothing jumps
                ColumnLayout {
                    visible: backend.feedSupported && !backend.feedLoaded && backend.feedError === ""
                    Layout.fillWidth: true
                    spacing: 12
                    Repeater {
                        model: 3
                        delegate: Item {
                            Layout.fillWidth: true
                            Layout.leftMargin: 8; Layout.rightMargin: 8
                            implicitHeight: 44
                            RowLayout {
                                anchors.fill: parent
                                spacing: 10
                                Rectangle { Layout.preferredWidth: 22; Layout.preferredHeight: 22; radius: Ui.thumbCorner; color: page.soft(Ui.muted, 0.12) }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Rectangle { Layout.fillWidth: true; Layout.maximumWidth: 260; implicitHeight: 9; radius: height / 2; color: page.soft(Ui.muted, 0.16) }
                                    Rectangle { Layout.fillWidth: true; Layout.maximumWidth: 180; implicitHeight: 8; radius: height / 2; color: page.soft(Ui.muted, 0.10) }
                                }
                            }
                        }
                    }
                }

                // empty: what it is, a real example, and two ways in
                Column {
                    visible: backend.feedSupported && backend.feedLoaded && page.feedGroups.length === 0
                    Layout.fillWidth: true
                    width: feedCol.width
                    spacing: 10
                    topPadding: 26
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 36; height: 36
                        radius: Ui.rowCorner
                        color: page.soft(Ui.accent, 0.08)
                        border.color: page.soft(Ui.accent, 0.18)
                        Icon { anchors.centerIn: parent; name: "notebook-pen"; size: 18; color: page.soft(Ui.accentInk, 0.75) }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        textFormat: Text.PlainText
                        text: page.feedUnreadOnly ? qsTr("Nothing unread")
                                                    : qsTr("Nothing posted yet")
                        color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                    }
                    Text {
                        width: Math.min(parent.width - 40, 420)
                        anchors.horizontalCenter: parent.horizontalCenter
                        horizontalAlignment: Text.AlignHCenter
                        textFormat: Text.RichText
                        text: qsTr("Your agents and automations post here: a morning digest, a list of what to look at, a reminder. Ask one to \u201cpost the repo digest to the feed\u201d.")
                        color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
                        linkColor: Ui.accent
                    }
                    RowLayout {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 8
                        Chip {
                            visible: backend.threadId !== ""
                            implicitHeight: 26
                            TapHandler { onTapped: page.openChat(backend.threadId) }
                            Text { textFormat: Text.PlainText; text: qsTr("Ask in your chat"); color: Ui.text; font.pixelSize: Ui.fontSmall }
                        }
                        Chip {
                            implicitHeight: 26
                            TapHandler { onTapped: page.openAutomations() }
                            Text { textFormat: Text.PlainText; text: qsTr("Automations"); color: Ui.text; font.pixelSize: Ui.fontSmall }
                        }
                    }
                    Item { width: 1; height: 8 }
                }

                // one row list, keyed by id: a group header, then its items. A tick or another
                // item changing leaves every row's delegate (its markdown, its hover) in place.
                Repeater {
                    model: KeyedModel {
                        key: "id"
                        rows: backend.feedSupported && backend.feedLoaded && !backend.feedError ? page.feedRows : []
                    }
                    delegate: Item {
                        id: feedRow
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.topMargin: feedRow.modelData.group ? (feedRow.modelData.kind === "looks" ? 2 : 8) : 0
                        implicitHeight: feedRow.modelData.group ? header.implicitHeight + 4 : itemLoader.height

                        RowLayout { // a group's label, its hairline and count
                            id: header
                            visible: feedRow.modelData.group
                            width: parent.width
                            height: implicitHeight
                            spacing: 8
                            Text {
                                textFormat: Text.PlainText
                                text: feedRow.modelData.group ? page.feedGroupLabel(feedRow.modelData) : ""
                                color: feedRow.modelData.tone || Ui.muted
                                font.pixelSize: Ui.fontSmall; font.family: Ui.mono; font.letterSpacing: 0.8
                            }
                            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                            Text {
                                textFormat: Text.PlainText
                                text: feedRow.modelData.count || 0
                                color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                            }
                        }
                        Loader {
                            id: itemLoader
                            active: !feedRow.modelData.group
                            width: parent.width
                            sourceComponent: itemRow
                            // (the row reads its item through the delegate, so an in-place update of
                            // a kept row — a read, a pin, another app's change — shows at once)
                            onLoaded: if (item) item.rowDelegate = feedRow
                        }
                    }
                }

                // the foot: what the feed is, and the page after
                RowLayout {
                    visible: backend.feedLoaded && !backend.feedError && (page.feedGroups.length > 0 || backend.feedNext !== "")
                    Layout.fillWidth: true
                    Layout.leftMargin: 8; Layout.rightMargin: 8
                    Layout.topMargin: 10; Layout.bottomMargin: 2
                    spacing: 6
                    Icon { name: "notebook-pen"; size: 12; color: Ui.muted }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: qsTr("Posted by your agents and automations \u00b7 read items go after 30 days, unread after 90")
                        color: Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight
                    }
                    Text {
                        visible: backend.feedNext !== ""
                        textFormat: Text.PlainText
                        text: qsTr("Older")
                        color: olderHover.hovered ? Ui.strong : Ui.muted
                        font.pixelSize: Ui.fontSmall
                        HoverHandler { id: olderHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: backend.loadMoreFeed() }
                    }
                }
            }
        }

        // one item: a rail while unread, its kind's icon, the title, the source, and its body
        // (read ones keep one line); pin, read and dismiss on hover
        Component {
            id: itemRow
            Item {
                id: fi
                // (the delegate that loaded this row: its modelData is the row, kept live, so a
                // change the model makes in place shows here without a reload)
                property var rowDelegate
                property var item: rowDelegate ? rowDelegate.modelData.item : ({})
                readonly property bool unread: !item.read
                readonly property bool alert: item.kind === "alert"
                readonly property color tone: page.feedTint(item.kind)
                readonly property var labels: item.labels || []
                // Operator posted it (switchboard-core: docs/site/reference/operator.md, "Feed
                // post"): its headset, "from Operator", and nothing in it leads out of the app
                readonly property bool fromOperator: item.from === "operator"
                function sourceLine() {
                    return (fromOperator ? qsTr("from Operator") : item.source)
                           + (page.scope === "" && page.projectName(item.project_id) ? " \u00b7 " + page.projectName(item.project_id) : "")
                }
                readonly property bool hovered: fiHover.hovered
                implicitHeight: fiRow.implicitHeight + (unread ? 18 : 8)
                Layout.fillWidth: true

                // (the rail is the alert's red; no outline around the whole item)
                Rectangle {
                    anchors.fill: parent
                    radius: Ui.rowCorner
                    color: fi.hovered ? Ui.raised : "transparent"
                }
                Rectangle {
                    visible: fi.unread
                    width: 3
                    radius: width / 2
                    color: fi.tone
                    anchors.left: parent.left; anchors.leftMargin: 2
                    anchors.top: parent.top; anchors.topMargin: 6
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                }
                HoverHandler { id: fiHover }

                RowLayout {
                    id: fiRow
                    anchors.left: parent.left; anchors.right: parent.right
                    anchors.top: parent.top; anchors.bottom: parent.bottom
                    anchors.leftMargin: 12; anchors.rightMargin: 8
                    anchors.topMargin: unread ? 8 : 4
                    anchors.bottomMargin: unread ? 10 : 4
                    spacing: 10
                    Rectangle {
                        Layout.preferredWidth: 22; Layout.preferredHeight: 22
                        Layout.alignment: Qt.AlignTop
                        radius: Ui.thumbCorner
                        color: page.soft(fi.tone, fi.unread ? 0.16 : 0.08)
                        Icon {
                            objectName: "feedIcon"
                            anchors.centerIn: parent
                            name: fi.fromOperator ? "headset" : page.feedIcon(fi.item.kind)
                            size: 13
                            color: fi.unread ? fi.tone : page.soft(Ui.muted, 0.9)
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: fi.item.title || ""
                                color: fi.unread ? Ui.strong : Ui.text
                                font.pixelSize: Ui.fontBody
                                font.weight: fi.unread ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                visible: fi.alert && fi.unread && (fi.item.severity === "attention" || fi.item.severity === "urgent")
                                radius: Ui.thumbCorner
                                color: page.soft(Ui.bad, 0.16)
                                implicitWidth: sevText.implicitWidth + 10
                                implicitHeight: 16
                                Text {
                                    id: sevText
                                    anchors.centerIn: parent
                                    textFormat: Text.PlainText
                                    text: (fi.item.severity || "").toUpperCase()
                                    color: fi.item.severity === "urgent" ? Ui.bad : Ui.warn
                                    font.pixelSize: Ui.fontSmall; font.family: Ui.mono; font.letterSpacing: 0.6
                                }
                            }
                            // a read item keeps one line: its source and time beside the title
                            Text {
                                visible: !fi.unread && !fi.hovered
                                textFormat: Text.PlainText
                                text: fi.sourceLine() + " \u00b7 " + page.fmtTime(fi.item.updated || 0)
                                color: Ui.muted; font.pixelSize: Ui.fontSmall
                                elide: Text.ElideRight
                                Layout.maximumWidth: fi.width * 0.52
                            }
                        }
                        // an unread item's source, project and time on a line of their own, so
                        // the title keeps its room however narrow the card is
                        Text {
                            visible: fi.unread
                            textFormat: Text.PlainText
                            text: fi.sourceLine() + " \u00b7 " + page.fmtTime(fi.item.updated || 0)
                            color: Ui.muted; font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        RichMessage {
                            visible: fi.unread && (fi.item.body || "") !== ""
                            Layout.fillWidth: true
                            text: fi.item.body || ""
                            fontSize: Ui.fontBody
                            noLinks: fi.fromOperator
                        }
                        RowLayout {
                            visible: fi.unread && (fi.labels.length > 0 || fi.item.due > 0 || (!fi.fromOperator && (!!fi.item.artifact || !!fi.item.url)))
                            Layout.fillWidth: true
                            spacing: 6
                            Repeater {
                                model: fi.unread ? fi.labels.slice(0, 6) : []
                                delegate: Rectangle {
                                    required property string modelData
                                    radius: Ui.thumbCorner
                                    color: page.soft(Ui.muted, 0.12)
                                    implicitWidth: labText.implicitWidth + 10
                                    implicitHeight: 16
                                    Text {
                                        id: labText
                                        anchors.centerIn: parent
                                        textFormat: Text.PlainText
                                        text: modelData
                                        color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                                    }
                                }
                            }
                            Text {
                                visible: fi.item.due > 0
                                textFormat: Text.PlainText
                                text: page.fmtDue(fi.item)
                                color: fi.item.due < page.now ? Ui.bad : Ui.warn
                                font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                visible: !fi.fromOperator && (!!fi.item.artifact || !!fi.item.url)
                                textFormat: Text.PlainText
                                text: fi.item.artifact ? qsTr("Open the report") : qsTr("Open the link")
                                color: linkHover.hovered ? Ui.strong : Ui.link
                                font.pixelSize: Ui.fontSmall
                                elide: Text.ElideRight
                                Layout.maximumWidth: fi.width * 0.5
                                HoverHandler { id: linkHover; cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: backend.openLink(fi.item.artifact ? "artifact:" + fi.item.artifact : fi.item.url) }
                            }
                        }
                    }
                }
                // the actions, over the item's top right corner on hover: not in the row, so a
                // narrow card's title keeps its room and nothing runs past the edge
                Rectangle {
                    anchors.right: parent.right; anchors.rightMargin: 6
                    anchors.top: parent.top; anchors.topMargin: 8
                    visible: fi.hovered
                    radius: height / 2
                    color: Ui.raised
                    border.color: Ui.line
                    implicitWidth: actionRow.implicitWidth + 4
                    implicitHeight: 24
                    Row {
                        id: actionRow
                        anchors.centerIn: parent
                        spacing: 2
                        Rectangle {
                            objectName: "feedPin"
                            width: 22; height: 22; radius: Ui.thumbCorner
                            color: pinHover.hovered ? Ui.surface : "transparent"
                            Icon { anchors.centerIn: parent; name: "bookmark"; size: 13; color: fi.item.pinned ? Ui.accentInk : Ui.muted }
                            HoverHandler { id: pinHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: backend.patchFeed(fi.item.id, { pinned: !fi.item.pinned }) }
                            Tip.shown: pinHover.hovered
                            Tip.text: fi.item.pinned ? qsTr("Unpin") : qsTr("Pin")
                        }
                        Rectangle {
                            objectName: "feedRead"
                            width: 22; height: 22; radius: Ui.thumbCorner
                            color: readHover.hovered ? Ui.surface : "transparent"
                            Icon { anchors.centerIn: parent; name: fi.unread ? "check" : "undo-2"; size: 13; color: Ui.muted }
                            HoverHandler { id: readHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: backend.patchFeed(fi.item.id, { read: !fi.item.read }) }
                            Tip.shown: readHover.hovered
                            Tip.text: fi.unread ? qsTr("Mark read") : qsTr("Mark unread")
                        }
                        Rectangle {
                            objectName: "feedDismiss"
                            width: 22; height: 22; radius: Ui.thumbCorner
                            color: xHover.hovered ? Ui.surface : "transparent"
                            Icon { anchors.centerIn: parent; name: "x"; size: 13; color: Ui.muted }
                            HoverHandler { id: xHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: page.dismissFeed(fi.item) }
                            Tip.shown: xHover.hovered
                            Tip.text: qsTr("Dismiss")
                        }
                    }
                }
            }
        }
    }
    component Stat: ColumnLayout {
        property string value: ""
        property string label: ""
        property color tone: Ui.strong
        spacing: 2
        Text { textFormat: Text.PlainText; text: value; color: tone; font.pixelSize: Ui.fontHead; font.family: Ui.mono; font.weight: Font.Bold }
        Text { textFormat: Text.PlainText; text: label; color: Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight; Layout.fillWidth: true }
    }

    Toast { id: feedToast; objectName: "feedToast" }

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
                    color: Ui.accentInk
                    font.pixelSize: Ui.fontSmall; font.family: Ui.mono; font.letterSpacing: 1.2
                }
                Text { textFormat: Text.PlainText; text: qsTr("Dashboard"); color: Ui.strong; font.pixelSize: Ui.fontHead; font.weight: Font.Bold }
                Text {
                    textFormat: Text.PlainText
                    text: page.needCount > 0
                          ? qsTr("%1. %2 waiting on you, %3 at work.").arg(page.greeting).arg(page.needCount).arg(page.workingChats.length)
                          : page.workingChats.length > 0
                            ? qsTr("%1. %2 at work, nothing waiting on you.").arg(page.greeting).arg(page.workingChats.length)
                            : qsTr("%1. All quiet.").arg(page.greeting)
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
            }
            Item { Layout.fillWidth: true }
            Chip {
                id: scopeChip
                objectName: "scopeChip"
                Layout.alignment: Qt.AlignBottom
                // a project picked: the chip takes the accent, so a narrowed board shows it is
                readonly property bool narrowed: page.scope !== ""
                color: scopeMenu.visible ? Ui.raised : narrowed ? page.soft(Ui.accent, 0.10) : (scopeChip.hovered ? Ui.raised : Ui.surface)
                border.color: scopeMenu.visible || narrowed ? page.soft(Ui.accent, 0.6) : (scopeChip.hovered ? page.soft(Ui.accent, 0.6) : Ui.line)
                TapHandler { onTapped: scopeMenu.visible ? scopeMenu.close() : scopeMenu.open() }
                Rectangle {
                    implicitWidth: 18; implicitHeight: 18
                    radius: Ui.thumbCorner
                    color: scopeChip.narrowed ? Ui.accent : page.soft(Ui.muted, 0.2)
                    Icon { anchors.centerIn: parent; visible: !scopeChip.narrowed; name: "layers"; size: 12; color: Ui.text }
                    Text {
                        anchors.centerIn: parent
                        visible: scopeChip.narrowed
                        textFormat: Text.PlainText
                        text: page.projectName(page.scope).charAt(0).toUpperCase()
                        color: Ui.accentText
                        font.pixelSize: Ui.fontSmall; font.weight: Font.Bold
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    text: page.scope === "" ? qsTr("All projects") : page.projectName(page.scope)
                    color: scopeChip.narrowed ? Ui.strong : Ui.text
                    font.pixelSize: Ui.fontBody; font.weight: scopeChip.narrowed ? Font.DemiBold : Font.Normal
                }
                Icon {
                    name: "chevron-down"; size: 13; color: Ui.muted
                    rotation: scopeMenu.visible ? 180 : 0
                    Behavior on rotation { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
                }
            }
            Chip {
                Layout.alignment: Qt.AlignBottom
                TapHandler { onTapped: page.refresh() }
                HoverHandler { id: refreshHover }
                Tip.shown: refreshHover.hovered; Tip.text: qsTr("Reload the dashboard")
                Icon { name: "refresh-cw"; size: 13; color: Ui.muted }
                Text { textFormat: Text.PlainText; text: page.fmtTime(page.now); color: Ui.text; font.pixelSize: Ui.fontBody; font.family: Ui.mono }
            }
        }

        // ---- status board: three tiles, each a number and why ----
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
                    implicitHeight: tileRow.implicitHeight + 30
                    radius: Ui.cardCorner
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
                    RowLayout {
                        id: tileRow
                        anchors.left: parent.left; anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: 1
                        anchors.leftMargin: 16; anchors.rightMargin: 16
                        spacing: 14
                        Text {
                            textFormat: Text.PlainText
                            text: tile.modelData.n
                            color: tile.lit ? tile.tone : Ui.muted
                            font.pixelSize: Ui.fontHead; font.family: Ui.mono; font.weight: Font.Bold
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: tile.modelData.label
                                color: Ui.strong
                                font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: tile.modelData.reason
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }
        }

        // ---- the server itself: only while something there waits for you ----
        Card {
            objectName: "dashServer"
            visible: page.serverRows.length > 0
            Layout.fillWidth: true
            title: qsTr("Server")
            icon: "server"
            accent: Ui.bad
            count: String(page.serverRows.length)
            Repeater {
                model: KeyedModel { key: "id"; rows: page.serverRows }
                delegate: AskRow {
                    id: serverRow
                    required property var modelData
                    readonly property var approval: modelData.approval
                    readonly property var item: modelData.item
                    objectName: "dashServerRow"
                    look: Ui.inboxLook(item || { kind: "approval" })
                    // (what the device says it is, quoted as its words: the dialog shows what will run)
                    title: item ? Ui.inboxTitle(item)
                         : approval.purpose ? qsTr("%1 asks: “%2”").arg(approval.device_name).arg(approval.purpose)
                         : qsTr("%1 asks for your approval").arg(approval.device_name)
                    note: approval ? qsTr("%1 left to approve or deny").arg(Ui.countdown(approval.expires_at - page.serverNow))
                        : item.kind === "mcp_auth" ? qsTr("Its tools fail until then; chats carry on without them")
                        : JSON.parse(item.body || "{}").text || ""
                    onTapped: approval ? backend.reviewApproval(approval.id) : Ui.openServerItem(item)
                }
            }
        }

        // ---- second row: the feed | moving now, then needs you and machines ----
        // One instance of each card in a grid: side by side while the page has room for them,
        // one below that (each keeping its height). The feed and Moving now share page.rowH and
        // scroll inside themselves, so their content never moves the widgets below.
        GridLayout {
            id: midRow
            objectName: "dashFeedPair"
            Layout.fillWidth: true
            Layout.preferredHeight: page.pairH
            Layout.minimumHeight: page.pairH
            Layout.maximumHeight: page.pairH
            columns: page.feedWide ? page.midCards : 1
            columnSpacing: 12
            rowSpacing: 12

            FeedCard {
                visible: backend.feedSupported
                Layout.fillWidth: true
                Layout.preferredWidth: 1 // (the pair shares the row evenly, as the board's tiles do)
                Layout.preferredHeight: page.rowH
                Layout.minimumHeight: page.rowH
                Layout.maximumHeight: page.rowH
            }
            MovingCard {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.preferredHeight: page.rowH
                Layout.minimumHeight: page.rowH
                Layout.maximumHeight: page.rowH
            }
            RightColumn {
                Layout.fillWidth: page.feedWide ? false : true
                Layout.preferredWidth: page.feedWide ? 360 : 1
                Layout.maximumWidth: page.feedWide ? 360 : 100000
                Layout.preferredHeight: page.rowH
                Layout.minimumHeight: page.rowH
                Layout.maximumHeight: page.rowH
            }
        }

        // ---- bottom: pull requests | today ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Card {
                objectName: "dashPullsCard"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                title: qsTr("Pull requests")
                icon: "git-pull-request"
                accent: Ui.ok
                count: String(page.pulls.filter(p => p.state === "open").length) // (the open ones)
                empty: page.pullsLoaded && page.pullsError === "" && page.pulls.length === 0
                emptyText: qsTr("No pull requests")
                emptyIcon: "git-pull-request"
                // while the first fan-out is on its way: rows of the PR row's shape, so nothing
                // jumps and the empty state is only ever a real answer (the feed card's skeleton)
                ColumnLayout {
                    objectName: "dashPullsSkeleton"
                    visible: !page.pullsLoaded && !page.pullsErrored
                    Layout.fillWidth: true
                    spacing: 12
                    Repeater {
                        model: 3
                        delegate: Item {
                            Layout.fillWidth: true
                            Layout.leftMargin: 8; Layout.rightMargin: 8
                            implicitHeight: 34
                            RowLayout {
                                anchors.fill: parent
                                spacing: 10
                                Rectangle { Layout.preferredWidth: 15; Layout.preferredHeight: 15; radius: Ui.thumbCorner; color: page.soft(Ui.muted, 0.12) }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Rectangle { Layout.fillWidth: true; Layout.maximumWidth: 240; implicitHeight: 9; radius: height / 2; color: page.soft(Ui.muted, 0.16) }
                                    Rectangle { Layout.fillWidth: true; Layout.maximumWidth: 150; implicitHeight: 8; radius: height / 2; color: page.soft(Ui.muted, 0.10) }
                                }
                            }
                        }
                    }
                }
                // every project's read failed, or the projects list never arrived: say so and
                // offer it again, as the feed card does (a partial answer renders what came back)
                Column {
                    objectName: "dashPullsError"
                    visible: page.pullsErrored
                    Layout.fillWidth: true
                    width: parent.width
                    spacing: 8
                    topPadding: 26
                    Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "circle-alert"; size: 18; color: page.soft(Ui.bad, 0.85) }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        textFormat: Text.PlainText
                        text: qsTr("The pull requests couldn't be read")
                        color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                    }
                    Text {
                        width: Math.min(parent.width - 40, 420)
                        anchors.horizontalCenter: parent.horizontalCenter
                        horizontalAlignment: Text.AlignHCenter
                        textFormat: Text.PlainText
                        text: page.pullsError !== "" ? page.pullsError : qsTr("The project list couldn't be read")
                        color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
                    }
                    Chip {
                        objectName: "dashPullsRetry"
                        anchors.horizontalCenter: parent.horizontalCenter
                        implicitHeight: 26
                        TapHandler { onTapped: { page.pullsError = ""; page.pullsLoaded = false; page.refresh() } }
                        Text { textFormat: Text.PlainText; text: qsTr("Try again"); color: Ui.text; font.pixelSize: Ui.fontSmall }
                    }
                }
                Repeater {
                    model: KeyedModel {
                        key: "project_id,repo,number"
                        rows: page.pulls.slice().sort((a, b) => {
                            const ord = { open: 0, merged: 1, closed: 2 }
                            const oa = ord[a.state], ob = ord[b.state]
                            return (oa === undefined ? 3 : oa) - (ob === undefined ? 3 : ob) || (b.number || 0) - (a.number || 0)
                        }).slice(0, 6)
                    }
                    delegate: Row_ {
                        id: prRow
                        required property var modelData
                        readonly property var pr: modelData
                        readonly property var look: Ui.prLook(pr.state, pr.draft)
                        onTapped: page.openPull(pr)
                        Icon { name: prRow.look.icon; size: 15; color: prRow.look.tint }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: prRow.pr.title
                                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium
                                elide: Text.ElideRight
                            }
                            RowLayout {
                                spacing: 6
                                Text { textFormat: Text.PlainText; text: page.projectName(prRow.pr.project_id) + "#" + prRow.pr.number; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                                Text {
                                    visible: Ui.checksShort(prRow.pr.checks) !== ""
                                    textFormat: Text.PlainText
                                    text: "· " + Ui.checksShort(prRow.pr.checks)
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
                        Stat { Layout.fillWidth: true; Layout.preferredWidth: 1; value: page.fmtTokens(page.todayTokens); label: qsTr("tokens") }
                    }
                    // input (cache reads with it) against output, as one bar
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        Meter {
                            Layout.fillWidth: true
                            implicitHeight: 4
                            share: page.todayTokens ? (page.todayIn + page.todayCached) / page.todayTokens : 0
                            fill: Ui.link
                            color: page.soft(Ui.agent, 0.7)
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Text { textFormat: Text.PlainText; text: qsTr("in %1").arg(page.fmtTokens(page.todayIn)); color: Ui.link; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                            Text { visible: page.todayCached > 0; textFormat: Text.PlainText; text: qsTr("· cached %1").arg(page.fmtTokens(page.todayCached)); color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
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

        // an older server (no "feed" in /whoami): no feed card, one line with the fix
        RowLayout {
            objectName: "dashFeedNotice"
            visible: !backend.feedSupported && backend.server.version !== undefined // (not before /whoami answers)
            Layout.fillWidth: true
            spacing: 6
            Icon { name: "circle-help"; size: 13; color: Ui.muted }
            Text { textFormat: Text.PlainText; text: qsTr("The feed needs a newer server."); color: Ui.muted; font.pixelSize: Ui.fontSmall }
            Text {
                textFormat: Text.PlainText
                text: qsTr("Update in Settings › Server")
                color: Ui.link; font.pixelSize: Ui.fontSmall
                font.underline: updHover.hovered
                HoverHandler { id: updHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: backend.openSettings(3) }
            }
            Item { Layout.fillWidth: true }
        }
        }
    }

    // The scope menu: every project, or all of them, as a dropdown under the chip. Each
    // project shows what it has going (working, needing you); Up/Down and Enter pick.
    readonly property var scopeItems: [{ id: "", name: qsTr("All projects") }].concat(
        backend.projects.map(p => ({ id: p.id, name: p.name || p.id })))
    function scopeCounts(pid) {
        const cs = pid === "" ? allChats : allChats.filter(t => t.project_id === pid)
        return { working: cs.filter(t => stateOf(t) === "working").length, needs: cs.filter(t => stateOf(t) === "needs").length }
    }
    Popup {
        id: scopeMenu
        objectName: "scopeMenu"
        parent: scopeChip
        x: scopeChip.width - width
        y: scopeChip.height + 6
        width: 264
        modal: false
        focus: true
        padding: 6
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        property int hi: 0
        onAboutToShow: hi = Math.max(0, page.scopeItems.findIndex(x => x.id === page.scope))
        function pick(i) { page.scope = page.scopeItems[i].id; close() }
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
            NumberAnimation { property: "y"; from: scopeChip.height; to: scopeChip.height + 6; duration: Ui.normal; easing.type: Easing.OutCubic }
        }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Ui.fast } }
        background: Glass {}
        contentItem: Column {
            spacing: 2
            Keys.onUpPressed: scopeMenu.hi = Math.max(0, scopeMenu.hi - 1)
            Keys.onDownPressed: scopeMenu.hi = Math.min(page.scopeItems.length - 1, scopeMenu.hi + 1)
            Keys.onReturnPressed: scopeMenu.pick(scopeMenu.hi)
            Keys.onEnterPressed: scopeMenu.pick(scopeMenu.hi)
            focus: true
            Text {
                leftPadding: 8; topPadding: 4; bottomPadding: 4
                textFormat: Text.PlainText
                text: qsTr("show work from")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall; font.family: Ui.mono; font.letterSpacing: 0.6
            }
            Repeater {
                model: page.scopeItems
                delegate: Item {
                    id: scopeRow
                    required property var modelData
                    required property int index
                    width: scopeMenu.availableWidth; height: 36
                    readonly property bool on: page.scope === modelData.id
                    readonly property bool all: modelData.id === ""
                    readonly property var n: page.scopeCounts(modelData.id)
                    Rectangle {
                        anchors.fill: parent; radius: Ui.rowCorner
                        color: scopeMenu.hi === scopeRow.index ? page.soft(Ui.accent, 0.12) : "transparent"
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                    }
                    Rectangle { // the picked one's edge, as the sidebar marks its selected row
                        visible: scopeRow.on
                        anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                        width: 3; height: 18; radius: width / 2
                        color: Ui.accent
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10; anchors.rightMargin: 10
                        spacing: 9
                        Rectangle {
                            implicitWidth: 22; implicitHeight: 22
                            radius: Ui.thumbCorner
                            color: scopeRow.on ? page.soft(Ui.accent, 0.18) : page.soft(Ui.muted, 0.18)
                            Icon { anchors.centerIn: parent; visible: scopeRow.all; name: "layers"; size: 13; color: scopeRow.on ? Ui.accentInk : Ui.text }
                            Text {
                                anchors.centerIn: parent
                                visible: !scopeRow.all
                                textFormat: Text.PlainText
                                text: scopeRow.modelData.name.charAt(0).toUpperCase()
                                color: scopeRow.on ? Ui.accentInk : Ui.text
                                font.pixelSize: Ui.fontSmall; font.weight: Font.Bold
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: scopeRow.modelData.name
                            color: scopeRow.on ? Ui.strong : Ui.text
                            font.pixelSize: Ui.fontBody
                            font.weight: scopeRow.on ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }
                        // what the project has going: working, needing you
                        Row {
                            visible: scopeRow.n.working > 0
                            spacing: 4
                            Item { width: 10; height: 14; StatusLamp { anchors.centerIn: parent; status: "running" } }
                            Text { textFormat: Text.PlainText; text: scopeRow.n.working; color: Ui.accentInk; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                        }
                        Tag { visible: scopeRow.n.needs > 0; text: scopeRow.n.needs; tone: Ui.bad; mono: true }
                        Icon { visible: scopeRow.on; name: "check"; size: 14; color: Ui.accentInk }
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) scopeMenu.hi = scopeRow.index }
                    TapHandler { onTapped: scopeMenu.pick(scopeRow.index) }
                }
            }
        }
    }
}
