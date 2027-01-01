import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Switchboard

// Settings → Machines: the computers chats run on. Each new chat starts on the online
// machine with its project's labels that has the most room (CPU, memory, disk, chats; where
// its image is built already; cheaper ones on a tie), and stays there. Adding one gives an
// install command for it; removing one lets its running chats finish first.
ColumnLayout {
    id: pane
    spacing: 28
    property var added: null     // the machine just added: its token is shown once
    property string err: ""
    property string editing: ""  // the machine whose labels, capacity and price are open
    property var edit: ({})
    // a machine being set up over SSH
    property var setupMachine: null
    property string setupName: ""
    property string setupTarget: ""
    readonly property bool settingUp: setupMachine !== null && hostSetup.state !== "idle"
    readonly property string networkName: Ui.networkName((backend.server.network || {}).kind || "")
    readonly property bool takesMacs: ((backend.server.network || {}).machine_os || []).indexOf("darwin") >= 0
    readonly property string computer: takesMacs ? qsTr("a computer") : qsTr("a Linux computer")

    function create(then) {
        backend.requestConfirmed("POST", "/machines", { name: mname.text.trim(), labels: mlabels.text.split(",").map(s => s.trim()).filter(s => s) }, qsTr("Add this machine"), (e, r) => {
            if (e === "cancelled") return
            pane.err = e || ""
            if (e) return
            mname.text = ""; mlabels.text = ""
            backend.loadMachines()
            then(r)
        })
    }
    function setUp() {
        setupName = mname.text.trim()
        setupTarget = mssh.text.trim()
        create((r) => {
            pane.setupMachine = r.machine
            mssh.text = ""
            // Tailscale is set up there too; on another network the machine must be on it already
            const kind = (backend.server.network || {}).kind || "tailscale"
            hostSetup.setupMachine(pane.setupTarget, r.server, r.token, kind === "tailscale" ? "tailscale" : "none", r.plain_ok === true)
        })
    }
    // gave up on a failed setup: the machine it made goes too
    function abandon() {
        hostSetup.cancel()
        if (setupMachine) backend.requestConfirmed("DELETE", "/machines/" + setupMachine.id + "?force=1", null, qsTr("Remove this machine"), () => backend.loadMachines())
        setupMachine = null
    }

    function patch(id, body) {
        backend.request("PATCH", "/machines/" + id, body, (e) => { pane.err = e || ""; backend.loadMachines() })
    }
    function gb(n) { const g = Number(n || 0) / (1 << 30); return qsTr("%1 GB").arg(g.toLocaleString(Qt.locale(), 'f', g < 10 ? 1 : 0)) }
    function detail(m) {
        const i = m.info || {}
        const parts = []
        if (i.os === "darwin") parts.push(i.provider === "docker-desktop" ? qsTr("Mac (Docker Desktop)") : i.provider ? qsTr("Mac (%1)").arg(i.provider) : qsTr("Mac"))
        if (i.hostname && i.hostname !== m.name) parts.push(i.hostname) // the name above says it when they match
        if (i.cpus) parts.push(i.cpus === 1 ? qsTr("1 CPU") : qsTr("%1 CPUs").arg(i.cpus))
        if (i.memory_mb) parts.push(qsTr("%1 GB").arg(Math.round(i.memory_mb / 1024)))
        if (m.disk && m.disk.total) parts.push(m.disk.low ? qsTr("low on disk: %1 free").arg(gb(m.disk.free)) : qsTr("%1 of %2 disk free").arg(gb(m.disk.free)).arg(gb(m.disk.total)))
        const p = m.online ? Res.pressureOf(m.pressure) : null
        if (p) parts.push(p.level !== "ok" && p.reason ? p.reason : qsTr("CPU %1%, memory %2%").arg(Math.round(p.cpu_percent || 0)).arg(p.memory_total > 0 ? Math.round(100 - 100 * p.memory_available / p.memory_total) : 0))
        if (i.tailscale_version) parts.push(qsTr("Tailscale %1").arg(i.tailscale_version))
        if (m.id === "local") parts.unshift(qsTr("the server itself"))
        return parts.join(" · ")
    }
    // a price per hour as typed: "0.12", "1.5", "3" (0: nothing extra, shown empty)
    function priceText(p) { return p > 0 ? String(Math.round(p * 10000) / 10000) : "" }
    Component.onCompleted: backend.loadMachines()
    onVisibleChanged: if (!visible) usageSheet.close() // (Settings closed under it: a notification's click)
    function showMachine(id, which) {
        const m = backend.machines.find(x => x.id === id)
        if (m) usageSheet.show(m, which)
        else backend.toast(qsTr("That machine isn't here any more"))
    }
    // the list's columns (the header names them)
    readonly property int loadW: 120
    readonly property int actW: 66
    readonly property int runsW: 72
    function stateTint(m) { return m.outdated ? Ui.warn : !m.online ? Ui.bad : m.state === "draining" ? Ui.warn : Ui.ok }
    // a machine that runs another build than the server's (it was told to update itself): what it
    // runs, whether it updates on its own, and the server's reason when it can't, or not yet
    function outdatedText(m) {
        const o = m.outdated
        if (!o.self_update) {
            const byHand = qsTr("runs %1 on %2: update it by hand").arg(o.build || "?").arg(o.arch || "?")
            return o.reason ? byHand + " (" + o.reason + ")" : byHand
        }
        return o.reason ? qsTr("runs %1, waiting for its update: %2").arg(o.build || "?").arg(o.reason)
                        : qsTr("runs %1: updating itself to the server's").arg(o.build || "?")
    }
    function subtitle(m) {
        const parts = [m.outdated ? outdatedText(m) : detail(m)]
        if ((m.price || 0) > 0) parts.push(qsTr("%1 an hour").arg(priceText(m.price)))
        return parts.filter(s => s).join(" · ")
    }
    // what agents run there beside their chats: "2 Docker · 9.4 GB" ("" when nothing)
    function resLine(m) { return backend.resourcesSupported ? (backend.resources, Res.machineLine(m)) : "" }

    SettingsSection {
        title: qsTr("Where chats run")
        description: qsTr("A new chat starts on the online machine with the most room that has its project's labels, and stays there.")
        hint: qsTr("Turn off “Runs chats” for the server to keep its CPU and memory free.")
        hintDoc: "concepts/placement.md"

        SettingsCard {
            padding: 0
            spacing: 0
            SettingsListRow { // the columns
                header: true
                title: qsTr("Machine")
                leadingWidth: 34
                metaWidth: pane.loadW
                meta: Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignRight; textFormat: Text.PlainText; text: qsTr("Chats"); color: Ui.muted; font.pixelSize: Ui.fontSmall; font.weight: Font.Medium }
                actionsWidth: pane.actW
                trailingWidth: pane.runsW
                trailing: Text { textFormat: Text.PlainText; text: qsTr("Runs chats"); color: Ui.muted; font.pixelSize: Ui.fontSmall; font.weight: Font.Medium }
            }
            Repeater {
                model: backend.machines
                SettingsListRow {
                    id: row
                    required property var modelData
                    readonly property var m: modelData
                    readonly property bool open: pane.editing === m.id
                    divider: true
                    title: m.id === "local" ? qsTr("Control Plane") : m.name
                    subtitle: pane.subtitle(m)
                    subtitleWraps: !!(m.outdated && m.outdated.reason)
                    leadingWidth: 34
                    RowLayout { // what agents run there beside their chats (opens its Resources)
                        objectName: "machineResLine"
                        visible: resText.text !== ""
                        Layout.fillWidth: true
                        Layout.leftMargin: 48 // (under the name)
                        Layout.topMargin: -10
                        spacing: 6
                        Icon { name: "container"; size: 12; color: Ui.muted }
                        Text {
                            id: resText
                            objectName: "machineResText"
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: (backend.resources, backend.machines, pane.resLine(row.m))
                            color: resHover.hovered ? Ui.accentInk : Ui.muted
                            font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                            HoverHandler { id: resHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: usageSheet.show(row.m, "resources") }
                            KeyPress { inset: false; onPressed: usageSheet.show(row.m, "resources") }
                        }
                    }
                    ColumnLayout { // (a bare Repeater would count as a visible child and pad the row)
                        visible: notices.count > 0
                        Layout.fillWidth: true
                        spacing: 10
                        Repeater {
                            id: notices // what Set up again would fix in its Docker (the server's words), each with its command and how-to
                            model: Res.dockerNotices(row.m.docker)
                            ColumnLayout {
                                id: notice
                                required property var modelData
                                Layout.fillWidth: true
                                Layout.leftMargin: 48 // (under the name)
                                Layout.topMargin: -6
                                spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "triangle-alert"; size: 12; color: Ui.warn }
                                    Text {
                                        objectName: "machineDockerNotice"
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        Tip.shown: truncated && noticeTip.hovered
                                        Tip.text: text
                                        HoverHandler { id: noticeTip }
                                        text: notice.modelData.text
                                        color: Ui.muted
                                        font.pixelSize: Ui.fontSmall
                                    }
                                }
                                FixHelp {
                                    folded: true
                                    Layout.fillWidth: true
                                    Layout.leftMargin: 18
                                    command: notice.modelData.command || ""
                                    docs: notice.modelData.docs || ""
                                    checkAgain: false
                                }
                            }
                        }
                    }
                    leading: IconTile { icon: row.m.id === "local" ? "server" : "monitor"; status: pane.stateTint(row.m) }
                    badges: [
                        Chip {
                            visible: !!row.m.outdated || !row.m.online || row.m.state === "draining"
                            text: row.m.outdated ? (row.m.outdated.self_update && !row.m.outdated.reason ? qsTr("updating itself") : qsTr("outdated"))
                                : !row.m.online ? qsTr("offline") : row.m.removing ? qsTr("removing when idle") : qsTr("no new chats")
                            tint: row.m.outdated ? Ui.warn : !row.m.online ? Ui.bad : Ui.warn
                        },
                        Chip { // how hard it is pressed, as the server measures it
                            objectName: "machinePressure"
                            readonly property var p: row.m.online && !row.m.outdated ? Res.pressureOf(row.m.pressure) : null
                            visible: !!p && p.level !== "ok"
                            text: p ? Res.pressureWord(p) : ""
                            tint: p ? Res.pressureTint(p) : Ui.muted
                            tip: p ? p.reason || "" : ""
                        },
                        Repeater {
                            model: row.m.labels || []
                            Chip { required property string modelData; text: modelData; tint: Ui.accentInk }
                        }
                    ]
                    // load: running chats out of its capacity
                    metaWidth: pane.loadW
                    meta: Text {
                        objectName: "machineChats"
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignRight
                        textFormat: Text.PlainText
                        text: row.m.capacity > 0 ? qsTr("%1 of %2 chats").arg(row.m.running).arg(row.m.capacity) : qsTr("%n chat(s)", "", row.m.running || 0)
                        color: row.m.capacity > 0 && row.m.running >= row.m.capacity ? Ui.warn : Ui.text
                        font.pixelSize: Ui.fontBody
                    }
                    actionsWidth: pane.actW
                    actions: [
                        IconButton { // its live usage
                            objectName: "machineStats"
                            opacity: row.hovered || row.open || activeFocus ? 1 : 0
                            icon: "activity"
                            tip: qsTr("CPU, memory, disks and storage")
                            onClicked: usageSheet.show(row.m)
                        },
                        IconButton {
                            objectName: "machineEdit"
                            opacity: row.hovered || row.open || activeFocus ? 1 : 0
                            icon: "pencil"
                            active: row.open
                            tip: row.open ? qsTr("Close") : qsTr("Labels, chats at once and price")
                            onClicked: {
                                if (row.open) { pane.editing = ""; return }
                                pane.edit = { labels: (row.m.labels || []).join(", "), capacity: String(row.m.capacity), price: pane.priceText(row.m.price || 0),
                                              androidLimit: String(Res.androidCap(row.m.capability).limit || 0),
                                              browserLimit: String(Res.capOf(row.m.capability, "browser").limit || 0) }
                                pane.editing = row.m.id
                            }
                        }
                    ]
                    trailingWidth: pane.runsW
                    trailing: MiniSwitch { // off: no new chats start here; the ones running finish here
                        visible: !row.m.removing
                        checked: row.m.state === "active"
                        tip: checked ? qsTr("New chats can start here") : qsTr("No new chats start here")
                        onToggled: (on) => pane.patch(row.m.id, { state: on ? "active" : "draining" })
                    }

                    Rectangle { // being removed: it goes once its chats finish
                        visible: !!row.m.removing
                        Layout.fillWidth: true
                        Layout.leftMargin: 48
                        implicitHeight: remRow.implicitHeight + 16
                        radius: Ui.rowCorner
                        color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.08)
                        RowLayout {
                            id: remRow
                            x: 12; y: 8
                            width: parent.width - 20
                            spacing: 8
                            Icon { name: "clock"; size: 14; color: Ui.warn }
                            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("Removed once its chats finish. Remove now loses uncommitted work there."); color: Ui.text; font.pixelSize: Ui.fontBody; elide: Text.ElideRight }
                            PrimaryButton { quiet: true; flat: true; implicitHeight: 28; text: qsTr("Keep"); onClicked: pane.patch(row.m.id, { state: "active" }) }
                            ConfirmButton { // its chats stop now; their committed work is safe here
                                implicitHeight: 28
                                text: qsTr("Remove now")
                                confirmText: qsTr("Stop its chats and uninstall it?")
                                onConfirmed: backend.requestConfirmed("DELETE", "/machines/" + row.m.id + "?force=1", null, qsTr("Remove this machine"), (e) => { if (e === "cancelled") return; pane.err = e || ""; backend.loadMachines() })
                            }
                        }
                    }
                    Rectangle { // labels, capacity and price, open in place
                        visible: row.open
                        Layout.fillWidth: true
                        Layout.leftMargin: 48
                        implicitHeight: editCol.implicitHeight + 24
                        radius: Ui.rowCorner
                        color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.35)
                        border.color: Ui.line
                        ColumnLayout {
                            id: editCol
                            x: 12; y: 12
                            width: parent.width - 24
                            spacing: 12
                            GridLayout {
                                Layout.fillWidth: true
                                columns: 3
                                columnSpacing: 10
                                rowSpacing: 4
                                FieldLabel { text: qsTr("Labels"); topPadding: 0 }
                                FieldLabel { text: qsTr("Chats at once"); topPadding: 0 }
                                FieldLabel { text: qsTr("Price an hour"); topPadding: 0 }
                                FieldHelp { text: qsTr("Separated by commas.") }
                                Item { implicitWidth: 1 }
                                FieldHelp { text: qsTr("Same currency for every machine.") }
                                Field {
                                    id: lbl
                                    Layout.fillWidth: true
                                    placeholderText: qsTr("gpu, fast")
                                    text: row.open ? pane.edit.labels : ""
                                    onTextEdited: pane.edit.labels = text // kept when the list refreshes
                                }
                                Field {
                                    id: cap
                                    Layout.preferredWidth: 96
                                    horizontalAlignment: TextInput.AlignHCenter
                                    text: row.open ? pane.edit.capacity : ""
                                    onTextEdited: pane.edit.capacity = text
                                    validator: IntValidator { bottom: 1; top: 256 }
                                }
                                Field {
                                    id: price
                                    Layout.preferredWidth: 190
                                    horizontalAlignment: TextInput.AlignHCenter
                                    placeholderText: qsTr("Free")
                                    text: row.open ? pane.edit.price : ""
                                    onTextEdited: pane.edit.price = text
                                    // a dot or a comma, up to four decimals; empty: costs nothing extra
                                    validator: RegularExpressionValidator { regularExpression: /^\d{0,5}([.,]\d{0,4})?$/ }
                                }
                            }
                            // ---- Android devices here: what it can run, and how many at once ----
                            RowLayout {
                                objectName: "machineAndroid"
                                readonly property var ac: Res.androidCap(row.m.capability)
                                visible: !!(row.m.capability && row.m.capability.android)
                                Layout.fillWidth: true
                                spacing: 10
                                Icon { Layout.alignment: Qt.AlignVCenter; name: "smartphone"; size: 14; color: parent.ac.tier === "device" ? Ui.muted : Ui.warn }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignVCenter
                                    spacing: 2
                                    Text {
                                        objectName: "machineAndroidCap"
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        wrapMode: Text.Wrap
                                        text: parent.parent.ac.tier === "device" ? qsTr("Can run Android devices.") : qsTr("Can't run Android devices: %1").arg(Res.androidCantLine(parent.parent.ac))
                                        color: parent.parent.ac.tier === "device" ? Ui.text : Ui.warn
                                        font.pixelSize: Ui.fontBody
                                    }
                                    Text {
                                        visible: parent.parent.ac.tier === "device"
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        wrapMode: Text.Wrap
                                        text: qsTr("How many may run here at once; 0 means no limit.")
                                        color: Ui.muted
                                        font.pixelSize: Ui.fontSmall
                                    }
                                }
                                ColumnLayout {
                                    visible: parent.ac.tier === "device"
                                    spacing: 2
                                    FieldLabel { text: qsTr("Android devices at once"); topPadding: 0 }
                                    Field {
                                        id: alimit
                                        objectName: "machineAndroidLimit"
                                        Layout.preferredWidth: 96
                                        horizontalAlignment: TextInput.AlignHCenter
                                        text: row.open ? (pane.edit.androidLimit || "0") : ""
                                        onTextEdited: pane.edit.androidLimit = text
                                        validator: IntValidator { bottom: 0; top: 64 }
                                    }
                                }
                            }
                            // ---- the browser here: whether it can run one, and how many at once ----
                            RowLayout {
                                objectName: "machineBrowser"
                                readonly property var bc: Res.capOf(row.m.capability, "browser")
                                visible: !!(row.m.capability && row.m.capability.browser)
                                Layout.fillWidth: true
                                spacing: 10
                                Icon { Layout.alignment: Qt.AlignVCenter; name: "app-window"; size: 14; color: parent.bc.tier === "browser" ? Ui.muted : Ui.warn }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignVCenter
                                    spacing: 2
                                    Text {
                                        objectName: "machineBrowserCap"
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        wrapMode: Text.Wrap
                                        text: parent.parent.bc.tier === "browser" ? qsTr("Can run agents' browsers.") : qsTr("Can't run a browser: %1").arg(parent.parent.bc.reason || qsTr("not supported"))
                                        color: parent.parent.bc.tier === "browser" ? Ui.text : Ui.warn
                                        font.pixelSize: Ui.fontBody
                                    }
                                    Text {
                                        visible: parent.parent.bc.tier === "browser"
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        wrapMode: Text.Wrap
                                        text: qsTr("How many may run here at once; 0 means no limit.")
                                        color: Ui.muted
                                        font.pixelSize: Ui.fontSmall
                                    }
                                }
                                ColumnLayout {
                                    visible: parent.bc.tier === "browser"
                                    spacing: 2
                                    FieldLabel { text: qsTr("Browsers at once"); topPadding: 0 }
                                    Field {
                                        id: blimit
                                        objectName: "machineBrowserLimit"
                                        Layout.preferredWidth: 96
                                        horizontalAlignment: TextInput.AlignHCenter
                                        text: row.open ? (pane.edit.browserLimit || "0") : ""
                                        onTextEdited: pane.edit.browserLimit = text
                                        validator: IntValidator { bottom: 0; top: 64 }
                                    }
                                }
                            }
                            Text { // what a removal loses, by its button
                                objectName: "machineRemoveNote"
                                visible: row.m.id !== "local" && !row.m.removing
                                Layout.fillWidth: true
                                Layout.bottomMargin: -4
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: qsTr("Removing uninstalls Switchboard from it. Uncommitted work there is lost.")
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                ConfirmButton { // the server itself can't be removed; one being removed has Keep / Remove now
                                    visible: row.m.id !== "local" && !row.m.removing
                                    text: qsTr("Remove machine")
                                    icon: "trash-2"
                                    confirmText: row.m.running > 0 ? qsTr("Uninstall after its chats?") : qsTr("Uninstall it?")
                                    onConfirmed: { pane.editing = ""; backend.requestConfirmed("DELETE", "/machines/" + row.m.id, null, qsTr("Remove this machine"), (e) => { if (e === "cancelled") return; pane.err = e || ""; backend.loadMachines() }) }
                                }
                                Item { Layout.fillWidth: true }
                                PrimaryButton { quiet: true; flat: true; text: qsTr("Cancel"); onClicked: pane.editing = "" }
                                PrimaryButton {
                                    text: qsTr("Save")
                                    enabled: cap.acceptableInput && price.acceptableInput && (!alimit.visible || alimit.acceptableInput) && (!blimit.visible || blimit.acceptableInput)
                                    onClicked: {
                                        pane.patch(row.m.id, { labels: lbl.text.split(",").map(s => s.trim()).filter(s => s), capacity: parseInt(cap.text),
                                                               price: parseFloat(price.text.replace(",", ".")) || 0 })
                                        const ac = Res.androidCap(row.m.capability)
                                        const lim = parseInt(alimit.text) || 0
                                        if (ac.tier === "device" && lim !== Number(ac.limit || 0))
                                            backend.request("PUT", "/machines/" + encodeURIComponent(row.m.id) + "/resources/android-limit", { limit: lim }, (e) => { if (e) pane.err = e; backend.loadMachines() })
                                        const bc = Res.capOf(row.m.capability, "browser")
                                        const blim = parseInt(blimit.text) || 0
                                        if (bc.tier === "browser" && blim !== Number(bc.limit || 0))
                                            backend.request("PUT", "/machines/" + encodeURIComponent(row.m.id) + "/resources/browser-limit", { limit: blim }, (e) => { if (e) pane.err = e; backend.loadMachines() })
                                        pane.editing = ""
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- add a machine: set up over SSH (or by hand) ----
    SettingsSection {
        visible: !pane.added && !pane.settingUp
        title: qsTr("Add a machine")
        description: ((backend.server.network || {}).machines === false)
            ? qsTr("This server is reachable on its own computer only, so other computers can't join it. Set it up on a network (Tailscale, Headscale or another mesh), or have the machine forward the port over SSH (see the docs: Add machines).")
            : (backend.server.network || {}).kind === "tailscale" ? qsTr("Name %1, then set it up over SSH or run a command on it.").arg(pane.computer)
            : pane.networkName !== "" ? qsTr("Name %1 on the server's network (%2), then set it up over SSH or run a command on it.").arg(pane.computer).arg(pane.networkName)
            : qsTr("Name %1 on the server's network, then set it up over SSH or run a command on it.").arg(pane.computer) // (a server that doesn't say its network)
        SettingsCard {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Field { id: mname; objectName: "machineName"; Layout.fillWidth: true; placeholderText: qsTr("Machine name") }
                Field { id: mlabels; Layout.preferredWidth: 200; placeholderText: qsTr("Labels (optional)") }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Field { id: mssh; Layout.fillWidth: true; placeholderText: qsTr("Its SSH address, like user@host"); onAccepted: if (mname.text.trim() && text.trim()) pane.setUp() }
                PrimaryButton { text: qsTr("Set it up"); icon: "rocket"; enabled: mname.text.trim() !== "" && mssh.text.trim() !== ""; onClicked: pane.setUp() }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Icon { name: "terminal"; size: 13; color: Ui.muted }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Sets it up over SSH, with your keys, and adds it to the pool.")
                    color: Ui.muted; font.pixelSize: Ui.fontBody
                    elide: Text.ElideRight
                }
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Install it by hand")
                    color: byHand.hovered ? Ui.strong : Ui.link
                    opacity: mname.text.trim() !== "" ? 1 : 0.6
                    font.pixelSize: Ui.fontBody
                    HoverHandler { id: byHand; cursorShape: Qt.PointingHandCursor }
                    TapHandler { enabled: mname.text.trim() !== ""; onTapped: pane.create((r) => { pane.added = r }) }
                    KeyPress { inset: false; enabled: mname.text.trim() !== ""; onPressed: pane.create((r) => { pane.added = r }) }
                    Tip.shown: byHand.hovered && mname.text.trim() === ""
                    Tip.text: qsTr("Name the machine first")
                }
            }
            RowLayout { // (the setup over SSH is Linux's only)
                objectName: "machineMac"
                visible: pane.takesMacs && (backend.server.network || {}).machines !== false
                Layout.fillWidth: true
                spacing: 6
                Icon { name: "laptop"; size: 13; color: Ui.muted }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    Layout.maximumWidth: Math.ceil(implicitWidth)
                    text: qsTr("For an Apple Silicon Mac with Docker Desktop, install it by hand.")
                    color: Ui.muted; font.pixelSize: Ui.fontBody
                    elide: Text.ElideRight
                }
                InfoTip {
                    text: qsTr("Its chats run Linux in Docker Desktop's VM and share its kernel: weaker isolation than a Linux machine with KVM. Android emulators, k3d, kind and Xcode projects can't run there.")
                    doc: "how-to/mac-machines.md"
                }
                Item { Layout.fillWidth: true }
            }
        }
    }
    SetupProgress { // the setup, live
        visible: pane.settingUp
        Layout.fillWidth: true
        title: qsTr("Adding %1").arg(pane.setupName)
        target: pane.setupTarget
        onBack: pane.abandon()
    }
    PrimaryButton {
        visible: pane.settingUp && hostSetup.state === "done"
        text: qsTr("Done")
        onClicked: { hostSetup.cancel(); pane.setupMachine = null }
    }
    SettingsCard { // how to connect the new machine, shown once
        visible: pane.added !== null
        tone: Ui.accent
        spacing: 10
        Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: (pane.added && (pane.added.install || "").indexOf("/add-machine.sh") >= 0
                ? qsTr("Paste this into a terminal on “%1”, and the token when it asks. It installs what's missing and joins the pool. If it stops, run it again.")
                : pane.takesMacs ? qsTr("On “%1” (Linux with Docker, or a Mac with Docker Desktop, on the server's network), run this and paste the token when it asks:")
                : qsTr("On “%1” (Linux with Docker, on the server's network), run this and paste the token when it asks:")).arg(pane.added ? pane.added.machine.name : ""); color: Ui.strong; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
        Repeater {
            model: pane.added ? [[qsTr("Command"), pane.added.install], [qsTr("Token"), pane.added.token]] : []
            RowLayout {
                required property var modelData
                Layout.fillWidth: true
                Text { textFormat: Text.PlainText; Layout.preferredWidth: 70; text: modelData[0]; color: Ui.muted; font.pixelSize: Ui.fontBody }
                Field { Layout.fillWidth: true; text: modelData[1]; readOnly: true; selectByMouse: true; Component.onCompleted: cursorPosition = 0; font.family: Ui.mono; font.pixelSize: Ui.fontSmall }
                IconButton { icon: "copy"; tip: qsTr("Copy"); onClicked: { clip.text = modelData[1]; clip.selectAll(); clip.copy() } }
            }
        }
        RowLayout {
            objectName: "machineMacAdded"
            visible: pane.takesMacs
            Layout.fillWidth: true
            spacing: 6
            Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: "laptop"; size: 13; color: Ui.muted }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("On a Mac, it says how chats are isolated there and waits until you accept it. Never reset or purge Docker Desktop's data while chats have work there: that deletes it.")
                color: Ui.muted; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: pane.added && pane.added.server.indexOf("127.0.0.1") >= 0
            text: qsTr("This server only knows its local address, which other machines can't reach: forward its port to the machine over SSH (ssh -N -L 7777:127.0.0.1:7777 on the machine), or set the server up on a network and add the machine again.")
            color: Ui.warn; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("The token is shown only now. The machine appears above as soon as it connects."); color: Ui.muted; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
            PrimaryButton { quiet: true; text: qsTr("Done"); onClicked: pane.added = null }
        }
    }
    TextEdit { id: clip; visible: false }
    MachineUsage { id: usageSheet; objectName: "machineSheet" }
    ErrorBanner { text: pane.err; onDismissed: pane.err = "" }
}
