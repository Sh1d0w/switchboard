import QtQuick
import Switchboard

// A chat's resource getting ready for the first time on its machine (its Docker's VM image being
// built), step by step, in the start card's place and look: shown once the preparation has taken
// 4 s, or at once for a download, and until the resource leaves preparing and starting. A start
// on a prepared machine never shows it (the chip's "Starting" says enough). Fed by the
// resource's progress (switchboard-core: docs/site/reference/client-contract.md, "Chat
// resources"); the steps are kept through the start (the server drops them there).
Item {
    id: card
    objectName: "resourceCard"
    property string threadId: backend.threadId
    property real columnWidth: 760
    property bool animated: true
    property double now: Date.now()
    property int after: 4000 // a preparation in steps shows once it has taken this long (ms; tests)
    readonly property var all: (backend.resources, backend.chatResources(threadId, false))
    // the one being prepared (or starting after it was), first in kind order
    readonly property var r: all.find(x => x.state === "preparing" || (x.state === "starting" && backend.resourcePreparingSince(x.id) > 0)) || null
    readonly property double since: r ? backend.resourcePreparingSince(r.id) : 0
    readonly property var progress: r && r.progress ? r.progress : ({})
    readonly property bool shown: !!r && since > 0 && (progress.unit === "bytes" || now - since >= after)
    readonly property var steps: {
        if (!r) return []
        const kept = backend.resourceSteps(r.id)
        return kept.length > 0 ? kept : [progress.step || "image", "start"]
    }
    readonly property string current: !r ? "" : r.state === "starting" ? "start" : (progress.step || steps[0] || "")
    readonly property string machine: r ? (r.machine || qsTr("the machine")) : ""

    function title(step) {
        if (r && r.kind === "docker") {
            switch (step) {
            case "image": return qsTr("VM image")
            case "disk": return qsTr("The project's disk")
            case "start": return qsTr("Starting Docker")
            }
        }
        return step === "start" ? qsTr("Starting") : step
    }
    function note() {
        if (!r) return ""
        return r.kind === "docker" ? qsTr("%1 builds this once. Later chats start Docker in seconds.").arg(card.machine)
                                   : qsTr("%1 prepares this once.").arg(card.machine)
    }
    function detail(step, st) {
        if (st === "now" && r && r.state === "preparing") {
            const p = progress
            const t = Ui.clock(now - since)
            return p.unit === "bytes" && Number(p.total || 0) > 0 ? qsTr("%1 · %2").arg(Res.bytesOf(p.done || 0, p.total)).arg(t) : t
        }
        const took = progress.took || {}
        return st === "done" && took[step] !== undefined && took[step] >= 1000 ? Ui.clock(took[step]) : ""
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
        radius: 12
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
                    Spinner { size: 14; running: card.shown; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        objectName: "resourceCardTitle"
                        textFormat: Text.PlainText
                        text: card.r ? qsTr("Getting %1 ready on %2").arg(Res.kindName(card.r.kind)).arg(card.machine) : ""
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody
                        font.weight: Font.DemiBold
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                Text {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: card.since > 0 ? Ui.clock(card.now - card.since) : ""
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
                font.pixelSize: Ui.fontSmall + 1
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
                        readonly property int at: Math.max(0, card.steps.indexOf(card.current))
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
                                font.pixelSize: Ui.fontSmall + 1
                                font.weight: row.st === "now" ? Font.Medium : Font.Normal
                            }
                            Text {
                                id: info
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
                            visible: row.st === "now" && card.r && card.r.state === "preparing" && text !== ""
                            x: 26
                            width: parent.width - 26
                            textFormat: Text.PlainText
                            text: card.progress.text || ""
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                        }
                        ProgressLine {
                            visible: row.st === "now" && card.r && card.r.state === "preparing" && Number(card.progress.total || 0) > 0
                            x: 26
                            width: parent.width - 26
                            share: Number(card.progress.total || 0) > 0 ? Number(card.progress.done || 0) / Number(card.progress.total) : 0
                        }
                    }
                }
            }
        }
    }
}
