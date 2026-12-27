import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// A machine's Resources (MachineUsage's third tab): what agents run on it beside their chats
// (each chat's Docker VM…), what it can run, and what stopped ones keep on its disk; Stop all.
// The rows are the app's live store, filled for this machine by GET /machines/{id}/resources
// when the tab opens (switchboard-core: docs/site/reference/client-contract.md, "Chat
// resources"); events keep them current.
ColumnLayout {
    id: view
    property var machine: null
    property bool active: false
    property real memTotal: 0     // the machine's memory, from its usage (bytes; 0: not known)
    property string err: ""
    property bool loaded: false
    property bool checking: false
    property bool stoppingAll: false // Stop all's request on its way
    property double now: Date.now()
    signal openStorage()
    spacing: 12

    readonly property string mid: machine ? machine.id : ""
    readonly property var cap: Res.dockerCap(machine ? machine.capability : null)
    readonly property var image: (backend.resourceShared, backend.resourceShared.find(s => s.machine_id === mid && s.kind === "docker-image") || null)
    readonly property var acap: machine && machine.capability && machine.capability.android ? machine.capability.android : ({})
    readonly property var bcap: Res.capOf(machine ? machine.capability : null, "browser")
    readonly property var notices: backend.inbox.filter(i => {
        if (!Ui.machineNotice(i)) return false
        const words = JSON.parse(i.body || "{}")
        return words.machine_id === mid && words.cause !== "capability"
    })
    readonly property bool cant: cap.tier === "none" || acap.tier === "none" || bcap.tier === "none"
    readonly property var all: (backend.resources, backend.threads, backend.machineResources(mid).sort(Res.byWorst))
    readonly property var rows: all.filter(r => r.state !== "stopped")
    readonly property var kept: all.filter(r => r.state === "stopped" && r.disk && Number(r.disk.own || 0) > 0)
    readonly property var live: all.filter(r => Res.live(r) && !r.stale) // (what Stop all counts: nothing while it isn't reporting)
    readonly property real memUsed: { let n = 0; for (const r of rows) n += Res.memUsed(r); return n }
    readonly property real keptBytes: { let n = 0; for (const r of kept) n += Number(r.disk.own || 0); return n }

    function load() {
        if (!mid || !backend.resourcesSupported) return
        const asked = backend.resourceSeq()
        const m = mid
        backend.request("GET", "/machines/" + encodeURIComponent(m) + "/resources", null, (e, r) => {
            if (m !== view.mid) return
            view.loaded = true
            if (e) { view.err = e; return }
            view.err = ""
            backend.mergeResources(r.resources || [], r.shared || [], "machine", m, asked)
        })
    }
    onActiveChanged: if (active) { loaded = false; load() }
    onMidChanged: { loaded = false; err = ""; if (active) load() }
    Timer { interval: 1000; repeat: true; running: view.active && view.visible; triggeredOnStart: true; onTriggered: view.now = Date.now() }

    // Check again: each kind that can't run here, probed at once (or the kinds asked: Set up again)
    function checkAgain(only) {
        const kinds = only || [cap.tier === "none" ? "docker" : "", acap.tier === "none" ? "android" : "", bcap.tier === "none" ? "browser" : ""].filter(k => k)
        if (kinds.length === 0) return
        checking = true
        let left = kinds.length
        for (const k of kinds)
            backend.request("POST", "/machines/" + encodeURIComponent(mid) + "/resources/setup", { kind: k }, (e) => {
                if (e) backend.toast(e)
                if (--left === 0) { view.checking = false; backend.loadMachines() }
            })
    }
    function canRunLine() {
        const can = [], not = []
        if (cap.tier === "vm") can.push(qsTr("Docker (VM)"))
        else if (cap.tier === "compose") can.push(qsTr("Docker (no VM)"))
        else if (cap.tier === "none") not.push(qsTr("Docker can't run here: %1").arg(cap.reason || qsTr("not supported")))
        if (acap.tier === "device") can.push(Number(acap.limit || 0) > 0 ? qsTr("Android devices, %1 at once").arg(acap.limit) : qsTr("Android devices"))
        else if (acap.tier === "none") not.push(qsTr("Android devices can't run here: %1").arg(Res.androidCantLine(acap)))
        if (bcap.tier === "browser") can.push(Number(bcap.limit || 0) > 0 ? qsTr("browsers, %1 at once").arg(bcap.limit) : qsTr("browsers"))
        else if (bcap.tier === "none") not.push(qsTr("A browser can't run here: %1").arg(bcap.reason || qsTr("not supported")))
        return (can.length > 0 ? [qsTr("Can run: %1").arg(can.join(" · "))] : []).concat(not).join("\n")
    }

    // ---- the head: what runs, its memory, Stop all ----
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                objectName: "machineResourcesHead"
                Layout.fillWidth: true // (else the column, and the head, keep to their text's width)
                textFormat: Text.PlainText
                text: view.rows.length > 0 ? Res.countsLine(view.rows) : qsTr("Nothing running")
                color: Ui.strong
                font.pixelSize: Ui.fontLarge
                font.weight: Font.DemiBold
            }
            Text {
                objectName: "machineResourcesMemory"
                visible: text !== ""
                textFormat: Text.PlainText
                text: view.memUsed <= 0 ? "" : view.memTotal > 0 ? qsTr("%1 memory").arg(Res.bytesOf(view.memUsed, view.memTotal))
                                                                 : qsTr("%1 memory").arg(Res.bytes(view.memUsed))
                color: Ui.muted
                font.pixelSize: Ui.fontBody
            }
        }
        ConfirmButton {
            objectName: "machineStopAll"
            Layout.alignment: Qt.AlignTop
            visible: view.live.length > 0
            text: qsTr("Stop all")
            icon: armed ? "" : "square"
            implicitHeight: 30
            confirmText: qsTr("Stop all %1?").arg(view.live.length)
            busy: view.stoppingAll
            enabled: !view.stoppingAll
            onConfirmed: {
                view.stoppingAll = true
                backend.request("POST", "/machines/" + encodeURIComponent(view.mid) + "/resources/stop", {}, (e) => { view.stoppingAll = false; if (e) backend.toast(e) })
            }
        }
    }

    // ---- what its agents ran into (what it can't run is said below) ----
    Repeater {
        model: KeyedModel { key: "id"; rows: view.notices }
        delegate: RowLayout {
            id: notice
            required property var modelData
            readonly property var words: JSON.parse(modelData.body || "{}")
            objectName: "machineNotice"
            Layout.fillWidth: true
            spacing: 8
            Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "triangle-alert"; size: 15; color: Ui.warn }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text { Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: notice.words.title || ""; color: Ui.text; font.pixelSize: Ui.fontBody }
                Text { visible: text !== ""; Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: notice.words.text || ""; color: Ui.muted; font.pixelSize: Ui.fontBody }
            }
            PrimaryButton { objectName: "machineNoticeDismiss"; Layout.alignment: Qt.AlignTop; quiet: true; implicitHeight: 28; text: qsTr("Dismiss"); onClicked: backend.answer(notice.modelData.id, "dismiss") }
        }
    }

    // ---- what it can run ----
    Rectangle {
        visible: view.canRunLine() !== ""
        Layout.fillWidth: true
        implicitHeight: capCol.implicitHeight + 24
        radius: Ui.cardCorner
        color: view.cant ? Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.08) : Ui.surface
        border.color: view.cant ? Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.4) : Ui.line
        ColumnLayout {
            id: capCol
            x: 14; y: 12
            width: parent.width - 28
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Icon { Layout.alignment: Qt.AlignTop; name: view.cant ? "triangle-alert" : "container"; size: 15; color: view.cant ? Ui.warn : Ui.muted }
                Text {
                    objectName: "machineCanRun"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: view.canRunLine()
                    color: Ui.text
                    font.pixelSize: Ui.fontBody
                    wrapMode: Text.Wrap
                }
                PrimaryButton {
                    objectName: "machineCheckAgain"
                    visible: view.cant && !!(view.machine && view.machine.online)
                    quiet: true
                    implicitHeight: 28
                    icon: "refresh-cw"
                    text: qsTr("Check again")
                    busy: view.checking
                    onClicked: view.checkAgain()
                }
            }
            FixHelp {
                Layout.fillWidth: true
                cap: view.cap
            }
            NoVmSwitch { // (no KVM here: Docker without a VM, the owner's choice)
                Layout.fillWidth: true
                Layout.topMargin: 4
                machineId: view.mid
            }
            // its VM image's last build failed: why, and Set up again (tries it at once)
            ColumnLayout {
                visible: view.cap.tier === "vm" && !!view.image && view.image.state === "failed"
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "triangle-alert"; size: 15; color: Ui.warn }
                    Text {
                        objectName: "machineImageFailed"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: view.image && view.image.reason ? qsTr("The VM image couldn't be built: %1").arg(view.image.reason) : qsTr("The VM image couldn't be built")
                        color: Ui.text
                        font.pixelSize: Ui.fontBody
                    }
                }
                PrimaryButton {
                    objectName: "machineImageSetupAgain"
                    Layout.leftMargin: 23
                    quiet: true
                    implicitHeight: 28
                    icon: "refresh-cw"
                    text: qsTr("Set up again")
                    busy: view.checking
                    enabled: !view.checking
                    onClicked: view.checkAgain(["docker"])
                }
            }
            FixHelp { // Android's: the host packages it lacks
                Layout.fillWidth: true
                cap: ({ tier: view.acap.tier, command: view.acap.command || Res.androidPackagesCommand(view.acap), docs: view.acap.docs || Res.androidDocs })
            }
            Text { // the browser's: Check again there loads Switchboard's AppArmor profile, said first
                objectName: "machineApparmorNote"
                visible: view.bcap.tier === "none" && view.bcap.fix === "apparmor"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: Res.apparmorNote
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
            FixHelp { // the browser's: the how-to's "What a machine needs"
                Layout.fillWidth: true
                cap: ({ tier: view.bcap.tier, command: view.bcap.command || "", docs: view.bcap.docs || Res.browserDocs })
            }
        }
    }

    // ---- what runs ----
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: runCol.implicitHeight + 8
        radius: Ui.cardCorner
        color: Ui.surface
        border.color: Ui.line
        ColumnLayout {
            id: runCol
            x: 4; y: 4
            width: parent.width - 8
            spacing: 0
            Text {
                objectName: "machineResourcesEmpty"
                visible: view.rows.length === 0
                Layout.margins: 12
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: view.err !== "" ? view.err : !view.loaded ? qsTr("Reading…") : qsTr("Nothing extra runs on this machine now.")
                color: view.err !== "" ? Ui.bad : Ui.muted
                font.pixelSize: Ui.fontBody
            }
            Repeater {
                model: KeyedModel { key: "id"; rows: view.rows }
                delegate: ColumnLayout {
                    id: one
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    spacing: 0
                    Rectangle { visible: one.index > 0; Layout.fillWidth: true; Layout.leftMargin: 8; Layout.rightMargin: 8; implicitHeight: 1; color: Ui.line }
                    ResourceRow {
                        Layout.fillWidth: true
                        Layout.leftMargin: 10
                        Layout.rightMargin: 8
                        r: one.modelData
                        now: view.now
                        titleLink: true
                        title: (backend.chatTitle(one.modelData.thread_id) || qsTr("A chat")) + " · " + ((backend.projects.find(p => p.id === one.modelData.project_id) || {}).name || "")
                        onOpenChat: (id) => { backend.selectThread(id); view.closeRequested() }
                    }
                }
            }
        }
    }
    signal closeRequested()

    // ---- what stopped ones keep ----
    RowLayout {
        visible: view.kept.length > 0
        Layout.fillWidth: true
        spacing: 8
        Icon { name: "hard-drive"; size: 14; color: Ui.muted }
        Text {
            objectName: "machineResourcesKept"
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: qsTr("Kept on disk (stopped): %1 · %2").arg(view.kept.length).arg(Res.bytes(view.keptBytes))
            color: Ui.muted
            font.pixelSize: Ui.fontBody
        }
        Row {
            objectName: "machineResourcesStorage"
            spacing: 4
            Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: qsTr("Storage"); color: stHover.hovered ? Ui.accentInk : Ui.link; font.pixelSize: Ui.fontBody; KeyPress { inset: false; onPressed: view.openStorage() } }
            Icon { anchors.verticalCenter: parent.verticalCenter; name: "arrow-right"; size: 12; color: stHover.hovered ? Ui.accentInk : Ui.link }
            HoverHandler { id: stHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: view.openStorage() }
            Accessible.role: Accessible.Link
            Accessible.name: qsTr("Storage")
        }
    }
}
