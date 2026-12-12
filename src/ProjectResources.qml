import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// Project settings → Docker & devices (switchboard-core: docs/site/reference/client-contract.md,
// "Chat resources"): what the project's agents may run beside their chats (the Docker for
// agents switch, applied at once), how ready each of its machines is (Prepare now), and what
// runs or is kept now, with totals and Stop all. The resources are the app's live store; the
// readiness comes from GET /projects/{id}/resources, read when the section opens and again when
// a machine's shared item changes.
ColumnLayout {
    id: sec
    objectName: "projectResources"
    property bool active: false
    signal openChat(string threadId)
    readonly property string pid: backend.projectId
    property var detail: null     // GET /projects/{id}/resources
    property string err: ""
    property bool preparing: false // Prepare now's request on its way
    property bool switching: false
    property double now: Date.now()
    spacing: 28

    readonly property bool dockerOn: (backend.project.docker || "") !== "off"
    readonly property var machinesRead: detail ? (detail.machines || []) : []
    readonly property var rows: (backend.resources, backend.threads, backend.projectResources(pid).sort(Res.byWorst))
    readonly property var live: rows.filter(r => Res.live(r))
    // the machine's VM image (its readiness, live from resource_shared; the read's word until one comes)
    function imageOf(machineId) { return backend.resourceShared.find(s => s.machine_id === machineId && s.kind === "docker-image") || null }
    function readiness(m) {
        const img = imageOf(m.machine_id)
        const st = img ? (img.state === "ready" || img.state === "preparing" || img.state === "failed" ? img.state : "missing") : ((m.prepared || {}).docker || "")
        return { state: st, image: img }
    }
    readonly property bool anyPreparing: (backend.resourceShared, machinesRead.some(m => readiness(m).state === "preparing"))
    readonly property real sharedBytes: {
        const ids = machinesRead.map(m => m.machine_id)
        let n = 0
        for (const s of backend.resourceShared) if (ids.indexOf(s.machine_id) >= 0) n += Number(s.disk || 0)
        return n
    }
    readonly property string totals: {
        let mem = 0, disk = 0
        for (const r of rows) { mem += Res.memUsed(r); disk += r.disk ? Number(r.disk.own || 0) : 0 }
        const parts = []
        const counts = Res.countsLine(rows)
        if (counts) parts.push(counts)
        if (mem > 0) parts.push(qsTr("%1 memory").arg(Res.bytes(mem)))
        if (disk > 0) parts.push(qsTr("%1 disk").arg(Res.bytes(disk)))
        let t = parts.join(" · ")
        if (sharedBytes > 0) t += (t ? " " : "") + qsTr("+ %1 shared").arg(Res.bytes(sharedBytes))
        return t
    }

    function load() {
        if (pid === "" || !backend.resourcesSupported) return
        const asked = backend.resourceSeq()
        const p = pid
        backend.request("GET", "/projects/" + p + "/resources", null, (e, r) => {
            if (p !== sec.pid) return
            if (e) { sec.err = e; return }
            sec.err = ""
            sec.detail = r
            backend.mergeResources(r.resources || [], r.shared || [], "project", p, asked)
        })
    }
    onActiveChanged: if (active) { detail = null; load() }
    onPidChanged: { detail = null; if (active) load() }
    Timer { id: again; interval: 300; onTriggered: sec.load() }
    Connections {
        target: backend
        enabled: sec.active
        function onResourceSharedChanged() { again.restart() }
        function onMachinesChanged() { again.restart() }
    }
    Timer { interval: 1000; repeat: true; running: sec.active && sec.visible; triggeredOnStart: true; onTriggered: sec.now = Date.now() }

    function setDocker(on) {
        switching = true
        backend.request("PATCH", "/projects/" + pid, { docker: on ? "on" : "off" }, (e) => {
            sec.switching = false
            if (e) backend.toast(e)
            backend.reloadProject()
            again.restart()
        })
    }
    function prepare() {
        preparing = true
        backend.request("POST", "/projects/" + pid + "/resources/docker/prepare", {}, (e, r) => {
            sec.preparing = false
            if (e) backend.toast(e)
            else if (!r || !r.machines || r.machines.length === 0) backend.toast(qsTr("No machine to prepare: they're ready, offline or can't run Docker"))
            again.restart()
        })
    }
    function machineAct(m, ok) {
        backend.request("POST", "/machines/" + encodeURIComponent(m.machine_id) + "/resources/setup", { kind: "docker" }, (e) => {
            if (e) backend.toast(e)
            else if (ok) backend.toast(ok)
            again.restart()
        })
    }

    // ---- what agents may run ----
    SettingsSection {
        title: qsTr("What agents may run")
        hint: qsTr("Applies at once. Off: the project's agents lose Docker at their next turn and its running VMs stop; their disks are kept until their chats are done.")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Docker for agents")
                description: qsTr("Agents run containers and compose stacks in a small VM of their own. Started on first use, stopped with the chat.")
                controlWidth: 60
                MiniSwitch {
                    objectName: "projectDockerSwitch"
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    checked: sec.dockerOn
                    enabled: !sec.switching
                    label: qsTr("Docker for agents")
                    onToggled: (on) => sec.setDocker(on)
                }
            }
        }
    }

    // ---- the project's machines: how ready each is ----
    SettingsSection {
        visible: sec.dockerOn
        title: qsTr("On this project's machines")
        description: qsTr("Prepared machines start Docker in seconds. Others build what they need the first time an agent uses it (a few minutes, once).")
        actions: PrimaryButton {
            objectName: "prepareNow"
            text: qsTr("Prepare now")
            icon: "download"
            quiet: true
            implicitHeight: 30
            busy: sec.preparing || sec.anyPreparing
            enabled: !sec.preparing && !sec.anyPreparing && sec.machinesRead.length > 0
            onClicked: sec.prepare()
        }
        SettingsCard {
            padding: 0
            spacing: 0
            Text {
                visible: sec.detail === null
                Layout.margins: 16
                textFormat: Text.PlainText
                text: sec.err !== "" ? sec.err : qsTr("Reading…")
                color: sec.err !== "" ? Ui.bad : Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
            Repeater {
                model: sec.machinesRead
                delegate: ColumnLayout {
                    id: mrow
                    objectName: "readinessRow"
                    required property var modelData
                    required property int index
                    readonly property var m: modelData
                    readonly property var cap: (m.capability || {}).docker || {}
                    readonly property var ready: (backend.resourceShared, sec.readiness(m))
                    readonly property var img: ready.image || {}
                    Layout.fillWidth: true
                    spacing: 0
                    Rectangle { visible: mrow.index > 0; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.margins: 14
                        Layout.leftMargin: 16
                        spacing: 12
                        IconTile {
                            Layout.alignment: Qt.AlignTop
                            icon: mrow.m.machine_id === "local" ? "server" : "monitor"
                            size: 30
                            tint: mrow.ready.state === "ready" ? Ui.ok : Ui.muted
                            status: mrow.m.online ? Ui.ok : Ui.bad
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Text {
                                textFormat: Text.PlainText
                                text: mrow.m.machine || mrow.m.machine_id
                                color: Ui.strong
                                font.pixelSize: Ui.fontBody
                                font.weight: Font.Medium
                            }
                            Text {
                                objectName: "readinessLine"
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                readonly property bool bad: mrow.ready.state === "failed" || (mrow.m.online && mrow.cap.tier === "none")
                                text: {
                                    if (!mrow.m.online) return qsTr("Docker: offline")
                                    if (mrow.cap.tier === "none") return qsTr("Docker can't run here: %1").arg(mrow.cap.reason || qsTr("not supported"))
                                    if (mrow.cap.tier === "compose") return qsTr("Docker: compose only (no KVM on this machine)")
                                    switch (mrow.ready.state) {
                                    case "ready": return Number(mrow.img.disk || 0) > 0 ? qsTr("Docker ready · VM image %1").arg(Res.bytes(mrow.img.disk)) : qsTr("Docker ready")
                                    case "preparing": return qsTr("Docker: %1").arg((mrow.img.progress || {}).text || qsTr("preparing"))
                                    case "failed": return Res.cap(mrow.img.reason || qsTr("Docker couldn't be prepared here"))
                                    }
                                    return qsTr("Docker: not prepared (the first agent to use it prepares it)")
                                }
                                color: bad ? Ui.bad : mrow.ready.state === "ready" ? Ui.text : Ui.muted
                                font.pixelSize: Ui.fontSmall + 1
                            }
                            ProgressLine {
                                visible: mrow.m.online && mrow.ready.state === "preparing"
                                Layout.fillWidth: true
                                Layout.topMargin: 2
                                share: { const p = mrow.img.progress || {}; return Number(p.total || 0) > 0 ? Number(p.done || 0) / Number(p.total) : -1 }
                            }
                            Text { // what the user can do about it (no public docs page or setup command yet)
                                visible: mrow.m.online && mrow.cap.tier === "none" && text !== ""
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                text: Res.fixHint(mrow.cap.fix || "")
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                            }
                            RowLayout {
                                visible: mrow.m.online && mrow.cap.tier === "none" && Res.fixCommand(mrow.cap.fix || "") !== ""
                                Layout.fillWidth: true
                                spacing: 6
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: Res.fixCommand(mrow.cap.fix || "")
                                    color: Ui.text
                                    font.pixelSize: Ui.fontSmall
                                    font.family: Ui.mono
                                    elide: Text.ElideRight
                                }
                                CopyButton { text: Res.fixCommand(mrow.cap.fix || "") }
                            }
                        }
                        PrimaryButton {
                            objectName: "readinessAct"
                            Layout.alignment: Qt.AlignTop
                            visible: mrow.m.online && (mrow.cap.tier === "none" || mrow.ready.state === "failed")
                            implicitHeight: 28
                            quiet: true
                            icon: "refresh-cw"
                            text: mrow.cap.tier === "none" ? qsTr("Check again") : qsTr("Try again")
                            onClicked: sec.machineAct(mrow.m, mrow.cap.tier === "none" ? qsTr("Checked %1 again").arg(mrow.m.machine) : "")
                        }
                    }
                }
            }
        }
    }

    // ---- what runs (and is kept) now ----
    SettingsSection {
        title: qsTr("Running now")
        description: sec.totals
        actions: ConfirmButton {
            objectName: "projectStopAll"
            visible: sec.live.length > 0
            text: qsTr("Stop all")
            icon: armed ? "" : "square"
            implicitHeight: 30
            confirmText: qsTr("Stop all %1?").arg(sec.live.length)
            onConfirmed: backend.request("POST", "/projects/" + sec.pid + "/resources/stop", {}, (e) => { if (e) backend.toast(e) })
        }
        SettingsCard {
            padding: 0
            spacing: 0
            Text {
                objectName: "projectResourcesEmpty"
                visible: sec.rows.length === 0
                Layout.margins: 16
                textFormat: Text.PlainText
                text: qsTr("Nothing extra is running, and no disk is kept.")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
            Repeater {
                model: KeyedModel { key: "id"; rows: sec.rows }
                delegate: ColumnLayout {
                    id: one
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    spacing: 0
                    Rectangle { visible: one.index > 0; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                    ResourceRow {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 12
                        r: one.modelData
                        now: sec.now
                        keptInState: true
                        titleLink: true
                        title: (backend.chatTitle(one.modelData.thread_id) || qsTr("A chat")) + " · " + (one.modelData.machine || "")
                        onOpenChat: (id) => sec.openChat(id)
                    }
                }
            }
        }
    }
}
