import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// A piece of work opened from the Dashboard, over it. It reads the piece's own project
// (backend.work is the open project's), so the open project stays as it is.
Rectangle {
    id: dp
    objectName: "dashPiece"
    color: Ui.bg
    property var piece: null // {project, chat, id}
    property var card: null
    property double since: 0
    property double sinceAt: 0
    property string error: ""
    property var now: Date.now()
    readonly property bool menuOpen: detail.item ? detail.item.menuOpen : false
    signal closed()
    signal openChat(string id)
    signal openPull(var pr)
    signal openMedia(var card, int index)
    signal openInboxAt(string id)

    function open(project, chat, id) {
        card = null
        error = ""
        marked = 0
        piece = { project: project, chat: chat, id: id }
        read()
        forceActiveFocus()
    }
    function takeFocus() { (detail.item || dp).forceActiveFocus() }
    function close() {
        if (!piece) return
        mark() // (what came while it was on screen was seen)
        piece = null
        card = null
        closed()
    }

    // ---- one read at a time, once more for what changed meanwhile
    property bool reading: false
    property bool again: false
    function read() {
        if (!piece) return
        if (reading) { again = true; return }
        reading = true
        const of = piece.id
        backend.request("GET", "/projects/" + encodeURIComponent(piece.project) + "/work?chat=" + encodeURIComponent(piece.chat), null, (e, r) => {
            dp.reading = false
            if (dp.piece && dp.piece.id === of) dp.landed(e, r)
            else dp.again = true
            if (!dp.again) return
            dp.again = false
            dp.read()
        })
    }
    function landed(e, r) {
        error = e || ""
        if (e) return // (what was read before stays on screen)
        const c = (r.cards || []).find(c => c.id === piece.id)
        if (!c) { // (no card for it: its chat has it)
            const id = piece.id, shown = card !== null
            close()
            if (!shown) openChat(id)
            return
        }
        const first = card === null, keyed = dp.activeFocus
        if (first) { since = c.seen; sinceAt = c.seen_at || 0 }
        card = c
        if (first) mark()
        if (keyed) Qt.callLater(takeFocus)
    }
    property double marked: 0 // posted, perhaps not read back yet
    function mark() {
        if (!card || card.through <= Math.max(card.seen, marked)) return
        marked = card.through
        const of = piece
        backend.request("POST", "/projects/" + encodeURIComponent(piece.project) + "/work/seen", { chat: piece.chat, cards: [{ id: card.id, through: card.through }] },
                        (e) => { if (e) { backend.toast(e); if (dp.piece === of) dp.marked = 0 } dp.read() })
    }
    Timer { id: soon; interval: 150; onTriggered: dp.read() }
    Connections {
        target: backend
        function onWorkMoved(project) { if (dp.piece && (project === "" || project === dp.piece.project) && !soon.running) soon.start() }
    }

    // (as on the Work tab: the ring shows for the keyboard, not for a click)
    Keys.onShortcutOverride: (e) => { if ([Qt.Key_Tab, Qt.Key_Backtab].includes(e.key)) Ui.keyFocus = true; e.accepted = false }
    Item { // (over the rest, which would take the press first)
        anchors.fill: parent
        z: 1000
        PointHandler { onActiveChanged: if (active) Ui.keyFocus = false }
    }

    IconButton { // (until the piece is here, with its own)
        objectName: "dashPieceBack"
        visible: !dp.card
        x: 24; y: 16
        icon: "arrow-left"
        tip: qsTr("Back to the Dashboard")
        onClicked: dp.close()
    }
    Spinner { anchors.centerIn: parent; size: 18; running: dp.visible && !dp.card && dp.error === ""; visible: running }
    EmptyState {
        objectName: "dashPieceError"
        anchors.centerIn: parent
        width: Math.min(320, parent.width - 40)
        visible: !dp.card && dp.error !== ""
        icon: "circle-alert"
        title: qsTr("The work couldn't be read")
        text: dp.error
        actionText: qsTr("Try again")
        onAction: { dp.error = ""; dp.read() }
    }
    Loader {
        id: detail
        anchors.fill: parent
        active: dp.card !== null
        sourceComponent: WorkDetail {
            card: dp.card
            since: dp.since
            sinceAt: dp.sinceAt
            now: dp.now
            alone: true
            backTip: qsTr("Back to the Dashboard")
            onBack: dp.close()
            onOpenChat: dp.openChat(dp.card.id)
            onOpenPull: (pr) => dp.openPull(Object.assign({ project_id: dp.piece.project }, pr))
            onOpenMedia: (index) => dp.openMedia(dp.card, index)
            onOpenInboxAt: (id) => dp.openInboxAt(id)
            // (an artifact shows among its own project's)
            onOpenArtifact: (id) => { backend.selectProjectBehind(dp.piece.project); backend.openArtifact(id, 0, false, true) }
            onLinkActivated: (link) => {
                if (link.toLowerCase().startsWith("artifact:")) backend.selectProjectBehind(dp.piece.project)
                backend.openLink(link)
            }
        }
    }
}
