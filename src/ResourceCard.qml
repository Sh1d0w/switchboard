import QtQuick
import Switchboard

// A chat's resource getting ready for the first time on its machine (its Docker's VM image being
// built, then the VM started), step by step, in the start card's place and look: shown once the
// preparation has taken 4 s, or at once for a download, through the start, and a moment after it
// runs with every step's time. A start on a prepared machine (its steps are `start` alone) never
// shows it: the chip's "Starting" says enough. Fed by the resource's `progress` (steps, step,
// took), which the server keeps from preparing to running (switchboard-core:
// docs/site/reference/client-contract.md, "Chat resources"; RES-009).
Item {
    id: card
    objectName: "resourceCard"
    property string threadId: backend.threadId
    property real columnWidth: 760
    property bool animated: true
    property double now: Date.now()
    property int after: 4000  // a preparation in steps shows once it has taken this long (ms; tests)
    property int linger: 6000 // how long it stays once it runs, its times shown (ms)
    readonly property var all: (backend.resources, backend.chatResources(threadId, false))
    function firstUse(x) { return ((x.progress || {}).steps || []).some(s => s !== "start") }
    // the first use being prepared or started (or just started), first in kind order
    readonly property var r: all.find(x => firstUse(x) && backend.resourcePreparingSince(x.id) > 0
                                           && (Res.busy(x) || (x.state === "running" && now - backend.resourceReadyAt(x.id) < linger))) || null
    readonly property double since: r ? backend.resourcePreparingSince(r.id) : 0
    readonly property bool ready: !!r && r.state === "running"
    readonly property var progress: r && r.progress ? r.progress : ({})
    readonly property var took: progress.took || ({})
    readonly property bool shown: !!r && since > 0 && (progress.unit === "bytes" || (ready ? backend.resourceReadyAt(r.id) : now) - since >= after)
    readonly property var steps: r ? (progress.steps || []) : []
    readonly property string current: !r || ready ? "" : (progress.step || steps[0] || "")
    readonly property string machine: r ? (r.machine || qsTr("the machine")) : ""
    // the whole start's time: the steps' own once it runs, else this app's clock
    readonly property double spent: { let n = 0; for (const s of steps) n += Number(took[s] || 0); return ready && n > 0 ? n : now - since }

    function title(step) {
        if (r && r.kind === "docker") {
            switch (step) {
            case "image": return qsTr("VM image")
            case "start": return qsTr("Starting Docker")
            }
        }
        if (r && r.kind === "android") return Res.deviceStep(step, r.detail)
        if (r && r.kind === "browser") return Res.browserStep(step)
        return step === "start" ? qsTr("Starting") : step
    }
    function note() {
        if (!r) return ""
        if (ready) return r.kind === "android" ? qsTr("Later devices start in under a minute.")
                        : r.kind === "browser" ? qsTr("Later browsers start in about a second.") : qsTr("Later chats start %1 in seconds.").arg(Res.kindName(r.kind))
        return r.kind === "docker" ? qsTr("%1 builds this once. Later chats start Docker in seconds.").arg(card.machine)
             : r.kind === "android" ? qsTr("%1 downloads this once. Later devices start in under a minute, for every chat on it.").arg(card.machine)
             : r.kind === "browser" ? qsTr("%1 builds the browser's root and downloads Chrome once. Later browsers start in about a second, for every chat on it.").arg(card.machine)
             : qsTr("%1 prepares this once.").arg(card.machine)
    }
    function detail(step, st) {
        if (st === "now" && r) {
            // (the current step's clock: the start's, less the steps done before it)
            let before = 0
            for (const s of steps) { if (s === step) break; before += Number(took[s] || 0) }
            const t = Ui.clock(Math.max(0, now - since - before))
            const p = progress
            return r.state === "preparing" && p.unit === "bytes" && Number(p.total || 0) > 0 ? qsTr("%1 · %2").arg(Res.bytesOf(p.done || 0, p.total)).arg(t) : t
        }
        return st === "done" && took[step] !== undefined ? Ui.clock(Math.max(1000, Number(took[step]))) : ""
    }

    height: shown ? box.height + 16 : 0
    opacity: shown ? 1 : 0
    visible: height > 0
    clip: true
    Behavior on height { enabled: card.animated; NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    Behavior on opacity { enabled: card.animated; NumberAnimation { duration: Ui.normal } }
    Timer { interval: 1000; repeat: true; running: !!card.r; triggeredOnStart: true; onTriggered: card.now = Date.now() }

    Rectangle {
        id: box
        x: (card.width - width) / 2
        y: 4
        width: Math.min(card.columnWidth, card.width - 48)
        height: col.implicitHeight + 28
        radius: Ui.cardCorner
        color: Ui.surface
        border.color: Ui.line
        Column {
            id: col
            x: 18; y: 14
            width: box.width - 36
            spacing: 10
            Item { // what, where, and for how long
                width: parent.width
                height: 20
                Row {
                    spacing: 10
                    anchors.verticalCenter: parent.verticalCenter
                    Spinner { visible: !card.ready; size: 14; running: card.shown && !card.ready; anchors.verticalCenter: parent.verticalCenter }
                    Icon { visible: card.ready; name: "circle-check"; size: 14; color: Ui.ok; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        objectName: "resourceCardTitle"
                        width: Math.min(implicitWidth, col.width - 24 - clock.implicitWidth - 12)
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        readonly property string what: !card.r ? "" : card.r.kind === "android" ? qsTr("Android") : Res.kindName(card.r.kind)
                        readonly property bool browser: !!card.r && card.r.kind === "browser"
                        text: !card.r ? "" : card.ready ? (browser ? qsTr("Browser ready on %1").arg(card.machine) : qsTr("%1 ready on %2").arg(what).arg(card.machine))
                                                        : (browser ? qsTr("Getting the browser ready on %1").arg(card.machine) : qsTr("Getting %1 ready on %2").arg(what).arg(card.machine))
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody
                        font.weight: Font.DemiBold
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                Text {
                    id: clock
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    objectName: "resourceCardClock"
                    text: card.since > 0 ? Ui.clock(card.spent) : ""
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.family: Ui.mono
                }
            }
            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: card.note()
                color: Ui.muted
                font.pixelSize: Ui.fontBody
                wrapMode: Text.Wrap
                lineHeight: 1.15
            }
            Column {
                width: parent.width
                spacing: 2
                Repeater {
                    model: card.steps
                    delegate: Column {
                        id: row
                        required property string modelData
                        required property int index
                        readonly property int at: card.ready ? card.steps.length : Math.max(0, card.steps.indexOf(card.current))
                        readonly property string st: index < at ? "done" : index === at ? "now" : "next"
                        width: parent.width
                        Item {
                            width: parent.width
                            height: 26
                            Item {
                                id: mark
                                width: 16; height: 16
                                anchors.verticalCenter: parent.verticalCenter
                                Spinner { anchors.centerIn: parent; size: 13; running: row.st === "now" && card.shown }
                                Icon {
                                    anchors.centerIn: parent
                                    visible: row.st !== "now"
                                    name: row.st === "done" ? "circle-check" : "circle"
                                    size: 14
                                    color: row.st === "done" ? Ui.ok : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.5)
                                }
                            }
                            Text {
                                objectName: "resourceCardStep"
                                anchors.left: mark.right
                                anchors.leftMargin: 10
                                anchors.right: info.left
                                anchors.rightMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: card.title(row.modelData)
                                elide: Text.ElideRight
                                color: row.st === "now" ? Ui.text : row.st === "done" ? Ui.muted : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.6)
                                font.pixelSize: Ui.fontBody
                                font.weight: row.st === "now" ? Font.Medium : Font.Normal
                            }
                            Text {
                                id: info
                                objectName: "resourceCardTime"
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: card.detail(row.modelData, row.st)
                                color: row.st === "now" ? Ui.text : Ui.muted
                                font.pixelSize: Ui.fontSmall
                                font.family: Ui.mono
                            }
                        }
                        Text { // the step's own words, under it (the server's: "Building the VM image on gmktec (12 steps done)")
                            objectName: "resourceCardText"
                            visible: row.st === "now" && !!card.r && Res.busy(card.r) && text !== ""
                            x: 26
                            width: parent.width - 26
                            textFormat: Text.PlainText
                            text: card.progress.text || ""
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                        }
                        ProgressLine {
                            visible: row.st === "now" && !!card.r && card.r.state === "preparing" // (total 0: not known yet, indeterminate)
                            x: 26
                            width: parent.width - 26
                            share: Number(card.progress.total || 0) > 0 ? Number(card.progress.done || 0) / Number(card.progress.total) : -1
                        }
                    }
                }
            }
        }
    }
}
