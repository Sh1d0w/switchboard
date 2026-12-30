import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// The Dashboard: a card per project, the one that needs the user first (backend.workAll), what
// waits on the server itself, and the feed beside them. Needs you shows everything that waits, in
// full. Opened from the sidebar or Ctrl+D; it stands in place of the chat.
Rectangle {
    id: page
    objectName: "dashboardPage"
    color: Ui.bg
    focus: true
    signal openChat(string threadId)
    signal openProject(string projectId)
    signal openPull(var pr)
    signal openUsage()
    signal openMedia(var card, int index)

    property string mode: "all" // "needs": everything that waits, in full
    readonly property bool menuOpen: feed.menuOpen || piece.menuOpen
    readonly property alias pieceShown: piece.visible
    function closePiece() { piece.close() }
    function takeFocus() { if (pieceShown) piece.takeFocus(); else forceActiveFocus() }
    readonly property alias needs: needsView
    function openNeeds(id) {
        mode = "needs"
        if (id) needsView.openAt(id)
    }

    property var now: Date.now()
    readonly property bool live: Window.visibility !== Window.Minimized
    readonly property bool watched: visible && live
    // (the server sends no event when it meters a request)
    Timer { interval: 30000; repeat: true; running: page.watched; onTriggered: { page.now = Date.now(); page.readUsage() } }
    Binding { target: backend; property: "workAllReadAfter"; value: page.watched ? 400 : -1 }
    onWatchedChanged: if (watched) Qt.callLater(refresh)
    onVisibleChanged: if (visible) forceActiveFocus(); else { piece.close(); mode = "all" }
    Component.onCompleted: { chatsAt = newestChange(); if (watched) Qt.callLater(refresh) }

    // ---- data ----
    readonly property var work: backend.workAll
    readonly property var projects: {
        const known = {}
        backend.projects.forEach(p => known[p.id] = p)
        const list = (work.projects || []).filter(p => known[p.project_id])
        // (one made a moment ago isn't in the answer yet)
        const missing = !backend.workAllLoaded ? [] : backend.projects.filter(p => !list.some(x => x.project_id === p.id))
        return list.concat(missing.map(p => ({ project_id: p.id, rows: [], more: 0, updated: p.created || 0 }))).map(p => Object.assign({ name: known[p.project_id].name || p.project_id }, p))
    }
    readonly property var serverRows: backend.approvalRequests.map(c => ({ id: c.id, approval: c, item: null }))
        .concat(Ui.serverItems.map(i => ({ id: i.id, approval: null, item: i })))
    readonly property int needCount: Ui.needCount
    property real serverNow: Date.now() + backend.clockOffset // (the approvals count down on the server's clock)
    Timer {
        interval: 1000; repeat: true; triggeredOnStart: true
        running: page.watched && backend.approvalRequests.length > 0
        onTriggered: {
            const before = page.serverNow
            page.serverNow = Date.now() + backend.clockOffset
            if (backend.approvalRequests.some(c => c.expires_at > before && c.expires_at <= page.serverNow)) backend.refreshApprovals() // (one just ran out)
        }
    }
    function refresh() {
        page.now = Date.now()
        backend.loadFeed(feed.scope)
        readUsage()
        if (!backend.workAllSupported) backend.loadDashboardTodos() // (the steps, which GET /work has)
    }

    // ---- today's cost: read on the clock, and soon after a chat changes
    property var usage: []
    property int usageGen: 0
    property int usageLanded: 0
    readonly property real todayCost: usage.reduce((s, u) => s + (u.cost || 0), 0)
    readonly property real todayTokens: usage.reduce((s, u) => s + Ui.usageTokens(u), 0)
    function readUsage() {
        const gen = ++usageGen
        backend.request("GET", "/usage?days=1", null, (e, r) => {
            if (e || gen <= page.usageLanded) return // (an older answer never replaces a newer one's)
            page.usageLanded = gen
            page.usage = r || []
        })
    }
    Timer { id: usageSoon; interval: 1500; onTriggered: if (page.watched) page.readUsage() }
    property real chatsAt: 0
    function newestChange() {
        let at = 0
        for (const t of backend.rawThreads) at = Math.max(at, t.updated || 0, t.created || 0)
        return at
    }
    Connections {
        target: backend
        function onThreadsChanged() {
            const at = page.newestChange(), seen = page.chatsAt
            page.chatsAt = Math.max(seen, at)
            if (!page.watched) return
            if (!backend.workAllSupported) backend.loadDashboardTodos()
            if (seen > 0 && at > seen && !usageSoon.running) usageSoon.start()
        }
    }
    function fmtTokens(n) {
        if (n >= 1e6) return (n / 1e6).toLocaleString(Qt.locale(), 'f', 2) + "M"
        if (n >= 1e3) return Math.round(n / 1e3).toLocaleString(Qt.locale(), 'f', 0) + "K"
        return Number(n).toLocaleString(Qt.locale(), 'f', 0)
    }

    // ---- toolbar ----
    RowLayout {
        id: bar
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.leftMargin: 24; anchors.rightMargin: 24
        height: 64
        spacing: 16
        visible: !piece.visible
        Text { textFormat: Text.PlainText; text: qsTr("Dashboard"); color: Ui.strong; font.pixelSize: Ui.fontHead; font.weight: Font.DemiBold }
        Item { Layout.fillWidth: true }
        PrimaryButton {
            objectName: "dashCost"
            visible: page.todayTokens > 0 && page.width >= 520
            quiet: true; flat: true
            text: page.todayCost > 0 ? qsTr("$%1 today").arg(page.todayCost.toLocaleString(Qt.locale(), 'f', 2)) : qsTr("%1 tokens today").arg(page.fmtTokens(page.todayTokens))
            onClicked: page.openUsage()
            Tip.shown: pointed
            Tip.text: qsTr("%1 tokens today").arg(page.fmtTokens(page.todayTokens))
        }
        Segmented {
            objectName: "dashMode"
            cellMin: page.width < 560 ? 88 : 112
            current: page.mode
            options: [{ key: "all", label: qsTr("All") }, { key: "needs", label: page.needCount > 0 ? qsTr("Needs you %1").arg(page.needCount) : qsTr("Needs you") }]
            onPicked: (k) => { piece.close(); page.mode = k }
        }
    }

    // ---- the feed's column, or its place under the cards ----
    readonly property bool wide: width >= 960
    readonly property bool feedBeside: feed.wanted && wide && mode === "all"
    readonly property int feedWidth: Math.round((width - 72) * 2 / 5) // (cards to feed 3:2, without the three 24 px gutters)

    Flickable {
        id: scroll
        objectName: "dashScroll"
        enabled: !page.menuOpen // (a tap in the menu would also reach the row under it)
        visible: !piece.visible
        anchors.left: parent.left; anchors.right: feedSide.left
        anchors.top: bar.bottom; anchors.bottom: parent.bottom
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: rootCol.implicitHeight + 32
        onContentHeightChanged: Qt.callLater(needsView.revealMarked) // (cards above it still taking their height)
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        ColumnLayout {
            id: rootCol
            readonly property int room: scroll.width - 24 - (page.feedBeside ? 0 : 24)
            width: page.mode === "needs" ? Math.min(760, room) : room
            x: 24 + (page.mode === "needs" ? Math.max(0, (room - width) / 2) : 0); y: 4
            spacing: 16

            NeedsYouView {
                id: needsView
                visible: page.mode === "needs"
                Layout.fillWidth: true
                onRevealed: (card) => scroll.contentY = Math.max(0, Math.min(scroll.contentHeight - scroll.height, card.mapToItem(scroll.contentItem, 0, 0).y - 8))
            }

            // the work couldn't be read: what was read before stays
            RowLayout {
                objectName: "dashError"
                visible: page.mode === "all" && backend.workAllError !== ""
                Layout.fillWidth: true
                spacing: 10
                Icon { name: "circle-alert"; size: 16; color: Ui.bad }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: qsTr("The work couldn't be read: %1").arg(backend.workAllError)
                    color: Ui.text; font.pixelSize: Ui.fontBody
                    wrapMode: Text.Wrap
                }
                PrimaryButton { objectName: "dashRetry"; quiet: true; implicitHeight: 30; text: qsTr("Try again"); onClicked: { backend.loadWorkAll(); page.refresh() } }
            }

            Rectangle { // the server itself, only while something there waits
                objectName: "dashServer"
                visible: page.mode === "all" && page.serverRows.length > 0
                Layout.fillWidth: true
                implicitHeight: serverCol.implicitHeight + 16
                radius: Ui.cardCorner
                color: Ui.surface
                border.color: Ui.line
                ColumnLayout {
                    id: serverCol
                    x: 8; y: 8
                    width: parent.width - 16
                    spacing: 2
                    Text {
                        Layout.leftMargin: 8
                        Layout.preferredHeight: 40
                        verticalAlignment: Text.AlignVCenter
                        textFormat: Text.PlainText
                        text: qsTr("Server")
                        color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold
                    }
                    Repeater {
                        model: KeyedModel { key: "id"; rows: page.serverRows }
                        delegate: GlanceRow {
                            id: serverRow
                            required property var modelData
                            readonly property var approval: modelData.approval
                            readonly property var item: modelData.item
                            readonly property var look: Ui.inboxLook(item || { kind: "approval" })
                            objectName: "dashServerRow"
                            implicitHeight: serverWords.implicitHeight + 18
                            onTapped: approval ? backend.reviewApproval(approval.id) : Ui.openServerItem(item)
                            Item {
                                Layout.preferredWidth: 18; Layout.preferredHeight: 18
                                Layout.alignment: Qt.AlignTop
                                Layout.topMargin: 9
                                Icon { anchors.centerIn: parent; name: serverRow.look.icon; size: 16; color: serverRow.look.tint }
                            }
                            ColumnLayout {
                                id: serverWords
                                Layout.fillWidth: true
                                spacing: 2
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    // (what the device says it is, quoted as its words: the dialog shows what will run)
                                    text: serverRow.item ? Ui.inboxTitle(serverRow.item)
                                        : serverRow.approval.purpose ? qsTr("%1 asks: “%2”").arg(serverRow.approval.device_name).arg(serverRow.approval.purpose)
                                        : qsTr("%1 asks for your approval").arg(serverRow.approval.device_name)
                                    color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: serverRow.approval ? qsTr("%1 left to approve or deny").arg(Ui.countdown(serverRow.approval.expires_at - page.serverNow))
                                        : serverRow.item.kind === "mcp_auth" ? qsTr("Its tools fail until then; chats carry on without them")
                                        : JSON.parse(serverRow.item.body || "{}").text || ""
                                    color: Ui.muted; font.pixelSize: Ui.fontBody
                                    elide: Text.ElideRight
                                }
                            }
                            PrimaryButton { implicitHeight: 30; quiet: true; text: serverRow.look.action; onClicked: serverRow.tapped() }
                        }
                    }
                }
            }

            Repeater { // the first answer is on its way: cards of the same shape
                model: page.mode === "all" && !backend.workAllLoaded && backend.workAllError === "" ? 3 : 0
                delegate: Rectangle {
                    objectName: "dashSkeleton"
                    Layout.fillWidth: true
                    implicitHeight: 120
                    radius: Ui.cardCorner
                    color: Ui.surface
                    border.color: Ui.line
                    Column {
                        x: 16; y: 18
                        spacing: 14
                        Repeater {
                            model: [140, 320, 260]
                            Rectangle { required property int modelData; width: modelData; height: 10; radius: height / 2; color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.14) }
                        }
                    }
                }
            }
            Repeater {
                model: KeyedModel { key: "project_id"; rows: page.projects }
                delegate: DashProject {
                    required property var modelData
                    visible: page.mode === "all"
                    project: modelData
                    name: modelData.name
                    now: page.now
                    onOpenProject: page.openProject(project.project_id)
                    onOpenRow: (row) => {
                        if (row.kind === "automation") backend.openAutomation(row.id)
                        else if (row.kind !== "agent" || !backend.workSupported || !project.chat) page.openChat(row.id)
                        else page.openPiece(project, row.id)
                    }
                    onOpenPull: (pr) => page.openPull(Object.assign({ project_id: project.project_id }, pr))
                    onOpenInboxAt: (id) => page.openNeeds(id)
                    onAnswered: settle.hold()
                    onLinkActivated: (link) => { if (project.project_id !== backend.projectId) page.openProject(project.project_id); backend.openLink(link) }
                }
            }
            Item { id: feedBelow; visible: feed.wanted && !page.feedBeside && page.mode === "all"; Layout.fillWidth: true; Layout.topMargin: 8; implicitHeight: feed.implicitHeight }

            RowLayout { // an older server has no feed: one line with the fix
                objectName: "dashFeedNotice"
                visible: page.mode === "all" && !backend.feedSupported && backend.server.version !== undefined // (not before /whoami answers)
                Layout.fillWidth: true
                spacing: 6
                Icon { name: "circle-help"; size: 13; color: Ui.muted }
                Text { textFormat: Text.PlainText; text: qsTr("The feed needs a newer server."); color: Ui.muted; font.pixelSize: Ui.fontBody }
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Update in Settings › Server")
                    color: Ui.link; font.pixelSize: Ui.fontBody
                    font.underline: updHover.hovered
                    HoverHandler { id: updHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: backend.openSettings(3) }
                }
                Item { Layout.fillWidth: true }
            }
        }
    }
    Flickable {
        id: feedSide
        anchors.right: parent.right; anchors.top: bar.bottom; anchors.bottom: parent.bottom
        width: page.feedBeside ? page.feedWidth + 48 : 0
        visible: page.feedBeside && !piece.visible
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: feed.implicitHeight + 32
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        Item { id: feedBesideBox; x: 24; width: page.feedWidth; height: feed.implicitHeight }
    }
    DashFeed {
        id: feed
        parent: page.feedBeside ? feedBesideBox : feedBelow
        width: parent ? parent.width : 0
        height: implicitHeight
        now: page.now
        // (an alert that is a row of its project's card isn't said twice)
        shownElsewhere: [].concat(...page.projects.map(p => p.rows.filter(r => r.kind === "alert").map(r => r.id)))
        // The toast's Undo puts a dismissed item back; the event patches it home.
        onDismissed: (item) => {
            backend.patchFeed(item.id, { dismissed: true })
            feedToast.show(qsTr("Dismissed \u201c%1\u201d").arg(item.title), qsTr("Undo"), () => backend.patchFeed(item.id, { dismissed: false }))
        }
    }
    // ---- a piece of work, over all of it: Back finds the page as it was left
    property Item openedFrom: null
    function openPiece(project, id) {
        openedFrom = Window.activeFocusItem
        piece.open(project.project_id, project.chat, id)
    }
    DashPiece {
        id: piece
        anchors.fill: parent
        visible: piece.piece !== null && page.mode === "all"
        now: page.now
        onClosed: if (page.visible) (page.openedFrom && page.openedFrom.visible ? page.openedFrom : page).forceActiveFocus()
        onOpenChat: (id) => page.openChat(id)
        onOpenPull: (pr) => page.openPull(pr)
        onOpenMedia: (card, index) => page.openMedia(card, index)
        onOpenInboxAt: (id) => page.openNeeds(id)
    }
    Settle { id: settle; objectName: "dashSettle"; anchors.fill: scroll }
    Toast { id: feedToast; objectName: "feedToast" }
}
