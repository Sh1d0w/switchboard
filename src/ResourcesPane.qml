import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// Settings → Docker & devices (switchboard-core: docs/site/reference/client-contract.md, "Chat
// resources", "Android devices"): what each machine holds for agents' resources, set up ahead so
// an agent's first use is quick. Docker for agents' card: New machines set it up, Set up (every
// machine that can, or one), each machine's state, size and progress, and its items with Remove.
// Android devices' card: the licence (Set up accepts it), the versions kept ready with their
// download, and each machine's versions with their state, progress, size and Remove, or why it
// can't run devices (the packages it lacks) with Check again. The browser's card (switchboard-core:
// client-contract.md, "Agents' browser"): Browser for agents (every project's default), its Chrome,
// memory, disk and idle stop, and each machine's root with its state, Set up (with the AppArmor
// profile's words first where Set up loads it), Check again, Remove and its Browsers at once. Read by GET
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
        const live = backend.resourceShared.filter(s => s.machine_id === m.machine_id && String(s.kind).startsWith("docker-"))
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
        const asked = ++settingsSeq
        backend.request("GET", "/settings/resources", null, (e, r) => { if (!e && r && asked === pane.settingsSeq) pane.settings = r })
    }
    // GET /settings/resources: android_idle_quiet_min (0..120, 0: off; a server before it has none)
    property var settings: null
    property int settingsSeq: 0 // the last settings read asked, or a save's answer: an older read's answer is dropped
    property bool savingQuiet: false
    readonly property bool hasQuiet: !!settings && settings.android_idle_quiet_min !== undefined
    function setQuiet(text) {
        const n = parseInt(text, 10)
        if (isNaN(n) || n < 0 || n > 120 || n === Number(settings.android_idle_quiet_min)) { quietField.text = String(settings.android_idle_quiet_min); return }
        if (savingQuiet) return // (its answer first)
        savingQuiet = true
        backend.request("PUT", "/settings/resources", { android_idle_quiet_min: n }, (e, r) => {
            pane.savingQuiet = false
            if (e) { backend.toast(e); quietField.text = String(pane.settings.android_idle_quiet_min); return }
            if (r) { pane.settingsSeq++; pane.settings = r } // (the saved answer: a read asked before it is dropped)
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
        const m = l.m, cap = Res.kindCap(m.capability, "docker") // (a setup line: flat or by kind)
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

    // ---- the browser ----
    readonly property var browser: setup && setup.browser ? setup.browser : null
    property string settingUpBrowser: "" // "*" (every machine) or a machine's id: its Set up (or Check again) on its way
    property bool savingBrowser: false   // a setting's PUT on its way
    // a machine's root: the store's live one, else the read's
    function browserRootOf(m) {
        return backend.resourceShared.find(s => s.machine_id === m.machine_id && s.kind === "browser-root")
               || (m.items || []).find(it => it.kind === "browser-root") || null
    }
    readonly property var browserLines: (backend.resourceShared, browser ? (browser.machines || []).map(m => {
        const cap = Res.capOf(m.capability, "browser")
        const has = !!(m.capability && m.capability.browser)
        const root = browserRootOf(m)
        const live = root && root.state !== "removed" ? root : null
        let st = !m.online ? "offline" : !has ? "update" : cap.tier !== "browser" ? "cant"
               : live ? (live.state === "ready" || live.state === "preparing" || live.state === "failed" ? live.state : "missing")
               : root && root.state === "removed" ? "missing" : (m.state === "cant" ? "cant" : m.state || "missing")
        const bytes = live ? Number(live.disk || 0) : Number(m.bytes || 0)
        return { id: m.machine_id, m: m, cap: cap, root: live, state: st, bytes: bytes, running: Number(m.running || 0) }
    }) : [])
    readonly property bool browserBusy: browserLines.some(l => l.state === "preparing")
    readonly property real browserTotal: { let n = 0; for (const l of browserLines) n += l.bytes; return n }
    readonly property int browserHolding: browserLines.filter(l => l.bytes > 0).length
    // a setting of GET /settings/resources (a number), saved when edited; out of its range: back to the saved one
    function setBrowserNumber(key, field, min, max) {
        const n = parseInt(field.text, 10)
        const was = settings ? Number(settings[key]) : NaN
        if (isNaN(n) || n < min || n > max || n === was || savingBrowser) { field.text = isNaN(was) ? "" : String(was); return }
        savingBrowser = true
        const body = {}; body[key] = n
        backend.request("PUT", "/settings/resources", body, (e, r) => {
            pane.savingBrowser = false
            if (e) { backend.toast(e); field.text = String(was); return }
            if (r) { pane.settingsSeq++; pane.settings = r }
        })
    }
    function setBrowserOn(on) {
        if (savingBrowser) return
        savingBrowser = true
        backend.request("PUT", "/settings/resources", { browser_on: on }, (e, r) => {
            pane.savingBrowser = false
            if (e) backend.toast(e)
            if (r) { pane.settingsSeq++; pane.settings = r }
            again.restart()
        })
    }
    function setUpBrowser(machineId) {
        if (settingUpBrowser !== "") return // (one at a time: its answer first)
        settingUpBrowser = machineId || "*"
        backend.request("POST", "/resources/setup", machineId ? { kind: "browser", machines: [machineId] } : { kind: "browser" }, (e, r) => {
            pane.settingUpBrowser = ""
            if (e) backend.toast(e)
            else if (!r || !r.machines || r.machines.length === 0) backend.toast(qsTr("Nothing to set up: every machine that can run a browser is ready, offline, or can't run one"))
            again.restart()
        })
    }
    // Check again, Set up again, and Set up where it loads the AppArmor profile (fix apparmor)
    function checkBrowser(m) {
        if (settingUpBrowser !== "") return
        settingUpBrowser = m.machine_id
        backend.request("POST", "/machines/" + encodeURIComponent(m.machine_id) + "/resources/setup", { kind: "browser" }, (e) => {
            pane.settingUpBrowser = ""
            if (e) backend.toast(e)
            backend.loadMachines()
            again.restart()
        })
    }
    property var limiting: ({}) // machine id -> its Browsers at once PUT on its way
    function setBrowserLimit(m, field) {
        const n = parseInt(field.text, 10)
        const was = Number(Res.capOf(m.capability, "browser").limit || 0)
        if (isNaN(n) || n < 0 || n > 64 || n === was || limiting[m.machine_id]) { field.text = String(was); return }
        const on = Object.assign({}, limiting); on[m.machine_id] = true; limiting = on
        backend.request("PUT", "/machines/" + encodeURIComponent(m.machine_id) + "/resources/browser-limit", { limit: n }, (e) => {
            const off = Object.assign({}, pane.limiting); delete off[m.machine_id]; pane.limiting = off
            if (e) { backend.toast(e); field.text = String(was) }
            backend.loadMachines()
            again.restart()
        })
    }
    function browserStateLine(l) {
        switch (l.state) {
        case "offline": return qsTr("offline")
        case "update": return Res.browserUpdateLine
        case "cant": return qsTr("Can't run a browser: %1").arg(l.cap.reason || qsTr("not supported"))
        case "ready": return [qsTr("Ready"), l.bytes > 0 ? Res.bytes(l.bytes) : "", l.root && l.root.chrome ? Res.chromeWord(l.root.chrome) : "",
                              l.running > 0 ? qsTr("%1 running").arg(l.running) : ""].filter(x => x).join(" · ")
        case "preparing": {
            const p = (l.root || {}).progress || {}
            const t = p.text || qsTr("Building the browser's root")
            return p.unit === "bytes" && Number(p.total || 0) > 0 ? qsTr("%1 · %2").arg(t).arg(Res.bytesOf(p.done || 0, p.total)) : t
        }
        case "failed": { const r = (l.root || {}).reason; return r ? qsTr("Its root couldn't be built: %1").arg(r) : qsTr("Its root couldn't be built") }
        }
        return qsTr("Not set up")
    }

    // ---- Android devices ----
    readonly property var android: setup && setup.android ? setup.android : null
    readonly property var versions: android ? (android.versions || []) : []
    readonly property bool licenseAccepted: !!android && !!android.license_accepted
    property var picked: null     // the versions ticked (null: the server's keep, else its default)
    property bool keepingAndroid: false
    // what Set up is on its way for ("": nothing; "*": every machine; "<machine>" or "<machine>/<api>"):
    // every Set up waits for it, and only its own button spins
    property string settingUpAndroid: ""
    property string checkingAndroid: "" // a machine's Check again on its way
    readonly property var keep: android ? (android.keep || []) : []
    readonly property var ticked: picked !== null ? picked : keep.length > 0 ? keep : versions.filter(v => v.default).map(v => v.api)
    onAndroidChanged: {
        if (!android) return
        const names = {}
        for (const v of versions) names[v.api] = v.name
        Res.versionNames = names
    }
    // a machine's Android items: the read's, each replaced by the store's live one
    function androidItemsOf(m) {
        const out = backend.resourceShared.filter(s => s.machine_id === m.machine_id && String(s.kind).startsWith("android-"))
        for (const it of (m.items || []))
            if (!out.some(x => x.id === it.id)) out.push(it)
        return out
    }
    // a version's state on a machine: ready, preparing, failed, missing, cant (live from the store)
    function versionState(m, items, api) {
        const cap = Res.androidCap(m.capability)
        if (cap.tier !== "device") return "cant"
        const it = items.find(x => x.kind === "android-system" && Number(x.api) === api)
        if (it && it.state !== "removed") {
            if (it.state === "preparing" || it.state === "failed") return it.state
            if (it.state === "ready") return (it.profiles || []).length > 0 ? "ready" : "missing"
        }
        if (it && it.state === "removed") return "missing"
        return (m.versions || {})[String(api)] || "missing"
    }
    readonly property bool androidToSetUp: !licenseAccepted || String(ticked.slice().sort()) !== String(keep.slice().sort())
                                           || androidLines.some(l => !!l.m.online && ticked.some(api => l.versions[api] === "missing" || l.versions[api] === "failed"))
    readonly property var androidLines: (backend.resourceShared, android ? (android.machines || []).map(m => {
        const items = androidItemsOf(m)
        const vs = {}
        for (const v of versions) vs[v.api] = versionState(m, items, v.api)
        let bytes = 0
        for (const it of items) bytes += Number(it.disk || 0)
        const cap = Res.androidCap(m.capability)
        const states = Object.values(vs)
        const st = !m.online ? "offline" : cap.tier !== "device" ? "cant" : states.indexOf("preparing") >= 0 ? "preparing"
                 : states.indexOf("failed") >= 0 ? "failed" : states.indexOf("ready") >= 0 ? "ready" : "missing"
        return { id: m.machine_id, m: m, items: items, versions: vs, bytes: Math.max(bytes, Number(m.bytes || 0)), cap: cap, state: st }
    }) : [])
    readonly property bool androidBusy: androidLines.some(l => l.state === "preparing")
    readonly property real androidTotal: { let n = 0; for (const l of androidLines) n += l.bytes; return n }
    readonly property int androidHolding: androidLines.filter(l => l.bytes > 0).length

    function setTicked(api, on) {
        if (keepingAndroid) return // (its answer first)
        const now = ticked.filter(a => a !== api)
        if (on) now.push(api)
        now.sort((a, b) => a - b)
        picked = now
        keepingAndroid = true
        backend.request("PUT", "/settings/resources", { android_keep: now }, (e) => {
            pane.keepingAndroid = false
            if (e) backend.toast(e)
            pane.load()
        })
    }
    // Set up: the ticked versions kept ready, then set up on every machine that can (or one); the
    // licence shown beside it is accepted with it
    function setUpAndroid(machineId, apis) {
        const want = apis || ticked
        if (want.length === 0 || settingUpAndroid !== "") return // (one at a time: its answer first)
        // (only the card's own Set up, beside the licence, accepts it: a machine's or a version's
        // button shows once it is accepted, and never accepts it for anyone)
        if (machineId && !licenseAccepted) return
        settingUpAndroid = !machineId ? "*" : apis ? machineId + "/" + apis.join(",") : machineId
        const go = () => {
            const body = { kind: "android", apis: want }
            if (!machineId) body.accept_license = true
            if (machineId) body.machines = [machineId]
            backend.request("POST", "/resources/setup", body, (e, r) => {
                pane.settingUpAndroid = ""
                if (e) backend.toast(e)
                else if (!r || !r.machines || r.machines.length === 0) backend.toast(qsTr("Nothing to set up: every machine that can run devices is ready, offline, or can't run them"))
                again.restart()
            })
        }
        if (apis || JSON.stringify(want) === JSON.stringify(keep)) go()
        else backend.request("PUT", "/settings/resources", { android_keep: want }, (e) => { if (e) { pane.settingUpAndroid = ""; backend.toast(e) } else go() })
    }
    function checkAndroid(m) {
        if (checkingAndroid !== "") return
        checkingAndroid = m.machine_id
        backend.request("POST", "/machines/" + encodeURIComponent(m.machine_id) + "/resources/setup", { kind: "android" }, (e) => {
            pane.checkingAndroid = ""
            if (e) backend.toast(e)
            backend.loadMachines()
            again.restart()
        })
    }
    function androidStateLine(l) {
        switch (l.state) {
        case "offline": return keep.length > 0 ? qsTr("offline · sets up when it's back") : qsTr("offline")
        case "cant": return qsTr("Can't run Android devices: %1").arg(Res.androidCantLine(l.cap))
        case "ready": return qsTr("Ready · %1").arg(Res.bytes(l.bytes))
        case "preparing": {
            const it = l.items.find(x => x.state === "preparing") || {}
            const p = it.progress || {}
            const n = (p.steps || []).indexOf(p.step)
            return n >= 0 ? qsTr("Setting up · step %1 of %2").arg(n + 1).arg(p.steps.length) : qsTr("Setting up")
        }
        case "failed": return qsTr("A version couldn't be set up")
        }
        return qsTr("Not set up")
    }
    // a version's line on a machine: "ready · 2.4 GB · Phone", "Downloading Android 15 · 1.1 of 1.7 GB"
    function versionLine(l, api) {
        const it = l.items.find(x => x.kind === "android-system" && Number(x.api) === api) || {}
        switch (l.versions[api]) {
        case "ready": {
            const ps = (it.profiles || []).map(p => Res.profileName(p)).join(", ")
            const d = Number(it.disks || 0) // (chats' device disks built on it: switchboard-core's android-system `disks`)
            return [qsTr("ready"), Number(it.disk || 0) > 0 ? Res.bytes(it.disk) : "", ps,
                    d === 1 ? qsTr("1 chat's device on it") : d > 1 ? qsTr("%1 chats' devices on it").arg(d) : ""].filter(x => x).join(" · ")
        }
        case "preparing": {
            const p = it.progress || {}
            const t = p.text || qsTr("setting up")
            return p.unit === "bytes" && Number(p.total || 0) > 0 ? qsTr("%1 · %2").arg(t).arg(Res.bytesOf(p.done || 0, p.total)) : t
        }
        case "failed": return it.reason ? qsTr("couldn't be set up: %1").arg(it.reason) : qsTr("couldn't be set up")
        }
        return ticked.indexOf(api) >= 0 ? qsTr("not set up yet") : qsTr("not set up")
    }

    // ---- the server's limits for each browser (switchboard-core: client-contract.md, GET/PUT /settings/resources) ----
    component NumberRow: RowLayout {
        id: nrow
        property string label: ""
        property string unit: ""
        property string hint: ""
        property string key: ""
        property int min: 0
        property int max: 0
        property alias field: nfield
        Layout.fillWidth: true
        Layout.leftMargin: 16
        Layout.rightMargin: 16
        Layout.topMargin: 10
        spacing: 8
        Text {
            Layout.preferredWidth: 170
            textFormat: Text.PlainText
            text: nrow.label
            color: Ui.strong
            font.pixelSize: Ui.fontSmall + 1
        }
        Field {
            id: nfield
            objectName: "browserSetting:" + nrow.key
            Layout.preferredWidth: 56
            horizontalAlignment: TextInput.AlignHCenter
            text: pane.settings && pane.settings[nrow.key] !== undefined ? String(pane.settings[nrow.key]) : ""
            enabled: !pane.savingBrowser && !!pane.settings && pane.settings[nrow.key] !== undefined
            validator: IntValidator { bottom: nrow.min; top: nrow.max }
            onEditingFinished: pane.setBrowserNumber(nrow.key, nfield, nrow.min, nrow.max)
            Accessible.name: nrow.label
        }
        Text {
            textFormat: Text.PlainText
            text: nrow.unit
            color: Ui.strong
            font.pixelSize: Ui.fontSmall + 1
        }
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: nrow.hint
            color: Ui.secondary
            font.pixelSize: Ui.fontSmall
        }
    }
    Text {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("Set up what agents run beside their chats, before they need it. Nothing here turns anything on for a project, and nothing is downloaded or built until you set it up or an agent first uses it.")
        color: Ui.secondary
        font.pixelSize: Ui.fontSmall + 1
    }

    SettingsSection {
        objectName: "browserSetup"
        visible: pane.browser !== null
        title: qsTr("Browser")
        description: pane.browserTotal > 0 ? (pane.browserHolding === 1 ? qsTr("%1 on 1 machine").arg(Res.bytes(pane.browserTotal)) : qsTr("%1 on %2 machines").arg(Res.bytes(pane.browserTotal)).arg(pane.browserHolding)) : ""
        actions: PrimaryButton {
            objectName: "browserSetupAll"
            text: qsTr("Set up")
            icon: "download"
            implicitHeight: 30
            busy: pane.settingUpBrowser === "*" || pane.browserBusy
            // (only while a machine that can run one has nothing built, or a failed build)
            enabled: pane.settingUpBrowser === "" && pane.browserLines.some(l => l.state === "missing" || l.state === "failed")
            onClicked: pane.setUpBrowser("")
        }
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Browser for agents")
                description: qsTr("Every project's default, until it sets its own: agents get a sandboxed Chrome of their own beside their chat to open and test web pages, and you can watch it. Off stops the browsers of the projects that follow it.")
                controlWidth: 60
                MiniSwitch {
                    objectName: "browserOn"
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    checked: pane.settings && pane.settings.browser_on !== undefined ? !!pane.settings.browser_on : !!(pane.browser && pane.browser.on)
                    enabled: !pane.savingBrowser && pane.setup !== null
                    label: qsTr("Browser for agents")
                    onToggled: (on) => pane.setBrowserOn(on)
                }
            }
            RowLayout {
                objectName: "browserChrome"
                visible: !!(pane.browser && pane.browser.chrome)
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.bottomMargin: 12
                spacing: 8
                Icon { name: "app-window"; size: 14; color: Ui.muted }
                Text {
                    objectName: "browserChromeText"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: qsTr("Chrome %1 · pinned with this server").arg(pane.browser ? (pane.browser.chrome || "") : "")
                    color: Ui.text
                    font.pixelSize: Ui.fontSmall + 1
                }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
            NumberRow { key: "browser_memory_gb"; label: qsTr("Memory per browser"); unit: qsTr("GB"); min: 1; max: 8; hint: qsTr("Past it Chrome ends; the agent starts it again.") }
            NumberRow { key: "browser_disk_gb"; label: qsTr("Disk per browser"); unit: qsTr("GB"); min: 1; max: 20; hint: qsTr("Its profile and downloads. Past this it stops until they are freed.") }
            NumberRow {
                key: "browser_idle_quiet_min"; label: qsTr("Stop when unused for"); unit: qsTr("minutes"); min: 0; max: 20; Layout.bottomMargin: 12
                hint: qsTr("While its chat isn't working. 0: only after 20 minutes without use.")
            }
            Text {
                visible: pane.setup === null
                Layout.margins: 16
                textFormat: Text.PlainText
                text: pane.err !== "" ? pane.err : qsTr("Reading…")
                color: pane.err !== "" ? Ui.bad : Ui.secondary
                font.pixelSize: Ui.fontSmall + 1
            }
            // ---- each machine: its root (Chrome included), or why it can't run one ----
            Repeater {
                model: KeyedModel { key: "id"; rows: pane.browserLines }
                delegate: ColumnLayout {
                    id: brow
                    objectName: "browserMachine"
                    required property var modelData
                    readonly property var l: modelData
                    readonly property var m: l.m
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
                            icon: brow.m.machine_id === "local" ? "server" : "monitor"
                            size: 30
                            tint: brow.l.state === "ready" ? Ui.ok : brow.l.state === "cant" || brow.l.state === "failed" ? Ui.warn : Ui.muted
                            status: brow.m.online ? Ui.ok : Ui.bad
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                Text {
                                    textFormat: Text.PlainText
                                    text: brow.m.machine_id === "local" && !brow.m.machine ? qsTr("this server") : (brow.m.machine || brow.m.machine_id)
                                    color: Ui.strong
                                    font.pixelSize: Ui.fontBody
                                    font.weight: Font.Medium
                                }
                                Text {
                                    objectName: "browserMachineState"
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignRight
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    ToolTip.visible: truncated && browTip.hovered
                                    ToolTip.text: text
                                    HoverHandler { id: browTip }
                                    text: pane.browserStateLine(brow.l)
                                    color: brow.l.state === "cant" || brow.l.state === "failed" ? Ui.bad : brow.l.state === "ready" ? Ui.text : Ui.secondary
                                    font.pixelSize: Ui.fontSmall + 1
                                }
                            }
                            ProgressLine {
                                visible: brow.l.state === "preparing"
                                Layout.fillWidth: true
                                share: { const p = (brow.l.root || {}).progress || {}; return Number(p.total || 0) > 0 ? Math.min(1, Number(p.done || 0) / Number(p.total)) : -1 }
                            }
                            Text { // what Set up does there, said before it is clicked
                                objectName: "browserApparmorNote"
                                visible: brow.l.state === "cant" && brow.l.cap.fix === "apparmor"
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                text: Res.apparmorNote
                                color: Ui.text
                                font.pixelSize: Ui.fontSmall + 1
                            }
                            FixHelp { // the how-to's "What a machine needs" (an administrator's commands, then Check again)
                                folded: true
                                visible: brow.l.state === "cant" && brow.l.cap.fix !== "apparmor" && (command !== "" || docs !== "")
                                Layout.fillWidth: true
                                cap: ({ tier: "none", command: brow.l.cap.command || "", docs: brow.l.cap.docs || Res.browserDocs })
                            }
                            // ---- its root, and how many at once ----
                            RowLayout {
                                objectName: "browserRoot"
                                visible: !!brow.l.root && brow.l.state !== "cant"
                                Layout.fillWidth: true
                                Layout.topMargin: 2
                                spacing: 10
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: Res.sharedName("browser-root") + (brow.l.root && brow.l.root.used_by > 0 ? qsTr(" · %1 running").arg(brow.l.root.used_by) : "")
                                    color: Ui.text
                                    font.pixelSize: Ui.fontSmall + 1
                                    elide: Text.ElideRight
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    text: brow.l.root ? Res.bytes(brow.l.root.disk || 0) : ""
                                    color: Ui.secondary
                                    font.pixelSize: Ui.fontSmall
                                    font.family: Ui.mono
                                }
                                ConfirmButton {
                                    objectName: "browserRemoveRoot"
                                    visible: !!brow.l.root && brow.l.root.state === "ready"
                                    implicitHeight: 26
                                    text: qsTr("Remove")
                                    icon: armed ? "" : "trash-2"
                                    confirmText: qsTr("Remove? Built again on next use (minutes)")
                                    readonly property bool removing: !!pane.removing[brow.m.machine_id + "/browser-root"]
                                    busy: removing
                                    enabled: !removing && !(brow.l.root && brow.l.root.used_by > 0)
                                    ToolTip.visible: hovered && !enabled && !removing
                                    ToolTip.delay: 300
                                    ToolTip.text: qsTr("A browser runs from it: stop it first.")
                                    onConfirmed: pane.removeItem(brow.m, { id: "browser-root" })
                                }
                            }
                            RowLayout {
                                objectName: "browserLimitRow"
                                visible: brow.l.cap.tier === "browser"
                                Layout.fillWidth: true
                                spacing: 8
                                Text {
                                    textFormat: Text.PlainText
                                    text: qsTr("Browsers at once")
                                    color: Ui.text
                                    font.pixelSize: Ui.fontSmall + 1
                                }
                                Field {
                                    id: limitField
                                    objectName: "browserLimit"
                                    Layout.preferredWidth: 56
                                    horizontalAlignment: TextInput.AlignHCenter
                                    text: String(brow.l.cap.limit || 0)
                                    enabled: !pane.limiting[brow.m.machine_id] && !!brow.m.online
                                    validator: IntValidator { bottom: 0; top: 64 }
                                    onEditingFinished: pane.setBrowserLimit(brow.m, limitField)
                                    Accessible.name: qsTr("Browsers at once on %1").arg(brow.m.machine || brow.m.machine_id)
                                }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    text: qsTr("0: no limit. An agent asking for one more is told which chats hold them.")
                                    color: Ui.secondary
                                    font.pixelSize: Ui.fontSmall
                                }
                            }
                        }
                        PrimaryButton { // a machine's own: set it up, set it up with its AppArmor profile, try again, check again
                            objectName: "browserMachineAct"
                            Layout.alignment: Qt.AlignTop
                            readonly property string what: !brow.m.online ? ""
                                                         : brow.l.state === "missing" ? "setup"
                                                         : brow.l.state === "failed" ? "again"
                                                         : brow.l.state === "cant" ? (brow.l.cap.fix === "apparmor" ? "apparmor" : "check") : ""
                            visible: what !== ""
                            implicitHeight: 28
                            quiet: true
                            icon: what === "setup" ? "download" : what === "apparmor" ? "shield-check" : "refresh-cw"
                            text: what === "setup" || what === "apparmor" ? qsTr("Set up") : what === "again" ? qsTr("Try again") : qsTr("Check again")
                            busy: pane.settingUpBrowser === brow.m.machine_id
                            enabled: pane.settingUpBrowser === ""
                            onClicked: what === "setup" ? pane.setUpBrowser(brow.m.machine_id) : pane.checkBrowser(brow.m)
                        }
                    }
                }
            }
        }
    }

    SettingsSection {
        objectName: "androidSetup"
        visible: pane.android !== null
        title: qsTr("Android devices")
        description: pane.androidTotal > 0 ? (pane.androidHolding === 1 ? qsTr("%1 on 1 machine").arg(Res.bytes(pane.androidTotal)) : qsTr("%1 on %2 machines").arg(Res.bytes(pane.androidTotal)).arg(pane.androidHolding)) : ""
        actions: PrimaryButton {
            objectName: "androidSetupAll"
            text: qsTr("Set up")
            icon: "download"
            implicitHeight: 30
            busy: pane.settingUpAndroid === "*" || pane.androidBusy
            // (as Docker's: only with something to do: the licence, a changed tick, or a version a machine lacks)
            enabled: pane.settingUpAndroid === "" && pane.ticked.length > 0 && pane.androidToSetUp
            ToolTip.visible: hovered && !pane.licenseAccepted
            ToolTip.delay: 300
            ToolTip.text: qsTr("Setting up accepts the licence above.")
            onClicked: pane.setUpAndroid("")
        }
        SettingsCard {
            padding: 0
            spacing: 0
            // ---- the licence: shown with Set up, which accepts it ----
            ColumnLayout {
                objectName: "androidLicense"
                Layout.fillWidth: true
                Layout.margins: 16
                spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: pane.licenseAccepted ? "circle-check" : "file-text"; size: 15; color: pane.licenseAccepted ? Ui.ok : Ui.muted }
                    Text {
                        objectName: "androidLicenseText"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: pane.android && pane.android.license ? (pane.android.license.text || "") : ""
                        color: Ui.text
                        font.pixelSize: Ui.fontSmall + 1
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 25
                    spacing: 12
                    PrimaryButton {
                        objectName: "androidLicenseLink"
                        visible: !!(pane.android && pane.android.license && pane.android.license.url)
                        quiet: true
                        flat: true
                        implicitHeight: 26
                        icon: "book-open"
                        trailingIcon: "external-link"
                        text: qsTr("Read the licence")
                        onClicked: backend.openLink(pane.android.license.url)
                    }
                    Text {
                        objectName: "androidLicenseState"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: pane.licenseAccepted ? qsTr("Accepted for this server.") : qsTr("Set up accepts it for this server.")
                        color: Ui.secondary
                        font.pixelSize: Ui.fontSmall
                    }
                }
            }
            // ---- the versions kept ready ----
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: 16
                spacing: 6
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Keep ready")
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.Medium
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 18
                    Repeater {
                        model: pane.versions
                        RowLayout {
                            id: vrow
                            objectName: "androidKeepRow"
                            required property var modelData
                            readonly property bool on: pane.ticked.indexOf(modelData.api) >= 0
                            spacing: 8
                            HoverHandler { cursorShape: pane.keepingAndroid ? Qt.ArrowCursor : Qt.PointingHandCursor }
                            TapHandler { id: tick; enabled: !pane.keepingAndroid; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: pane.setTicked(vrow.modelData.api, !vrow.on) }
                            Rectangle { // the tick (the app's own, as in OpenRouterModels)
                                objectName: "androidKeep"
                                readonly property bool checked: vrow.on
                                KeyPress { inset: false; enabled: !pane.keepingAndroid; onPressed: pane.setTicked(vrow.modelData.api, !vrow.on) }
                                Layout.alignment: Qt.AlignVCenter
                                implicitWidth: 18; implicitHeight: 18; radius: 5
                                color: vrow.on ? Ui.accent : "transparent"
                                border.color: vrow.on ? Ui.accent : Ui.lineBase
                                border.width: 1.5
                                opacity: pane.keepingAndroid ? 0.55 : 1
                                scale: tick.pressed ? 0.88 : 1
                                Behavior on color { ColorAnimation { duration: Ui.fast } }
                                Behavior on scale { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutBack } }
                                CheckMark { anchors.centerIn: parent; tint: Ui.accentText; shown: vrow.on }
                                Accessible.role: Accessible.CheckBox
                                Accessible.name: Res.versionName(vrow.modelData.api, vrow.modelData.name)
                                Accessible.checkable: true
                                Accessible.checked: vrow.on
                                Accessible.onToggleAction: if (!pane.keepingAndroid) pane.setTicked(vrow.modelData.api, !vrow.on)
                                Accessible.onPressAction: if (!pane.keepingAndroid) pane.setTicked(vrow.modelData.api, !vrow.on)
                            }
                            Text {
                                objectName: "androidKeepText"
                                textFormat: Text.PlainText
                                text: Res.versionName(vrow.modelData.api, vrow.modelData.name) + (vrow.modelData.default ? qsTr(", the default") : "")
                                color: Ui.strong
                                font.pixelSize: Ui.fontSmall + 1
                            }
                            Text {
                                objectName: "androidKeepSize"
                                textFormat: Text.PlainText
                                text: qsTr("%1 download").arg(Res.bytes(vrow.modelData.download || 0))
                                color: Ui.secondary
                                font.pixelSize: Ui.fontSmall
                                font.family: Ui.mono
                            }
                        }
                    }
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("Each machine that can run devices downloads the emulator once (about 350 MB) and each version kept ready, then boots a fresh device of it once (about a minute and a half). New machines set these up when they join.")
                    color: Ui.secondary
                    font.pixelSize: Ui.fontSmall
                }
            }
            // ---- when an idle device stops (switchboard-core: docs/site/reference/settings.md) ----
            Rectangle { visible: pane.hasQuiet; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
            RowLayout {
                objectName: "androidQuietRow"
                visible: pane.hasQuiet
                Layout.fillWidth: true
                Layout.margins: 16
                spacing: 8
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Stop an idle device after")
                    color: Ui.strong
                    font.pixelSize: Ui.fontSmall + 1
                }
                Field {
                    id: quietField
                    objectName: "androidQuiet"
                    Layout.preferredWidth: 56
                    horizontalAlignment: TextInput.AlignHCenter
                    text: pane.hasQuiet ? String(pane.settings.android_idle_quiet_min) : ""
                    enabled: !pane.savingQuiet
                    validator: IntValidator { bottom: 0; top: 120 }
                    onEditingFinished: pane.setQuiet(text)
                    Accessible.name: qsTr("Minutes before an idle device stops (0: off)")
                    ToolTip.visible: hovered
                    ToolTip.delay: 500
                    ToolTip.text: qsTr("0 turns it off: a device then stops only after 20 minutes without adb use.")
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("minutes (while its chat isn't working)")
                    color: Ui.strong
                    font.pixelSize: Ui.fontSmall + 1
                }
            }
            Text {
                visible: pane.setup === null
                Layout.margins: 16
                textFormat: Text.PlainText
                text: pane.err !== "" ? pane.err : qsTr("Reading…")
                color: pane.err !== "" ? Ui.bad : Ui.secondary
                font.pixelSize: Ui.fontSmall + 1
            }
            // ---- each machine: its versions ----
            Repeater {
                model: KeyedModel { key: "id"; rows: pane.androidLines } // (keyed, as Docker's: a line updates in place, an armed Remove stays armed)
                delegate: ColumnLayout {
                    id: arow
                    objectName: "androidMachine"
                    required property var modelData
                    readonly property var l: modelData
                    readonly property var m: l.m
                    readonly property var emulator: l.items.find(x => x.kind === "android-emulator" && x.state !== "removed") || null
                    // the versions shown: those it holds or works on, and the kept ones
                    readonly property var shown: pane.versions.filter(v => arow.l.versions[v.api] !== "missing" || pane.ticked.indexOf(v.api) >= 0)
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
                            icon: arow.m.machine_id === "local" ? "server" : "monitor"
                            size: 30
                            tint: arow.l.state === "ready" ? Ui.ok : Ui.muted
                            status: arow.m.online ? Ui.ok : Ui.bad
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                Text {
                                    textFormat: Text.PlainText
                                    text: arow.m.machine_id === "local" && !arow.m.machine ? qsTr("this server") : (arow.m.machine || arow.m.machine_id)
                                    color: Ui.strong
                                    font.pixelSize: Ui.fontBody
                                    font.weight: Font.Medium
                                }
                                Text {
                                    objectName: "androidMachineState"
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignRight
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    ToolTip.visible: truncated && arowTip.hovered
                                    ToolTip.text: text
                                    HoverHandler { id: arowTip }
                                    text: pane.androidStateLine(arow.l)
                                    color: arow.l.state === "cant" || arow.l.state === "failed" ? Ui.bad : arow.l.state === "ready" ? Ui.text : Ui.secondary
                                    font.pixelSize: Ui.fontSmall + 1
                                }
                            }
                            FixHelp { // the host packages it lacks, to install there, then Check again
                                folded: true
                                visible: arow.l.state === "cant" && (command !== "" || docs !== "")
                                Layout.fillWidth: true
                                cap: ({ tier: arow.l.cap.tier, command: arow.l.cap.command || Res.androidPackagesCommand(arow.l.cap), docs: arow.l.cap.docs || Res.androidDocs })
                            }
                            // ---- the emulator, then each version ----
                            RowLayout {
                                objectName: "androidEmulator"
                                visible: !!arow.emulator && arow.l.state !== "cant"
                                Layout.fillWidth: true
                                Layout.topMargin: 2
                                spacing: 10
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: Res.sharedName("android-emulator") + (arow.emulator && arow.emulator.used_by > 0 ? qsTr(" · %1 running").arg(arow.emulator.used_by) : "")
                                    color: Ui.text
                                    font.pixelSize: Ui.fontSmall + 1
                                    elide: Text.ElideRight
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    text: arow.emulator ? Res.bytes(arow.emulator.disk || 0) : ""
                                    color: Ui.secondary
                                    font.pixelSize: Ui.fontSmall
                                    font.family: Ui.mono
                                }
                                ConfirmButton {
                                    objectName: "androidRemoveEmulator"
                                    visible: !!arow.emulator && arow.emulator.state === "ready"
                                    implicitHeight: 26
                                    text: qsTr("Remove")
                                    icon: armed ? "" : "trash-2"
                                    confirmText: Res.sharedRemoveConfirm({ kind: "android-emulator" })
                                    readonly property bool removing: !!pane.removing[arow.m.machine_id + "/android-emulator"]
                                    busy: removing
                                    enabled: !removing && !(arow.emulator && arow.emulator.used_by > 0)
                                    ToolTip.visible: hovered && !enabled
                                    ToolTip.delay: 300
                                    ToolTip.text: qsTr("A device runs: stop it first.")
                                    onConfirmed: pane.removeItem(arow.m, { id: "android-emulator" })
                                }
                            }
                            Repeater {
                                model: KeyedModel { key: "api"; rows: arow.l.state === "cant" ? [] : arow.shown }
                                ColumnLayout {
                                    id: verRow
                                    objectName: "androidVersion"
                                    required property var modelData
                                    readonly property int api: modelData.api
                                    readonly property string st: arow.l.versions[api] || "missing"
                                    readonly property var it: arow.l.items.find(x => x.kind === "android-system" && Number(x.api) === verRow.api) || ({})
                                    Layout.fillWidth: true
                                    spacing: 3
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 10
                                        Text {
                                            objectName: "androidVersionName"
                                            Layout.preferredWidth: 150
                                            textFormat: Text.PlainText
                                            text: Res.versionName(verRow.api, verRow.modelData.name)
                                            color: Ui.text
                                            font.pixelSize: Ui.fontSmall + 1
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            objectName: "androidVersionLine"
                                            Layout.fillWidth: true
                                            textFormat: Text.PlainText
                                            wrapMode: Text.Wrap
                                            maximumLineCount: 3
                                            elide: Text.ElideRight
                                            text: (backend.resourceShared, pane.versionLine(arow.l, verRow.api))
                                            color: verRow.st === "failed" ? Ui.bad : verRow.st === "ready" ? Ui.text : Ui.secondary
                                            font.pixelSize: Ui.fontSmall
                                        }
                                        ConfirmButton {
                                            objectName: "androidRemove"
                                            visible: verRow.st === "ready" || (verRow.st === "missing" && Number(verRow.it.disk || 0) > 0)
                                            implicitHeight: 26
                                            text: qsTr("Remove")
                                            icon: armed ? "" : "trash-2"
                                            confirmText: Res.sharedRemoveConfirm({ kind: "android-system", disk: verRow.it.disk, disks: verRow.it.disks })
                                            readonly property bool removing: !!pane.removing[arow.m.machine_id + "/android-" + verRow.api]
                                            busy: removing
                                            enabled: !removing && !(verRow.it.used_by > 0)
                                            ToolTip.visible: hovered && !enabled
                                            ToolTip.delay: 300
                                            ToolTip.text: qsTr("A device of it runs: stop it first.")
                                            onConfirmed: pane.removeItem(arow.m, { id: "android-" + verRow.api })
                                        }
                                        PrimaryButton {
                                            objectName: "androidVersionAgain"
                                            visible: verRow.st === "failed" && arow.m.online && pane.licenseAccepted
                                            implicitHeight: 26
                                            quiet: true
                                            icon: "refresh-cw"
                                            text: qsTr("Try again")
                                            busy: pane.settingUpAndroid === arow.m.machine_id + "/" + verRow.api
                                            enabled: pane.settingUpAndroid === ""
                                            onClicked: pane.setUpAndroid(arow.m.machine_id, [verRow.api])
                                        }
                                    }
                                    ProgressLine {
                                        visible: verRow.st === "preparing"
                                        Layout.fillWidth: true
                                        share: { const p = verRow.it.progress || {}; return p.unit === "bytes" && Number(p.total || 0) > 0 ? Number(p.done || 0) / Number(p.total) : -1 }
                                    }
                                }
                            }
                        }
                        PrimaryButton { // a machine's own: set it up, or check it again
                            objectName: "androidMachineAct"
                            Layout.alignment: Qt.AlignTop
                            readonly property string what: !arow.m.online ? ""
                                                         : arow.l.state === "cant" && arow.l.cap.tier === "none" ? "check"
                                                         : arow.l.state === "missing" && pane.ticked.length > 0 && pane.licenseAccepted ? "setup" : ""
                            visible: what !== ""
                            implicitHeight: 28
                            quiet: true
                            icon: what === "setup" ? "download" : "refresh-cw"
                            text: what === "setup" ? qsTr("Set up") : qsTr("Check again")
                            busy: pane.checkingAndroid === arow.m.machine_id || (what === "setup" && pane.settingUpAndroid === arow.m.machine_id)
                            enabled: pane.checkingAndroid === "" && pane.settingUpAndroid === ""
                            onClicked: what === "setup" ? pane.setUpAndroid(arow.m.machine_id) : pane.checkAndroid(arow.m)
                        }
                    }
                }
            }
        }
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
                color: pane.err !== "" ? Ui.bad : Ui.secondary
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
                    readonly property var cap: Res.kindCap(m.capability, "docker") // (a setup line: flat or by kind)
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
                                    ToolTip.visible: truncated && mrowTip.hovered
                                    ToolTip.text: text
                                    HoverHandler { id: mrowTip }
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignRight
                                    textFormat: Text.PlainText
                                    text: pane.stateLine(mrow.l)
                                    color: mrow.l.state === "failed" || (mrow.l.state === "cant" && mrow.cap.tier !== "compose") ? Ui.bad
                                         : mrow.l.state === "ready" ? Ui.text : Ui.secondary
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
                                folded: true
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
                                        color: irow.it.state === "failed" ? Ui.bad : Ui.secondary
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
