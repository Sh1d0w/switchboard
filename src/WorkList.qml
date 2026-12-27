import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// A project's work (backend.work; switchboard-core: docs/site/reference/client-contract.md, "Work
// cards"): what needs the user, what is ready, what is new, what runs, and the rest folded. The
// Work tab's list; slim, the one beside the chat, where what waits is answered in place.
FocusScope {
    id: wl
    objectName: "workList"
    property bool slim: false
    property string openId: "" // the card shown beside the list
    property bool beside: false // (it shows, so its row is lit)
    signal opened(string id)
    signal openInboxAt(string id)
    signal openResources()
    signal linkActivated(string link)
    signal leave() // Esc, beside the chat

    property var now: Date.now()
    Timer { interval: 30000; repeat: true; running: wl.visible; onTriggered: wl.now = Date.now() }
    onVisibleChanged: if (visible) now = Date.now(); else if (slim) reset()
    function reset() { showEarlier = false; place = null }

    // ---- data ----
    readonly property string root: backend.threadId
    readonly property var cards: backend.work.cards || []
    readonly property var needs: backend.inbox.filter(i => i.project_id === backend.projectId && !Ui.machineNotice(i)).sort((a, b) => (b.created || 0) - (a.created || 0))
    readonly property var loose: needs.filter(i => !cards.some(c => c.asks.some(a => a.id === i.id))) // (the coordinator's own, a tool's sign-in)
    readonly property var pending: backend.pendingSpawns.filter(p => p.project_id === backend.projectId && (backend.threads, backend.isUnder(p.thread_id, wl.root)))
    readonly property bool none: cards.length + pending.length + loose.length === 0
    property bool showEarlier: false
    // The open card stays in its group once seen: it moves to Earlier when another opens
    property string heldGroup: ""
    onOpenIdChanged: { const c = cards.find(c => c.id === openId); heldGroup = c ? c.group : "" }
    function groupOf(c) { return c.group === "earlier" && c.id === openId && heldGroup !== "" ? heldGroup : c.group }
    function whoOf(item) {
        if (!item.thread_id) return item.kind === "mcp_auth" ? qsTr("Connected tools") : qsTr("Automations")
        return item.thread_id === wl.root ? qsTr("Coordinator") : backend.chatTitle(item.thread_id) || qsTr("a chat")
    }
    function groupRows(key) {
        const rows = cards.filter(c => groupOf(c) === key)
        if (key === "needs") return rows.concat(loose.map(i => ({ id: i.id, kind: "ask", group: "needs", title: Ui.inboxTitle(i), outcome: whoOf(i), updated: i.created || 0 })))
        if (key === "working") return rows.concat(pending.map(p => ({ id: p.id, kind: "pending", group: "working", title: p.role || qsTr("Agent"), outcome: (p.task || "").trim().split("\n")[0], updated: p.created || 0 })))
        return rows
    }
    readonly property var groups: [{ key: "needs", text: qsTr("Needs you") }, { key: "ready", text: qsTr("Ready to merge") }, { key: "new", text: qsTr("New results") },
                                   { key: "working", text: qsTr("Working") }]
    readonly property var resources: !backend.resourcesSupported ? [] : (backend.resources, backend.threads, backend.chatResources(wl.root, true).filter(r => r.state !== "stopped"))

    // ---- the keyboard: Up and Down go from row to row (Tab to what is in one)
    property var place: null // {id, at}: the row it is in; one that goes or moves leaves its place
    readonly property Item focused: visible ? Window.activeFocusItem : null
    onFocusedChanged: {
        if (!focused) return
        const all = rows(), at = all.indexOf(rowOf(focused))
        if (at >= 0) { place = { id: all[at].rowId, at: at }; reveal(all[at]) }
        else if (focused.activeFocusOnTab) place = null // (it went to another control)
        else Qt.callLater(keepPlace)
    }
    onCardsChanged: Qt.callLater(keepPlace)
    function rowOf(item) { for (let p = item; p && p !== wl; p = p.parent) if (p.rowKey && p.rowId !== undefined) return p; return null }
    function rows() { // in the order they show
        const out = []
        const look = (item) => {
            for (const c of item.children) {
                if (!c.visible) continue
                if (c.rowKey) out.push(c)
                else look(c)
            }
        }
        look(col)
        return out.filter(r => r.rowKey.enabled).map(r => ({ r: r, y: r.mapToItem(col, 0, 0).y })).sort((a, b) => a.y - b.y).map(x => x.r)
    }
    function step(e, forward) {
        const all = rows(), row = rowOf(focused), at = all.indexOf(row)
        const to = !forward && row && focused !== row.rowKey ? row : all[at + (forward ? 1 : -1)]
        e.accepted = at >= 0 && !!to
        if (e.accepted) to.rowKey.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
    }
    function reveal(row) {
        const y = row.mapToItem(flick.contentItem, 0, 0).y
        if (y < flick.contentY) flick.contentY = Math.max(0, y - 8)
        else if (y + row.height > flick.contentY + flick.height) flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, y + row.height + 8 - flick.height))
    }
    function dropped() { // the keyboard is on nothing here: not on a control, nor in what is over the list (the picture viewer)
        for (let p = wl; p; p = p.parent) if (p === focused) return true
        return false
    }
    function keepPlace() {
        if (!place || settle.holding || !visible || !dropped()) return
        const all = rows()
        const to = all.find(r => r.rowId === place.id) || all[Math.min(place.at, all.length - 1)]
        if (to) to.rowKey.forceActiveFocus()
    }
    function focusRow(id) {
        const all = rows(), to = all.find(r => r.rowId === id) || (place && place.id === id ? all[Math.min(place.at, all.length - 1)] : all[0])
        if (to) to.rowKey.forceActiveFocus()
        else forceActiveFocus()
    }
    Keys.onPressed: (e) => { // (on the list, no row yet)
        if (e.key === Qt.Key_Escape && slim) { leave(); e.accepted = true }
        else if (e.key === Qt.Key_Down && focused === wl && rows().length) { focusRow(place ? place.id : ""); e.accepted = true }
    }

    property alias settling: settle.holding
    property alias settleMs: settle.ms
    property alias answeredAt: settle.heldAt
    Settle { id: settle; objectName: "workSettle"; onDone: wl.keepPlace() }

    Item {
        visible: wl.none || !backend.workLoaded
        anchors.fill: parent
        Spinner { anchors.centerIn: parent; size: 18; running: parent.visible && !backend.workLoaded && !backend.workError }
        EmptyState {
            anchors.centerIn: parent
            width: Math.min(320, parent.width - 40)
            visible: backend.workLoaded || backend.workError !== ""
            icon: backend.workError !== "" ? "circle-alert" : "list-checks"
            title: backend.workError !== "" ? qsTr("The work couldn't be read") : qsTr("No work yet")
            text: backend.workError !== "" ? backend.workError : qsTr("When the coordinator starts agents, each piece of work shows here: its result, proof and pull requests.")
            actionText: backend.workError !== "" ? qsTr("Try again") : ""
            onAction: backend.loadWork()
        }
    }
    component Head: Text {
        Layout.topMargin: 12; Layout.bottomMargin: 2; Layout.leftMargin: 8
        textFormat: Text.PlainText
        color: Ui.muted
        font.pixelSize: Ui.fontSmall; font.weight: Font.Medium
    }
    component CardRow: WorkRow {
        required property var modelData
        objectName: "workRow"
        row: modelData
        plain: true
        now: wl.now
        chosen: wl.beside && row.id === wl.openId
        onOpened: row.kind === "ask" ? wl.openInboxAt(row.id) : wl.opened(row.id)
    }
    Flickable {
        id: flick
        objectName: "workListScroll"
        visible: backend.workLoaded && !wl.none
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: col.implicitHeight + 24
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 6 }
        ColumnLayout {
            id: col
            readonly property bool ownArrows: true
            Keys.onDownPressed: (e) => wl.step(e, true)
            Keys.onUpPressed: (e) => wl.step(e, false)
            x: wl.slim ? 8 : 12; y: 4
            width: flick.width - 2 * x
            spacing: 2
            Repeater {
                model: wl.groups
                delegate: ColumnLayout {
                    id: grp
                    required property var modelData
                    objectName: "workGroup_" + modelData.key
                    readonly property bool inPlace: wl.slim && modelData.key === "needs"
                    readonly property var rows: inPlace ? wl.needs : wl.groupRows(modelData.key)
                    visible: rows.length > 0
                    Layout.fillWidth: true
                    spacing: 2
                    Head { text: grp.modelData.text }
                    Repeater {
                        model: KeyedModel { key: "id"; rows: grp.inPlace ? grp.rows : [] }
                        delegate: WorkAsk {
                            required property var modelData
                            item: modelData
                            inPlace: true
                            note: (backend.threads, wl.whoOf(modelData))
                            Layout.bottomMargin: 4
                            onNoteTapped: wl.cards.some(c => c.id === modelData.thread_id) ? wl.opened(modelData.thread_id) : open()
                            onOpened: wl.openInboxAt(modelData.id)
                            onAnswered: settle.hold()
                            onLinkActivated: (link) => wl.linkActivated(link)
                        }
                    }
                    Repeater {
                        model: KeyedModel { key: "id"; rows: grp.inPlace ? [] : grp.rows }
                        delegate: CardRow {}
                    }
                }
            }
            ColumnLayout {
                id: past
                readonly property var rows: wl.groupRows("earlier")
                objectName: "workGroup_earlier"
                visible: rows.length > 0
                Layout.fillWidth: true
                Layout.topMargin: 10
                spacing: 2
                GlanceRow {
                    objectName: "workEarlier"
                    readonly property string rowId: "earlier"
                    implicitHeight: 34
                    keyed: true
                    accessibleName: qsTr("Earlier, %1").arg(past.rows.length)
                    Accessible.checkable: true
                    Accessible.checked: wl.showEarlier
                    onTapped: wl.showEarlier = !wl.showEarlier
                    Icon { name: wl.showEarlier ? "chevron-down" : "chevron-right"; size: 14; color: Ui.muted; mirror: !wl.showEarlier && Qt.application.layoutDirection === Qt.RightToLeft }
                    Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: qsTr("Earlier"); color: Ui.muted; font.pixelSize: Ui.fontBody }
                    Text { textFormat: Text.PlainText; text: past.rows.length; color: Ui.muted; font.pixelSize: Ui.fontBody }
                }
                Repeater {
                    model: KeyedModel { key: "id"; rows: wl.showEarlier ? past.rows : [] }
                    delegate: CardRow {}
                }
            }
            GlanceRow { // what runs beside the agents, in a line: the list is the chat's
                id: resLine
                objectName: "workResources"
                readonly property var failed: wl.resources.filter(r => r.state === "failed")
                readonly property var said: failed.length ? failed : wl.resources
                readonly property int chats: new Set(said.map(r => r.thread_id)).size
                readonly property string what: Res.kindsWord(Res.kinds(said))
                readonly property string line: failed.length ? (chats === 1 ? qsTr("%1 couldn't start in 1 chat").arg(what) : qsTr("%1 couldn't start in %2 chats").arg(what).arg(chats))
                                             : chats === 1 ? qsTr("%1 runs in 1 chat").arg(what) : qsTr("%1 runs in %2 chats").arg(what).arg(chats)
                readonly property string rowId: "resources"
                visible: wl.slim && wl.resources.length > 0
                Layout.topMargin: 10
                implicitHeight: 38
                keyed: true
                accessibleName: line
                onTapped: wl.openResources()
                Rectangle { parent: resLine; y: -6; width: parent.width; height: 1; color: Ui.line }
                Icon { name: resLine.said.length ? Res.kindIcon(Res.kinds(resLine.said)[0]) : ""; size: 14; color: resLine.failed.length ? Ui.warn : Ui.muted }
                Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: resLine.line; color: resLine.failed.length ? Ui.warn : Ui.muted; font.pixelSize: Ui.fontBody; elide: Text.ElideRight }
            }
        }
    }
}
