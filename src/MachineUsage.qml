import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// A machine's live usage (Settings → Machines, the activity button): CPU, memory, its disks and Docker, with
// facts about the host. It asks again a couple of seconds after each answer while Usage is open.
// Storage, the other tab, is what Switchboard keeps on its disk, with clean-ups (MachineStorage).
ModalFrame {
    id: dlg
    size: "large"
    fixedHeight: 684 // (a usual machine's Usage whole, more scrolls; it stays centred as readings land and tabs change)
    property var machine: null
    property string tab: "usage" // usage | storage | resources
    readonly property bool usageTab: tab === "usage"
    property var usage: null    // the last good reading
    property string err: ""
    property int gen: 0         // answers to an earlier opening are dropped
    readonly property bool live: usage !== null && err === ""
    readonly property var u: usage || ({ cpu: { load: [] }, memory: {}, disks: [{ roles: ["system"] }] })

    title: machine ? (machine.id === "local" ? qsTr("Control Plane") : machine.name) : ""
    // (what the machine said when it connected, until it answers: the line stays put)
    // (the hostname only when it says more than the name above it)
    readonly property string hostname: { const h = usage ? usage.hostname : machine && machine.info ? machine.info.hostname : ""; return h && (!machine || h !== machine.name) ? h : "" }
    note: usage ? [dlg.hostname, usage.os, usage.uptime_s > 0 ? qsTr("up %1").arg(dlg.uptime(usage.uptime_s)) : ""].filter(s => s).join("  ·  ")
                    : dlg.hostname ? dlg.hostname : machine && machine.id === "local" ? qsTr("The server itself") : ""

    function show(m, which) {
        machine = m; usage = null; err = ""
        gen++
        storage.reset()
        tab = which === "storage" || (which === "resources" && backend.resourcesSupported) ? which : "usage"
        open()
        if (usageTab) fetch()
        else if (tab === "storage") storage.load(false)
        else fetchOnce()
    }
    function pick(k) {
        if (k === tab) return
        tab = k
        scrollToTop()
        if (k === "storage") { tick.stop(); storage.load(false) } // (the server keeps a scan a minute)
        else if (k === "resources") { tick.stop(); if (!usage) fetchOnce() }
        else fetch()
    }
    function fetch() {
        const g = gen
        backend.request("GET", "/machines/" + encodeURIComponent(machine.id) + "/usage", null, (e, r) => {
            if (g !== dlg.gen) return
            if (e) dlg.err = e.charAt(0).toUpperCase() + e.slice(1) + (e.endsWith(".") ? "" : ".")
            else { dlg.usage = r; dlg.err = "" }
            if (dlg.visible && dlg.usageTab) tick.restart()
        })
    }
    // the machine's memory for Resources' head, read once
    function fetchOnce() {
        const g = gen
        backend.request("GET", "/machines/" + encodeURIComponent(machine.id) + "/usage", null, (e, r) => { if (g === dlg.gen && !e && r && r.memory) dlg.usage = r })
    }
    onClosed: { gen++; tick.stop(); storage.reset() }
    property int tickMs: 2500 // how soon Usage asks again after an answer (tests)
    Timer { id: tick; interval: dlg.tickMs; onTriggered: if (dlg.visible && dlg.usageTab) dlg.fetch() }

    // ---- human units ----
    function bytes(n) {
        n = Number(n || 0)
        const units = ["B", "KB", "MB", "GB", "TB", "PB"]
        let i = 0
        while (n >= 1024 && i < units.length - 1) { n /= 1024; i++ }
        return n.toLocaleString(Qt.locale(), 'f', i === 0 || n >= 10 ? 0 : 1) + " " + units[i]
    }
    function uptime(s) {
        const d = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60)
        if (d > 0) return (d === 1 ? qsTr("1 day") : qsTr("%1 days").arg(d)) + (h > 0 ? " " + qsTr("%1 h").arg(h) : "")
        if (h > 0) return qsTr("%1 h %2 min").arg(h).arg(m)
        return qsTr("%1 min").arg(m)
    }
    function roleName(r) {
        return r === "system" ? qsTr("System") : r === "docker" ? qsTr("Docker") : r === "data" ? qsTr("Switchboard data") : r
    }
    function dockerTiles(d) { // [number, what it counts]; sizes only when Docker reported them
        const t = [[String(d.chats), qsTr("chats running")], [String(d.containers), qsTr("containers running")],
                   [String(d.images), d.images_bytes ? qsTr("images, %1").arg(bytes(d.images_bytes)) : qsTr("images")]]
        if (d.cache_bytes) t.push([bytes(d.cache_bytes), qsTr("build cache")])
        return t
    }
    // Usage's tile for what agents run here beside their chats (opens Resources)
    readonly property var resTile: !backend.resourcesSupported || !machine ? []
        : [[String((backend.resources, backend.machineResources(machine.id).filter(r => r.state !== "stopped").length)), qsTr("VMs and devices"), "resources"]]
    readonly property bool failed: err !== "" && usage === null
    readonly property bool wide: width > 720
    function fixed(x, d) { return Number(x || 0).toLocaleString(Qt.locale(), 'f', d) }

    component Card: Rectangle {
        default property alias items: cardCol.data
        property alias gap: cardCol.spacing
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 1 // (side by side: equal)
        implicitHeight: cardCol.implicitHeight + 28
        radius: Ui.cardCorner
        color: Ui.surface
        border.color: Ui.line
        ColumnLayout {
            id: cardCol
            x: 14; y: 14
            width: parent.width - 28
            spacing: 14
        }
    }
    component Section: ColumnLayout { // a name close above what it names
        property alias title: sectionLabel.text
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        spacing: 4
        FieldLabel { id: sectionLabel }
    }

    // ---- Storage ----
    MachineStorage {
        id: storage
        objectName: "machineStorage"
        visible: dlg.tab === "storage"
        Layout.fillWidth: true
        machine: dlg.machine
    }

    // ---- Resources: what agents run here beside their chats ----
    MachineResources {
        id: resources
        objectName: "machineResources"
        visible: dlg.tab === "resources"
        Layout.fillWidth: true
        machine: dlg.machine ? (backend.machines.find(m => m.id === dlg.machine.id) || dlg.machine) : null
        active: dlg.visible && dlg.tab === "resources"
        memTotal: dlg.usage && dlg.usage.memory ? Number(dlg.usage.memory.total || 0) : 0
        onOpenStorage: dlg.pick("storage")
        onCloseRequested: dlg.close()
    }

    // ---- nothing read yet, and it failed ----
    Rectangle {
        visible: dlg.usageTab && dlg.failed
        Layout.fillWidth: true
        implicitHeight: errCol.implicitHeight + 28
        radius: Ui.cardCorner
        color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.08)
        ColumnLayout {
            id: errCol
            x: 14; y: 14
            width: parent.width - 28
            spacing: 4
            Text { textFormat: Text.PlainText; text: qsTr("Can't read this machine"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: dlg.err; color: Ui.text; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("Trying again every few seconds while this is open."); color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap }
        }
    }

    // ---- the readings (shown at once, filling in when the first answer comes) ----
    GridLayout {
        visible: dlg.usageTab && !dlg.failed
        Layout.fillWidth: true
        columns: dlg.width > 480 ? 2 : 1
        columnSpacing: 12
        rowSpacing: 12
        Card {
            objectName: "machineCpuCard"
            UsageMeter {
                Layout.fillWidth: true
                large: true
                label: qsTr("CPU")
                highText: qsTr("busy")
                fullText: qsTr("very busy")
                known: dlg.usage !== null
                value: (dlg.u.cpu.percent || 0) / 100
                detail: dlg.u.cpu.cores === 1 ? qsTr("1 core") : qsTr("%1 cores").arg(dlg.u.cpu.cores || 0)
            }
            ColumnLayout { // (beside Swap, in its shape)
                Layout.fillWidth: true
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("Load"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                    Text {
                        textFormat: Text.PlainText
                        text: dlg.usage ? [0, 1, 2].map(i => dlg.fixed(dlg.u.cpu.load[i], 2)).join("  ") : "—"
                        color: Ui.strong; font.pixelSize: Ui.fontBody; font.family: Ui.mono; font.weight: Font.Medium
                    }
                }
                Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("Over 1, 5 and 15 minutes"); color: Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight }
                HoverHandler { id: loadHover }
                Tip.shown: loadHover.hovered
                Tip.text: qsTr("Work waiting for a CPU")
            }
        }
        Card {
            objectName: "machineMemoryCard"
            UsageMeter {
                Layout.fillWidth: true
                large: true
                label: qsTr("Memory")
                known: dlg.usage !== null
                value: dlg.u.memory.total ? dlg.u.memory.used / dlg.u.memory.total : 0
                detail: qsTr("%1 of %2  ·  %3 available").arg(dlg.bytes(dlg.u.memory.used)).arg(dlg.bytes(dlg.u.memory.total)).arg(dlg.bytes(dlg.u.memory.available))
            }
            UsageMeter {
                Layout.fillWidth: true
                visible: !dlg.usage || dlg.u.memory.swap_total > 0
                label: qsTr("Swap")
                known: dlg.usage !== null
                value: dlg.u.memory.swap_total ? dlg.u.memory.swap_used / dlg.u.memory.swap_total : 0
                detail: qsTr("%1 of %2").arg(dlg.bytes(dlg.u.memory.swap_used)).arg(dlg.bytes(dlg.u.memory.swap_total))
            }
        }
    }

    // ---- pressure: what the server makes of it, and how long work there waited ----
    readonly property var pressure: Res.pressureOf(usage ? usage.pressure : machine && machine.online && !machine.outdated ? machine.pressure : null) // (the machines list's until it answers: the cards keep their places)
    readonly property var chatMem: pressure && pressure.chats && pressure.chats.memory_max > 0 ? pressure.chats : null
    function waits(p) { // [what for, percent of the last 10 seconds]; only what the machine reported
        return [[qsTr("CPU"), p.cpu], [qsTr("Memory"), p.memory], [qsTr("Disk"), p.io]].filter(w => w[1]).map(w => [w[0], Math.round(w[1].some || 0)])
    }
    readonly property bool hasDisks: (u.disks || []).length > 0
    GridLayout {
        visible: dlg.usageTab && !dlg.failed && (dlg.pressure !== null || dlg.hasDisks)
        Layout.fillWidth: true
        columns: dlg.wide && dlg.pressure !== null && dlg.hasDisks ? 2 : 1
        columnSpacing: 12
        rowSpacing: 12
        Section {
            visible: dlg.pressure !== null
            Layout.fillHeight: true
            title: qsTr("Pressure")
            Card {
                objectName: "machinePressureCard"
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Chip {
                        objectName: "machinePressureLevel"
                        Layout.alignment: Qt.AlignTop
                        filled: true
                        text: dlg.pressure ? Res.pressureWord(dlg.pressure) : ""
                        tint: dlg.pressure ? Res.pressureTint(dlg.pressure) : Ui.muted
                    }
                    Text {
                        objectName: "machinePressureReason"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: { const r = dlg.pressure ? dlg.pressure.reason || qsTr("Room for more work") : ""; return r.charAt(0).toUpperCase() + r.slice(1) }
                        color: Ui.text
                        font.pixelSize: Ui.fontBody
                    }
                }
                UsageMeter { // all chats' work against the ceiling it shares
                    objectName: "machineChatMemory"
                    Layout.fillWidth: true
                    visible: dlg.chatMem !== null
                    label: qsTr("Chats' memory")
                    value: dlg.chatMem ? dlg.chatMem.memory / dlg.chatMem.memory_max : 0
                    detail: dlg.chatMem ? qsTr("%1 of the %2 chats may use together").arg(dlg.bytes(dlg.chatMem.memory)).arg(dlg.bytes(dlg.chatMem.memory_max)) : ""
                }
                Text {
                    objectName: "machineWaits"
                    Layout.fillWidth: true
                    visible: text !== ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: { const w = dlg.pressure ? dlg.waits(dlg.pressure) : []; return w.length ? qsTr("Time work waited, last 10 seconds: %1").arg(w.map(x => qsTr("%1 %2%").arg(x[0]).arg(x[1])).join("  ·  ")) : "" }
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
        }
        Section {
            visible: dlg.hasDisks
            Layout.fillHeight: true
            title: qsTr("Disks")
            Card {
                objectName: "machineDisksCard"
                Repeater {
                    model: (dlg.u.disks || []).length // a count: the meters stay, and ease to each reading
                    UsageMeter {
                        required property int index
                        readonly property var modelData: dlg.u.disks[index] || {}
                        Layout.fillWidth: true
                        label: (modelData.roles || []).map(r => dlg.roleName(r)).join(", ")
                        sublabel: modelData.mount ? modelData.mount + (modelData.fs ? "  " + modelData.fs : "") : ""
                        highText: qsTr("filling up")
                        fullText: qsTr("nearly full")
                        known: dlg.usage !== null
                        value: (modelData.percent || 0) / 100
                        detail: qsTr("%1 free of %2").arg(dlg.bytes(modelData.free)).arg(dlg.bytes(modelData.total))
                    }
                }
            }
        }
    }

    // ---- Docker ----
    Section {
        visible: dlg.usageTab && dlg.usage !== null && !!dlg.usage.docker
        title: qsTr("Docker")
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Repeater {
                model: dlg.usage && dlg.usage.docker ? dlg.dockerTiles(dlg.usage.docker).concat(dlg.resTile) : []
                Card {
                    id: tile
                    required property var modelData
                    readonly property bool link: modelData.length > 2 // (Resources' tile: opens the tab)
                    objectName: link ? "machineResourcesTile" : ""
                    property bool hot: false
                    data: [ // (on the whole card, its padding too)
                        HoverHandler { enabled: tile.link; cursorShape: Qt.PointingHandCursor; onHoveredChanged: tile.hot = hovered },
                        TapHandler { enabled: tile.link; onTapped: dlg.pick("resources") },
                        KeyPress { corner: tile.radius; enabled: tile.link; onPressed: dlg.pick("resources") }
                    ]
                    Accessible.role: tile.link ? Accessible.Button : Accessible.StaticText
                    Accessible.name: modelData[0] + " " + modelData[1]
                    border.color: tile.hot ? Ui.accent : Ui.line
                    gap: 2
                    Text { textFormat: Text.PlainText; text: tile.modelData[0]; color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold; font.family: Ui.mono }
                    Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: tile.modelData[1]; color: tile.hot ? Ui.accentInk : Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight }
                }
            }
        }
    }

    // ---- the machine's Docker: what Set up again would fix there (the server's sentences) ----
    // (the usage's reading when there is one, the machines list's until then)
    readonly property var dockerHost: usage && usage.docker_host ? usage.docker_host : machine ? (machine.docker || null) : null
    ColumnLayout {
        objectName: "machineDockerNotices"
        visible: dlg.usageTab && Res.dockerNotices(dlg.dockerHost).length > 0
        Layout.fillWidth: true
        spacing: 6
        Repeater {
            model: dlg.usageTab ? Res.dockerNotices(dlg.dockerHost) : []
            ColumnLayout {
                id: notice
                required property var modelData
                Layout.fillWidth: true
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "triangle-alert"; size: 13; color: Ui.warn }
                    Text {
                        objectName: "machineDockerNotice"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: notice.modelData.text
                        color: Ui.text
                        font.pixelSize: Ui.fontBody
                    }
                }
                FixHelp {
                    Layout.fillWidth: true
                    Layout.leftMargin: 21
                    command: notice.modelData.command || ""
                    docs: notice.modelData.docs || ""
                    checkAgain: false
                }
            }
        }
    }

    // ---- the host ----
    Section {
        visible: dlg.usageTab && dlg.usage !== null
        title: qsTr("Host")
        Card {
            objectName: "machineHostCard"
            GridLayout {
                Layout.fillWidth: true
                columns: dlg.wide ? 2 : 1
                columnSpacing: 40 // (the second column starts with the cards' above)
                rowSpacing: 8
                Repeater {
                    model: dlg.usage ? [
                        [qsTr("Hostname"), dlg.usage.hostname],
                        [qsTr("System"), dlg.usage.os],
                        [qsTr("Kernel"), dlg.usage.kernel ? dlg.usage.kernel + (dlg.usage.arch ? "  (" + dlg.usage.arch + ")" : "") : ""],
                        [qsTr("Up for"), dlg.usage.uptime_s > 0 ? dlg.uptime(dlg.usage.uptime_s) : ""],
                        [qsTr("Docker"), Res.dockerHostLine(dlg.dockerHost)],
                        [qsTr("Docker data"), dlg.usage.docker ? dlg.usage.docker.root : ""],
                        [qsTr("Switchboard"), dlg.machine && dlg.machine.info ? dlg.machine.info.build || "" : ""],
                        [qsTr("Tailscale"), dlg.machine && dlg.machine.info ? dlg.machine.info.tailscale_version || "" : ""]
                    ].filter(f => f[1]) : []
                    RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        Layout.alignment: Qt.AlignTop
                        spacing: 16
                        Text { textFormat: Text.PlainText; Layout.alignment: Qt.AlignTop; Layout.preferredWidth: 90; text: modelData[0]; color: Ui.muted; font.pixelSize: Ui.fontBody }
                        Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: modelData[1]; color: Ui.text; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
                    }
                }
            }
        }
    }

    // ---- header: how fresh it is, and the tabs ----
    headerActions: [
        StatusLamp {
            visible: dlg.width >= 700
            status: dlg.tab === "resources" ? "running"
                  : !dlg.usageTab ? (storage.loading || storage.cleaning !== "" ? "running" : storage.err !== "" ? "error" : "idle")
                  : dlg.live ? "running" : dlg.err !== "" ? "error" : "idle"
        },
        Text {
            objectName: "machineFresh"
            visible: dlg.width >= 700
            Layout.maximumWidth: 220
            Layout.rightMargin: 8
            textFormat: Text.PlainText
            text: dlg.tab === "resources" ? qsTr("Live")
                : !dlg.usageTab ? (storage.cleaning !== "" ? qsTr("Cleaning up…") : storage.loading ? qsTr("Measuring…")
                                  : storage.report ? qsTr("Measured %1").arg(new Date(storage.report.taken).toLocaleTimeString(Qt.locale(), Locale.ShortFormat))
                                  : storage.err !== "" ? qsTr("Not read") : "")
                : dlg.live ? qsTr("Live, every few seconds")
                : dlg.err !== "" && dlg.usage !== null ? qsTr("Couldn't refresh: %1").arg(dlg.err)
                : dlg.err !== "" ? qsTr("Not answering")
                : qsTr("Reading…")
            color: dlg.usageTab && dlg.err !== "" && dlg.usage !== null ? Ui.warn : Ui.muted
            font.pixelSize: Ui.fontBody
            elide: Text.ElideRight
        },
        Segmented {
            objectName: "machineTabs"
            cellMin: 86 // ("Resources" whole)
            options: [{ key: "usage", label: qsTr("Usage") }, { key: "storage", label: qsTr("Storage") }]
                     .concat(backend.resourcesSupported ? [{ key: "resources", label: qsTr("Resources") }] : [])
            current: dlg.tab
            onPicked: (k) => dlg.pick(k)
        }
    ]
}
