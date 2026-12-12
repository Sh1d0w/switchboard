import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// Settings → Docker & devices (switchboard-core: docs/site/reference/client-contract.md, "Chat
// resources"): what each machine holds for agents' resources, set up ahead so an agent's first
// use is quick. Docker for agents' card: New machines set it up, Set up (every machine that can,
// or one), each machine's state, size and progress, and its items with Remove. Read by GET
// /resources/setup when opened and again when a machine's shared item changes; the items' live
// state comes from the app's store.
ColumnLayout {
    id: pane
    objectName: "resourcesPane"
    property bool active: false
    property var setup: null     // GET /resources/setup
    property string err: ""
    property bool keeping: false // the keep switch's PUT on its way
    property string settingUp: "" // "*" (every machine) or a machine's id: its POST on its way
    property var expanded: ({})  // machine id -> open
    property var removing: ({})  // "machine/item" -> its Remove (or Empty) is on its way
    property var since: ({})     // machine id -> when this app saw it start preparing (its clock)
    property double now: Date.now()
    spacing: 28

    readonly property var docker: setup ? (setup.docker || {}) : ({})
    readonly property var machinesRead: docker.machines || []
    // a machine's items: the read's, each replaced by the store's live one
    function itemsOf(m) {
        const live = backend.resourceShared.filter(s => s.machine_id === m.machine_id)
        const out = live.slice()
        for (const it of (m.items || []))
            if (!out.some(x => x.id === it.id)) out.push(it)
        return out
    }
    // its state now: the image item's when the store has one, else the read's
    function stateOf(m) {
        if (!m.online && m.state !== "cant") return "offline"
        const img = backend.resourceShared.find(s => s.machine_id === m.machine_id && s.kind === "docker-image")
        if (m.state === "cant") return "cant"
        if (img) return img.state === "ready" || img.state === "preparing" || img.state === "failed" ? img.state : "missing"
        return m.state || "missing"
    }
    function bytesOf(m) { let n = 0; for (const it of itemsOf(m)) n += Number(it.disk || 0); return Math.max(n, Number(m.bytes || 0)) }
    readonly property var lines: (backend.resourceShared, machinesRead.map(m => ({ id: m.machine_id, m: m, state: stateOf(m), bytes: bytesOf(m), items: itemsOf(m) })))
    readonly property bool busy: lines.some(l => l.state === "preparing")
    readonly property real total: { let n = 0; for (const l of lines) n += l.bytes; return n }
    readonly property int holding: lines.filter(l => l.bytes > 0).length
    onLinesChanged: {
        const s = Object.assign({}, since)
        let changed = false
        for (const l of lines) {
            const id = l.m.machine_id
            if (l.state === "preparing" && !s[id]) { s[id] = Date.now(); changed = true }
            else if (l.state !== "preparing" && s[id]) { delete s[id]; changed = true }
        }
        if (changed) since = s
    }

    function load() {
        if (!backend.resourcesSupported) return
        backend.request("GET", "/resources/setup", null, (e, r) => {
            if (e) { pane.err = e; return }
            pane.err = ""
            pane.setup = r
        })
    }
    onActiveChanged: if (active) load()
    Timer { id: again; interval: 300; onTriggered: pane.load() }
    Connections {
        target: backend
        enabled: pane.active
        function onResourceSharedChanged() { again.restart() }
        function onMachinesChanged() { again.restart() }
    }
    Timer { interval: 1000; repeat: true; running: pane.active && pane.busy; onTriggered: pane.now = Date.now() }

    function setKeep(on) {
        keeping = true
        backend.request("PUT", "/settings/resources", { docker_keep: on }, (e) => {
            pane.keeping = false
            if (e) backend.toast(e)
            pane.load()
        })
    }
    function setUp(machineId) {
        settingUp = machineId || "*"
        const body = machineId ? { kind: "docker", machines: [machineId] } : { kind: "docker" }
        backend.request("POST", "/resources/setup", body, (e, r) => {
            pane.settingUp = ""
            if (e) backend.toast(e)
            else if (!r || !r.machines || r.machines.length === 0) backend.toast(qsTr("Nothing to set up: every machine that can run it is ready, offline, or can't run it"))
            again.restart()
        })
    }
    function machineAct(m) {
        backend.request("POST", "/machines/" + encodeURIComponent(m.machine_id) + "/resources/setup", { kind: "docker" }, (e) => {
            if (e) backend.toast(e)
            again.restart()
        })
    }
    function removeItem(m, it) {
        const k = m.machine_id + "/" + it.id
        if (removing[k]) return
        const on = Object.assign({}, removing); on[k] = true; removing = on
        backend.request("DELETE", "/machines/" + encodeURIComponent(m.machine_id) + "/resources/shared/" + encodeURIComponent(it.id), null, (e) => {
            const off = Object.assign({}, pane.removing); delete off[k]; pane.removing = off
            if (e) backend.toast(e)
            again.restart()
        })
    }
    function itemName(it) {
        if (it.kind === "docker-image" || it.kind === "docker-cache") return Res.sharedName(it.kind)
        if (it.project_id) return qsTr("%1's disk").arg((backend.projects.find(p => p.id === it.project_id) || {}).name || it.project_id)
        return it.kind
    }
    function stateLine(l) {
        const m = l.m, cap = Res.dockerCap(m.capability)
        switch (l.state) {
        case "offline": return docker.keep ? qsTr("offline · sets up when it's back") : qsTr("offline")
        case "cant": return cap.tier === "compose" ? qsTr("Docker (no VM): no KVM on this machine, nothing to set up")
                                                   : qsTr("Can't run Docker for agents: %1").arg(cap.reason || qsTr("not supported"))
        case "ready": return qsTr("Ready · %1").arg(Res.bytes(l.bytes))
        case "preparing": {
            const img = l.items.find(it => it.kind === "docker-image") || {}
            const t = (img.progress || {}).text || qsTr("Building the VM image")
            return since[m.machine_id] ? qsTr("%1 · %2").arg(t).arg(Ui.clock(now - since[m.machine_id])) : t
        }
        case "failed": {
            const img = l.items.find(it => it.kind === "docker-image") || {}
            return img.reason ? qsTr("The VM image couldn't be built: %1").arg(img.reason) : qsTr("The VM image couldn't be built")
        }
        }
        return qsTr("Not set up")
    }

    Text {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("Set up what agents run beside their chats, before they need it. Nothing here turns anything on for a project, and nothing is built until you set it up or an agent first uses it.")
        color: Ui.muted
        font.pixelSize: Ui.fontSmall + 1
    }

    SettingsSection {
        title: qsTr("Docker for agents")
        description: pane.total > 0 ? (pane.holding === 1 ? qsTr("%1 on 1 machine").arg(Res.bytes(pane.total)) : qsTr("%1 on %2 machines").arg(Res.bytes(pane.total)).arg(pane.holding)) : ""
        actions: PrimaryButton {
            objectName: "setupAll"
            text: qsTr("Set up")
            icon: "download"
            implicitHeight: 30
            busy: pane.settingUp === "*" || pane.busy
            // (only while a machine has something to set up: not one that's ready, building, offline or can't)
            enabled: pane.settingUp === "" && pane.setup !== null && pane.lines.some(l => l.state === "missing" || l.state === "failed")
            onClicked: pane.setUp("")
        }
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("New machines set it up when they join")
                description: qsTr("Agents run containers in a small VM of their own. Setting up builds the VM's image on each machine, so an agent's first docker command starts in seconds.")
                controlWidth: 60
                MiniSwitch {
                    objectName: "dockerKeep"
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    checked: !!pane.docker.keep
                    enabled: !pane.keeping && pane.setup !== null
                    label: qsTr("New machines set it up when they join")
                    onToggled: (on) => pane.setKeep(on)
                }
            }
            Text {
                visible: pane.setup === null
                Layout.margins: 16
                textFormat: Text.PlainText
                text: pane.err !== "" ? pane.err : qsTr("Reading…")
                color: pane.err !== "" ? Ui.bad : Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
            Repeater {
                model: KeyedModel { key: "id"; rows: pane.lines } // (keyed: a shared item's event updates a line in place, an armed Remove stays armed)
                delegate: ColumnLayout {
                    id: mrow
                    objectName: "setupMachine"
                    required property var modelData
                    readonly property var l: modelData
                    readonly property var m: l.m
                    readonly property var cap: Res.dockerCap(m.capability)
                    readonly property bool open: !!pane.expanded[m.machine_id] && l.items.length > 0
                    Layout.fillWidth: true
                    spacing: 0
                    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.margins: 12
                        Layout.leftMargin: 16
                        spacing: 12
                        IconTile {
                            Layout.alignment: Qt.AlignTop
                            icon: mrow.m.machine_id === "local" ? "server" : "monitor"
                            size: 30
                            tint: mrow.l.state === "ready" ? Ui.ok : Ui.muted
                            status: mrow.m.online ? Ui.ok : Ui.bad
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                Text {
                                    textFormat: Text.PlainText
                                    text: mrow.m.machine_id === "local" && !mrow.m.machine ? qsTr("this server") : (mrow.m.machine || mrow.m.machine_id)
                                    color: Ui.strong
                                    font.pixelSize: Ui.fontBody
                                    font.weight: Font.Medium
                                }
                                Text {
                                    objectName: "setupState"
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignRight
                                    textFormat: Text.PlainText
                                    text: pane.stateLine(mrow.l)
                                    color: mrow.l.state === "failed" || (mrow.l.state === "cant" && mrow.cap.tier !== "compose") ? Ui.bad
                                         : mrow.l.state === "ready" ? Ui.text : Ui.muted
                                    font.pixelSize: Ui.fontSmall + 1
                                    elide: Text.ElideRight
                                }
                            }
                            ProgressLine {
                                visible: mrow.l.state === "preparing"
                                Layout.fillWidth: true
                                share: { const it = mrow.l.items.find(x => x.kind === "docker-image") || {}; const p = it.progress || {}; return Number(p.total || 0) > 0 ? Number(p.done || 0) / Number(p.total) : -1 }
                            }
                            FixHelp { // what the user can do about it
                                visible: mrow.l.state === "cant" && (command !== "" || docs !== "")
                                Layout.fillWidth: true
                                cap: mrow.cap
                            }
                            NoVmSwitch { // (no KVM there: Docker without a VM, the owner's choice)
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                machineId: mrow.m.machine_id
                            }
                            // ---- open: what it holds ----
                            Repeater {
                                model: KeyedModel { key: "id"; rows: mrow.open ? mrow.l.items : [] }
                                RowLayout {
                                    id: irow
                                    objectName: "setupItem"
                                    required property var modelData
                                    readonly property var it: modelData
                                    Layout.fillWidth: true
                                    Layout.topMargin: 2
                                    spacing: 10
                                    Text {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: pane.itemName(irow.it) + (irow.it.used_by > 0 ? qsTr(" · used by %1 running").arg(irow.it.used_by) : "")
                                        color: Ui.text
                                        font.pixelSize: Ui.fontSmall + 1
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        textFormat: Text.PlainText
                                        text: irow.it.state === "preparing" ? qsTr("building") : irow.it.state === "failed" ? qsTr("failed") : Res.bytes(irow.it.disk || 0)
                                        color: irow.it.state === "failed" ? Ui.bad : Ui.muted
                                        font.pixelSize: Ui.fontSmall
                                        font.family: Ui.mono
                                    }
                                    ConfirmButton {
                                        objectName: "setupRemove"
                                        // (the cache empties while VMs run: their images are on their own disks)
                                        readonly property bool cache: irow.it.kind === "docker-cache"
                                        visible: (irow.it.kind === "docker-image" || cache) && irow.it.state === "ready"
                                        implicitHeight: 26
                                        text: cache ? qsTr("Empty") : qsTr("Remove")
                                        icon: armed ? "" : "trash-2"
                                        confirmText: cache ? qsTr("Empty? Images download again") : qsTr("Remove? Rebuilt on next use (minutes)")
                                        readonly property bool removing: !!pane.removing[mrow.m.machine_id + "/" + irow.it.id]
                                        busy: removing
                                        enabled: !removing && (cache || !(irow.it.used_by > 0))
                                        ToolTip.visible: hovered && !cache && irow.it.used_by > 0
                                        ToolTip.delay: 300
                                        ToolTip.text: qsTr("In use by a running chat: stop it first.")
                                        onConfirmed: pane.removeItem(mrow.m, irow.it)
                                    }
                                }
                            }
                        }
                        PrimaryButton { // a machine's own: set it up, try again, check again
                            objectName: "setupMachineAct"
                            Layout.alignment: Qt.AlignTop
                            readonly property string what: mrow.l.state === "missing" && mrow.m.online ? "setup"
                                                         : mrow.l.state === "failed" ? "again"
                                                         : mrow.l.state === "cant" && mrow.cap.tier === "none" && mrow.m.online ? "check" : ""
                            visible: what !== ""
                            implicitHeight: 28
                            quiet: true
                            icon: what === "setup" ? "download" : "refresh-cw"
                            text: what === "setup" ? qsTr("Set up") : what === "again" ? qsTr("Try again") : qsTr("Check again")
                            busy: pane.settingUp === mrow.m.machine_id
                            onClicked: what === "setup" ? pane.setUp(mrow.m.machine_id) : pane.machineAct(mrow.m)
                        }
                        IconButton { // open: what it holds
                            objectName: "setupExpand"
                            Layout.alignment: Qt.AlignTop
                            visible: mrow.l.items.length > 0
                            icon: mrow.open ? "chevron-up" : "chevron-down"
                            tip: mrow.open ? qsTr("Hide what it holds") : qsTr("What it holds")
                            onClicked: { const e = Object.assign({}, pane.expanded); e[mrow.m.machine_id] = !mrow.open; pane.expanded = e }
                        }
                    }
                }
            }
        }
    }
}
