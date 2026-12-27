import QtQuick
import Switchboard

// What runs beside the open chat (switchboard-core: docs/site/reference/client-contract.md,
// "Chat resources"), in its header: the kinds' icons and a word ("Docker", "Getting ready"; a
// coordinator: how many its agents run). Shown while one is getting ready, starting, running,
// stopping or failed (stopped ones only: the ••• menu's row); turning while one gets ready,
// yellow when one failed. At the tight form only its icons stay: showing that something runs
// is its job. A click opens the list (ResourcesList).
Chip {
    id: chip
    objectName: "resourcesChip"
    property bool tree: false   // a coordinator: its whole tree's
    property bool tight: false  // the header's tight form: icons only
    readonly property var all: (backend.resources, backend.threads, backend.chatResources(backend.threadId, tree))
    readonly property var shownList: all.filter(r => Res.shown(r))
    readonly property var ks: Res.kinds(shownList) // (three kinds: "Docker + 2", the first two icons)
    readonly property bool failed: shownList.some(r => r.state === "failed")
    readonly property bool busy: shownList.some(r => Res.busy(r))
    readonly property string fullText: tree ? String(shownList.length)
                                       : shownList.some(r => r.state === "preparing") ? qsTr("Getting ready") : Res.kindsWord(ks)
    // the widest it gets for this chat (the header's measure: a state change never flips its form)
    readonly property string widestText: tree ? String(Math.max(10, all.length))
                                         : [qsTr("Getting ready"), Res.kindsWord(Res.kinds(all))].reduce((a, b) => fm.advanceWidth(b) > fm.advanceWidth(a) ? b : a)
    readonly property real widestWidth: 14 + 12 + 4 + 16 + Math.ceil(fm.advanceWidth(widestText)) // (padding, two icons, the gaps, the word)
    FontMetrics { id: fm; font.pixelSize: Ui.fontSmall }

    visible: backend.resourcesSupported && shownList.length > 0
    icon: failed ? "triangle-alert" : busy ? "loader" : Res.kindIcon(ks[0] || "")
    // with one kind its icon follows a status icon; with two, the second's
    icon2: ks.length > 1 ? Res.kindIcon(ks[1]) : (failed || busy) && ks.length === 1 ? Res.kindIcon(ks[0]) : ""
    turning: busy && !failed
    text: tight ? "" : fullText
    tint: failed ? Ui.warn : busy ? Ui.accentInk : Ui.text
    clickable: true
    ariaName: qsTr("Resources, %1").arg(Res.chipTip(shownList))
    tip: list.visible ? "" : Res.chipTip(shownList)
    onClicked: list.visible ? list.close() : list.open()
    readonly property alias open: list.visible
    function openList() { list.open() }

    ResourcesList {
        id: list
        tree: chip.tree
        y: chip.height + 6
        x: chip.width - width
    }
}
