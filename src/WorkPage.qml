import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// A project's Work tab (Main.qml): its work in a list, and the piece that is open beside it; in a
// narrow window they take turns. A piece the user opens is marked seen, one that only shows
// because the page did isn't; Mark all seen is in the page's menu.
FocusScope {
    id: wp
    objectName: "workPage"
    property bool sidebarOpen: true
    property string openTab: "" // the view over the window ("" none)
    signal showSidebar()
    signal showChat()
    signal inspect(string tab)
    signal editProject()
    signal openPull(var pr)
    signal openInboxAt(string id)
    signal saveImage(var item, var from)

    readonly property var cards: backend.work.cards || []
    readonly property bool split: width >= 800
    property var now: Date.now()
    Timer { interval: 30000; repeat: true; running: wp.visible; onTriggered: wp.now = Date.now() }
    readonly property alias pictures: viewer
    readonly property bool menuOpen: menu.menuOpen || (opened.item ? opened.item.menuOpen : false)

    // ---- one card, opened: it stays as fresh as the list, its "new since" as it was
    property string openId: ""
    property bool picked: false // opened by the user, not just shown beside the list
    property double since: 0
    property double sinceAt: 0
    readonly property var card: cards.find(c => c.id === openId) || null
    readonly property bool detailed: card !== null && (split || picked)
    function openCard(id) { // (one that isn't here yet opens as it comes)
        const c = cards.find(c => c.id === id)
        if (!c) { wanted = id; wantedAfter = backend.workAsked; backend.loadWork(); return }
        wanted = ""
        if (id !== openId || !picked) leaveCard()
        show(c)
        picked = true
        mark(c)
        if (!split) Qt.callLater(() => { if (opened.item) opened.item.forceActiveFocus() })
    }
    property string wanted: ""
    property int wantedAfter: 0 // (a list asked for before it was wanted says nothing of it)
    property string kept: "" // what was open when the page was left: open again on the way back
    function show(c) {
        since = c.seen
        sinceAt = c.seen_at || 0
        openId = c.id
    }
    function mark(c) { if (c && c.through > c.seen) backend.markWorkSeen([{ id: c.id, through: c.through }]) }
    function leaveCard() { if (picked) mark(card); picked = false } // (what came while it was on screen was seen)
    function back() {
        const id = openId
        leaveCard()
        list.focusRow(id)
    }
    // (beside the list something shows: the first, until the user picks)
    function settleCard() {
        if (!visible) return
        if (wanted !== "" && backend.workLoaded) {
            const id = wanted
            if (cards.some(c => c.id === id)) return openCard(id)
            if (backend.workRead <= wantedAfter) return
            wanted = "" // (no card for it: its chat has it)
            return backend.selectThread(id)
        }
        if (card) return
        picked = false
        const first = ["needs", "ready", "new", "working", "earlier"].map(g => cards.find(c => c.group === g)).find(c => c)
        if (first) show(first); else openId = ""
    }
    onCardsChanged: settleCard()
    onVisibleChanged: {
        if (!visible) { kept = picked ? openId : ""; leaveCard(); openId = ""; list.reset(); return }
        now = Date.now()
        backend.loadWork()
        if (wanted === "" && cards.some(c => c.id === kept)) openCard(kept)
        kept = ""
        settleCard()
    }
    Connections {
        target: backend
        function onProjectClosing() { wp.leaveCard() }
        function onThreadSelected() { if (wp.visible) backend.loadWork() }
    }
    readonly property bool canBack: visible && detailed && !split
    function markAll() { backend.markWorkSeen(cards.filter(c => c.new).map(c => ({ id: c.id, through: c.through }))) }

    function openMedia(c, index) {
        const m = c.proof[index]
        if (!m) return
        if (Ui.isImage(m.mime) || Ui.isVideo(m.mime)) {
            const seen = c.proof.filter(x => Ui.isImage(x.mime) || Ui.isVideo(x.mime))
            viewer.show(seen, seen.indexOf(m))
        } else // a document is read, and commented on, in its chat
            backend.selectThread(c.id)
    }

    // (as in a dialog: the ring shows for the keyboard, not for a click)
    Keys.onShortcutOverride: (e) => { if ([Qt.Key_Tab, Qt.Key_Backtab, Qt.Key_Up, Qt.Key_Down].includes(e.key)) Ui.keyFocus = true; e.accepted = false }
    PointHandler { onActiveChanged: if (active) Ui.keyFocus = false }

    // The picture viewer, as large as the window
    Popup {
        id: viewer
        objectName: "workViewer"
        parent: Overlay.overlay
        width: parent ? parent.width : 0; height: parent ? parent.height : 0
        padding: 0
        modal: true
        focus: true
        closePolicy: Popup.NoAutoClose
        background: null
        function show(items, at) { open(); box.show(items, at) }
        contentItem: Item {
            focus: true
            Keys.onEscapePressed: box.hide()
            Lightbox {
                id: box
                objectName: "workLightbox"
                anchors.fill: parent
                onSaveImage: (item) => wp.saveImage(item, box)
                onShownChanged: if (!shown) viewer.close()
            }
        }
    }

    // ---- header: the project, its tabs, its views ----
    Item {
        id: head
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        height: 48
        IconButton {
            objectName: "workShowSidebar"
            visible: !wp.sidebarOpen
            x: 14; anchors.verticalCenter: parent.verticalCenter
            icon: "panel-left"
            tip: qsTr("Show the sidebar")
            onClicked: wp.showSidebar()
        }
        Text {
            objectName: "workProject"
            anchors.left: parent.left; anchors.leftMargin: wp.sidebarOpen ? 24 : 52
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, tabs.x - anchors.leftMargin - 12)
            textFormat: Text.PlainText
            text: backend.project.name || ""
            color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        ProjectTabs { // (in the middle while there is room, as the chat's header)
            id: tabs
            x: Math.max(0, Math.min((parent.width - width) / 2, side.x - 12 - width))
            anchors.verticalCenter: parent.verticalCenter
            current: "work"
            onPicked: wp.showChat()
        }
        Row {
            id: side
            anchors.right: parent.right; anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12
            ChatDock { id: dock; lean: true; openTab: wp.openTab; onInspect: (tab) => wp.inspect(tab) }
            IconButton { objectName: "workSettings"; icon: "settings"; tip: qsTr("Project settings"); onClicked: wp.editProject() }
            RowMenu {
                id: menu
                objectName: "workMenu"
                items: [{ key: "seen", icon: "check-check", label: qsTr("Mark all seen"), off: !wp.cards.some(c => c.new) },
                        { key: "memory", icon: "book-open", label: qsTr("Memory") },
                        { key: "skills", icon: "wand-sparkles", label: qsTr("Skills") },
                        { key: "tools", icon: "plug", label: qsTr("Connected tools") },
                        { key: "archived", icon: "archive", label: qsTr("Archived chats") },
                        { key: "operator", icon: "headset", label: qsTr("Ask Operator about this chat"), off: !backend.operatorSupported }].filter(i => !i.off)
                onPicked: (k) => {
                    if (k === "seen") wp.markAll()
                    else if (k === "tools") backend.openProjectSettings(backend.projectId, "network")
                    else if (k === "archived") backend.openArchived(backend.projectId)
                    else if (k === "operator") backend.askOperatorAbout(backend.work.chat || backend.threadId)
                    else wp.inspect(k)
                }
            }
        }
    }
    Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: head.bottom; height: 1; color: Ui.line }

    WorkList {
        id: list
        enabled: !wp.menuOpen // (a tap in a menu would also reach the row under it)
        focus: true
        visible: wp.split || !wp.detailed
        anchors.left: parent.left; anchors.top: head.bottom; anchors.bottom: parent.bottom
        width: wp.split && wp.cards.length ? 372 : parent.width
        openId: wp.detailed ? wp.openId : ""
        beside: wp.split
        onOpened: (id) => wp.openCard(id)
        onOpenInboxAt: (id) => wp.openInboxAt(id)
        onLinkActivated: (link) => backend.openLink(link)
    }
    Rectangle { visible: opened.active && wp.split; anchors.left: opened.left; anchors.top: opened.top; anchors.bottom: parent.bottom; width: 1; color: Ui.line }
    Loader {
        id: opened
        enabled: !menu.menuOpen
        anchors.left: wp.split ? list.right : parent.left; anchors.right: parent.right
        anchors.top: list.top; anchors.bottom: parent.bottom
        active: wp.visible && wp.detailed
        sourceComponent: WorkDetail {
            card: wp.card
            since: wp.since
            sinceAt: wp.sinceAt
            now: wp.now
            alone: !wp.split
            onBack: wp.back()
            onOpenChat: backend.selectThread(wp.openId)
            onOpenPull: (pr) => wp.openPull(pr)
            onOpenMedia: (index) => wp.openMedia(wp.card, index)
            onOpenInboxAt: (id) => wp.openInboxAt(id)
            onLinkActivated: (link) => backend.openLink(link)
        }
    }
}
