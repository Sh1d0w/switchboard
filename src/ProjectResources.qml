import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// Project settings → Docker & devices (switchboard-core: docs/site/reference/client-contract.md,
// "Chat resources", "Android devices", "Agents' browser"): what the project's agents may run
// beside their chats (the Docker for agents switch, Android devices with their version and
// shape, and the browser with its shape and WebGL, applied at once), how ready each of its
// machines is (Prepare now), and what runs or is kept now, with
// totals and Stop all. The resources are the app's live store; the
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
    property bool stoppingAll: false // Stop all's request on its way
    property double now: Date.now()
    spacing: 28

    readonly property bool dockerOn: (backend.project.docker || "") !== "off" // ("on" or "off"; "" from an older server: on)
    readonly property bool dockerDefault: dockerOn && !!backend.project.docker_default // never set: on by default
    readonly property bool dockerSet: backend.project.docker_default === false        // set here, on or off (an older server: neither)
    // Android devices (a server that has them: a machine says whether it can run them)
    readonly property bool androidSupported: (backend.machines, backend.machines.some(m => !!(m.capability && m.capability.android)))
    readonly property bool androidOn: backend.project.android === "on"
    property var android: null    // GET /resources/setup's android: versions, profiles, the licence
    property bool preparingAndroid: false
    readonly property var versions: android ? (android.versions || []) : []
    readonly property var profiles: android ? (android.profiles || []) : []
    readonly property int defaultApi: { const d = versions.find(v => v.default); return d ? d.api : 0 }
    readonly property int androidApi: Number(backend.project.android_api || 0) || defaultApi // (0: the server's default)
    readonly property string androidProfile: backend.project.android_profile || "phone"
    readonly property bool licenseAccepted: !!android && !!android.license_accepted
    // the browser (a server that has it: a machine says whether it can run one)
    readonly property bool browserSupported: (backend.machines, backend.machines.some(m => !!(m.capability && m.capability.browser)))
    readonly property bool browserOn: backend.project.browser === "on"
    readonly property bool browserSet: backend.project.browser_default === false // set here, on or off
    property var browserSetup: null // GET /resources/setup's browser: the server's default (on), Chrome, the shapes
    property bool preparingBrowser: false
    readonly property bool serverBrowserOn: !browserSetup || browserSetup.on !== false // (the server's Browser for agents; on by default)
    readonly property var shapes: browserSetup && (browserSetup.shapes || []).length > 0 ? browserSetup.shapes
                                  : [{ id: "desktop", width: 1280, height: 800 }, { id: "laptop", width: 1440, height: 900 }, { id: "tablet", width: 820, height: 1180 }]
    readonly property string browserShape: backend.project.browser_shape || (shapes[0] ? shapes[0].id : "desktop")
    // the browser's root on a machine, live from resource_shared (the read's word until one comes)
    function browserRootOf(machineId) { return backend.resourceShared.find(s => s.machine_id === machineId && s.kind === "browser-root" && s.state !== "removed") || null }
    function browserReadiness(m) {
        const it = browserRootOf(m.machine_id)
        let st = (m.prepared || {}).browser || ""
        if (it) st = it.state === "ready" || it.state === "preparing" || it.state === "failed" ? it.state : "missing"
        return { state: st, item: it }
    }
    readonly property var browserMachines: (backend.resourceShared, machinesRead.filter(m => Res.capOf(m.capability, "browser").tier === "browser"))
    readonly property int browserReady: (backend.resourceShared, browserMachines.filter(m => browserReadiness(m).state === "ready").length)
    readonly property bool anyBrowserToPrepare: (backend.resourceShared, browserMachines.some(m => m.online && ["ready", "preparing"].indexOf(browserReadiness(m).state) < 0))
    readonly property bool anyBrowserPreparing: (backend.resourceShared, machinesRead.some(m => browserReadiness(m).state === "preparing"))
    // the project's version on a machine, live from resource_shared (the read's word until one comes)
    function androidItemOf(machineId) {
        return backend.resourceShared.find(s => s.machine_id === machineId && s.kind === "android-system" && Number(s.api) === sec.androidApi) || null
    }
    function androidReadiness(m) {
        const it = androidItemOf(m.machine_id)
        let st = (m.prepared || {}).android || ""
        if (it) st = it.state === "preparing" || it.state === "failed" ? it.state
                   : it.state === "ready" ? ((it.profiles || []).indexOf(sec.androidProfile) >= 0 ? "ready" : "missing") : "missing"
        return { state: st, item: it }
    }
    readonly property bool anyAndroidToPrepare: (backend.resourceShared, machinesRead.some(m => m.online && Res.androidCap(m.capability).tier === "device"
                                                                                             && ["ready", "preparing"].indexOf(androidReadiness(m).state) < 0))
    readonly property bool anyAndroidPreparing: (backend.resourceShared, machinesRead.some(m => androidReadiness(m).state === "preparing"))
    readonly property var machinesRead: detail ? (detail.machines || []) : []
    readonly property var rows: (backend.resources, backend.threads, backend.projectResources(pid).sort(Res.byWorst))
    readonly property var live: rows.filter(r => Res.live(r) && !r.stale) // (what Stop all counts: not a machine's that stopped reporting)
    // the machine's VM image (its readiness, live from resource_shared; the read's word until one comes)
    function imageOf(machineId) { return backend.resourceShared.find(s => s.machine_id === machineId && s.kind === "docker-image") || null }
    function readiness(m) {
        const img = imageOf(m.machine_id)
        const st = img ? (img.state === "ready" || img.state === "preparing" || img.state === "failed" ? img.state : "missing") : ((m.prepared || {}).docker || "")
        return { state: st, image: img }
    }
    readonly property bool anyPreparing: (backend.resourceShared, machinesRead.some(m => readiness(m).state === "preparing"))
    // (an online machine that could run it and isn't ready: else Prepare now has nothing to do)
    readonly property bool anyToPrepare: (backend.resourceShared, machinesRead.some(m => m.online && ["none", "compose"].indexOf(Res.dockerCap(m.capability).tier) < 0
                                                                                      && readiness(m).state !== "ready"))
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

    property int androidAsked: 0 // the last read asked: an older one's answer is dropped (it would bring the licence line back)
    function loadAndroid() {
        if (!androidSupported && !browserSupported) return
        const asked = ++androidAsked
        backend.request("GET", "/resources/setup", null, (e, r) => {
            if (e || !r || asked !== sec.androidAsked) return
            if (r.browser) sec.browserSetup = r.browser
            if (!r.android) return
            sec.android = r.android
            const names = {}
            for (const v of (r.android.versions || [])) names[v.api] = v.name
            Res.versionNames = names
        })
    }
    function load() {
        if (pid === "" || !backend.resourcesSupported) return
        loadAndroid()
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

    // on (true), off (false), or the default again ("")
    function setDocker(on) {
        switching = true
        backend.requestConfirmed("PATCH", "/projects/" + pid, { docker: on === "" ? "" : on ? "on" : "off" }, qsTr("Change this project's Docker"), (e) => {
            sec.switching = false
            if (e === "cancelled") return // (given up: nothing changed)
            if (e) backend.toast(e)
            backend.reloadProject()
            again.restart()
        })
    }
    function setAndroid(body) {
        if (switching) return // (its answer first)
        switching = true
        backend.requestConfirmed("PATCH", "/projects/" + pid, body, qsTr("Change this project's Android setup"), (e) => {
            sec.switching = false
            if (e === "cancelled") return // (given up: nothing changed)
            if (e) backend.toast(e)
            backend.reloadProject()
            again.restart()
        })
    }
    function prepareAndroid() {
        if (preparingAndroid) return
        preparingAndroid = true
        backend.request("POST", "/projects/" + pid + "/resources/android/prepare", {}, (e, r) => {
            sec.preparingAndroid = false
            if (e) backend.toast(e)
            else if (!r || !r.machines || r.machines.length === 0) backend.toast(qsTr("No machine to prepare: they're ready, offline or can't run Android devices"))
            again.restart()
        })
    }
    // on (true), off (false), or the default again (""); its shape and WebGL
    function setBrowser(body) {
        if (switching) return // (its answer first)
        switching = true
        backend.requestConfirmed("PATCH", "/projects/" + pid, body, qsTr("Change this project's browser setup"), (e) => {
            sec.switching = false
            if (e === "cancelled") return // (given up: nothing changed)
            if (e) backend.toast(e)
            backend.reloadProject()
            again.restart()
        })
    }
    // Prepare now (or Try again on one machine): the browser's root on the project's machines that can run it
    property var retryingBrowser: ({}) // machine id -> its Try again is on its way
    function prepareBrowser(machineId) {
        if (machineId ? retryingBrowser[machineId] : preparingBrowser) return
        if (machineId) { const on = Object.assign({}, retryingBrowser); on[machineId] = true; retryingBrowser = on }
        else preparingBrowser = true
        backend.request("POST", "/projects/" + pid + "/resources/browser/prepare", machineId ? { machines: [machineId] } : {}, (e, r) => {
            if (machineId) { const off = Object.assign({}, sec.retryingBrowser); delete off[machineId]; sec.retryingBrowser = off }
            else sec.preparingBrowser = false
            if (e) backend.toast(e)
            else if (!machineId && (!r || !r.machines || r.machines.length === 0)) backend.toast(qsTr("No machine to prepare: they're ready, offline or can't run a browser"))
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
    // Try again on a machine whose device version failed: the project's version and shape there
    // (a machine's own Set up again only sets up the versions Settings keeps ready)
    property var retryingAndroid: ({}) // machine id -> its Try again is on its way
    function retryAndroid(m) {
        const id = m.machine_id
        if (retryingAndroid[id]) return
        const on = Object.assign({}, retryingAndroid); on[id] = true; retryingAndroid = on
        backend.request("POST", "/projects/" + pid + "/resources/android/prepare", { machines: [id] }, (e) => {
            const off = Object.assign({}, sec.retryingAndroid); delete off[id]; sec.retryingAndroid = off
            if (e) backend.toast(e)
            again.restart()
        })
    }
    function machineAct(m, ok, kind) {
        backend.request("POST", "/machines/" + encodeURIComponent(m.machine_id) + "/resources/setup", { kind: kind || "docker" }, (e) => {
            if (e) backend.toast(e)
            else if (ok) backend.toast(ok)
            again.restart()
        })
    }

    // ---- what agents may run ----
    SettingsSection {
        title: qsTr("What agents may run")
        hint: qsTr("Applies at once. Off: the project's agents lose it at their next turn and what runs stops; their disks are kept until their chats are done.")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Docker for agents")
                description: qsTr("Agents run containers and compose stacks in a small VM of their own. Started on first use, stopped with the chat.")
                             + (sec.dockerDefault ? "\n" + qsTr("On (default).") : "")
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
            PrimaryButton { // set on this project: back to the default (on, and whatever the default is later)
                objectName: "projectDockerDefault"
                visible: sec.dockerSet
                Layout.leftMargin: 16
                Layout.bottomMargin: 12
                quiet: true
                implicitHeight: 26
                icon: "rotate-ccw"
                text: qsTr("Use the default (on)")
                enabled: !sec.switching
                onClicked: sec.setDocker("")
            }
            SettingRow {
                objectName: "projectAndroidRow"
                visible: sec.androidSupported
                divider: true
                title: qsTr("Android devices")
                description: qsTr("Agents start an Android emulator beside their chat to install, test, screenshot and record the app. You can watch its screen. Off by default.")
                controlWidth: 60
                MiniSwitch {
                    objectName: "projectAndroidSwitch"
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    checked: sec.androidOn
                    enabled: !sec.switching
                    label: qsTr("Android devices")
                    onToggled: (on) => sec.setAndroid({ android: on ? "on" : "" })
                }
                below: ColumnLayout {
                    visible: sec.androidOn
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.bottomMargin: 14
                    spacing: 10
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            FieldLabel { text: qsTr("Android version"); topPadding: 0 }
                            Select {
                                id: versionSel
                                objectName: "projectAndroidVersion"
                                Layout.fillWidth: true
                                enabled: !sec.switching && sec.versions.length > 0
                                model: sec.versions.map(v => v.default ? qsTr("%1 (default)").arg(Res.versionName(v.api, v.name)) : Res.versionName(v.api, v.name))
                                currentIndex: Math.max(0, sec.versions.findIndex(v => v.api === sec.androidApi))
                                onActivated: (i) => { const v = sec.versions[i]; if (v && v.api !== sec.androidApi) sec.setAndroid({ android_api: v.default ? 0 : v.api }) }
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            FieldLabel { text: qsTr("Device"); topPadding: 0 }
                            Select {
                                id: shapeSel
                                objectName: "projectAndroidShape"
                                Layout.fillWidth: true
                                enabled: !sec.switching && sec.profiles.length > 0
                                model: sec.profiles.map(p => qsTr("%1 · %2×%3").arg(Res.profileName(p.id)).arg(p.width).arg(p.height))
                                currentIndex: Math.max(0, sec.profiles.findIndex(p => p.id === sec.androidProfile))
                                onActivated: (i) => { const p = sec.profiles[i]; if (p && p.id !== sec.androidProfile) sec.setAndroid({ android_profile: p.id }) }
                            }
                        }
                    }
                    // nothing of Android downloads until the licence is accepted, in Settings
                    RowLayout {
                        objectName: "projectAndroidLicense"
                        visible: sec.android !== null && !sec.licenseAccepted
                        Layout.fillWidth: true
                        spacing: 8
                        Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "triangle-alert"; size: 14; color: Ui.warn }
                        Text {
                            objectName: "projectAndroidLicenseText"
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            text: qsTr("Android isn't set up on this server yet: devices can't start until it is. Set it up in Settings → Docker & devices, where its licence is.")
                            color: Ui.text
                            font.pixelSize: Ui.fontSmall + 1
                        }
                        PrimaryButton {
                            objectName: "projectAndroidOpenSettings"
                            Layout.alignment: Qt.AlignTop
                            quiet: true
                            implicitHeight: 28
                            text: qsTr("Open Settings")
                            trailingIcon: "arrow-right"
                            onClicked: backend.openSettings(10)
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            text: qsTr("Prepare now sets this version and device up on the project's machines, so an agent's first device starts in under a minute.")
                            color: Ui.secondary
                            font.pixelSize: Ui.fontSmall
                        }
                        PrimaryButton {
                            objectName: "prepareAndroid"
                            Layout.alignment: Qt.AlignTop
                            text: qsTr("Prepare now")
                            icon: "download"
                            quiet: true
                            implicitHeight: 30
                            busy: sec.preparingAndroid || sec.anyAndroidPreparing
                            enabled: sec.licenseAccepted && !sec.preparingAndroid && !sec.anyAndroidPreparing && sec.anyAndroidToPrepare
                            ToolTip.visible: hovered && !sec.licenseAccepted
                            ToolTip.delay: 300
                            ToolTip.text: qsTr("Set Android up in Settings first.")
                            onClicked: sec.prepareAndroid()
                        }
                    }
                }
            }
            SettingRow {
                objectName: "projectBrowserRow"
                visible: sec.browserSupported
                divider: true
                title: qsTr("Browser")
                description: qsTr("Agents get a Chrome of their own beside their chat to open and test web pages, and you can watch it.")
                             + (sec.browserSet ? "" : "\n" + (sec.serverBrowserOn ? qsTr("On (default).") : qsTr("Off (default).")))
                             + (sec.browserOn && sec.browserMachines.length > 0 ? " " + qsTr("Ready on %1 of %2 machines.").arg(sec.browserReady).arg(sec.browserMachines.length) : "")
                controlWidth: 60
                MiniSwitch {
                    objectName: "projectBrowserSwitch"
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    checked: sec.browserOn
                    enabled: !sec.switching
                    label: qsTr("Browser")
                    onToggled: (on) => sec.setBrowser({ browser: on ? "on" : "off" })
                }
                below: ColumnLayout {
                    visible: sec.browserSet || sec.browserOn
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.bottomMargin: 14
                    spacing: 10
                    PrimaryButton { // set on this project: back to the server's Browser for agents
                        objectName: "projectBrowserDefault"
                        visible: sec.browserSet
                        quiet: true
                        implicitHeight: 26
                        icon: "rotate-ccw"
                        text: sec.serverBrowserOn ? qsTr("Use the default (on)") : qsTr("Use the default (off)")
                        enabled: !sec.switching
                        onClicked: sec.setBrowser({ browser: "" })
                    }
                    RowLayout {
                        visible: sec.browserOn
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.preferredWidth: 230
                            Layout.fillWidth: false
                            spacing: 4
                            FieldLabel { text: qsTr("Shape"); topPadding: 0 }
                            Select {
                                objectName: "projectBrowserShape"
                                Layout.fillWidth: true
                                enabled: !sec.switching
                                model: sec.shapes.map((p, i) => { const n = Res.shapeName(p.id) || p.id; const t = qsTr("%1 · %2×%3").arg(n).arg(p.width).arg(p.height); return i === 0 ? qsTr("%1 (default)").arg(t) : t })
                                currentIndex: Math.max(0, sec.shapes.findIndex(p => p.id === sec.browserShape))
                                onActivated: (i) => { const p = sec.shapes[i]; if (p && p.id !== sec.browserShape) sec.setBrowser({ browser_shape: i === 0 ? "" : p.id }) }
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            FieldLabel { text: qsTr("WebGL (software)"); topPadding: 0 }
                            RowLayout {
                                spacing: 10
                                MiniSwitch {
                                    objectName: "projectBrowserWebgl"
                                    checked: !!backend.project.browser_webgl
                                    enabled: !sec.switching
                                    label: qsTr("WebGL (software)")
                                    onToggled: (on) => sec.setBrowser({ browser_webgl: on })
                                }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    text: qsTr("For pages that need a WebGL context (three.js, canvas games). Slower and uses more CPU; from each browser's next start.")
                                    color: Ui.secondary
                                    font.pixelSize: Ui.fontSmall
                                }
                            }
                        }
                    }
                    RowLayout {
                        visible: sec.browserOn
                        Layout.fillWidth: true
                        spacing: 10
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            text: qsTr("Prepare now builds the browser's root (Chrome included, about 1 GB) on the project's machines, so an agent's first page opens in about a second.")
                            color: Ui.secondary
                            font.pixelSize: Ui.fontSmall
                        }
                        PrimaryButton {
                            objectName: "prepareBrowser"
                            Layout.alignment: Qt.AlignTop
                            text: qsTr("Prepare now")
                            icon: "download"
                            quiet: true
                            implicitHeight: 30
                            busy: sec.preparingBrowser || sec.anyBrowserPreparing
                            enabled: !sec.preparingBrowser && !sec.anyBrowserPreparing && sec.anyBrowserToPrepare
                            onClicked: sec.prepareBrowser("")
                        }
                    }
                }
            }
        }
    }

    // ---- the project's machines: how ready each is ----
    SettingsSection {
        visible: sec.dockerOn || sec.androidOn || (sec.browserOn && sec.browserSupported)
        title: qsTr("On this project's machines")
        description: sec.androidOn ? qsTr("Prepared machines start Docker in seconds and devices in under a minute. Others get what they need the first time an agent uses it (a few minutes, once).")
                   : !sec.dockerOn && sec.browserOn ? qsTr("Prepared machines start a browser in about a second. Others build what they need the first time an agent uses it (a few minutes, once).")
                                   : qsTr("Prepared machines start Docker in seconds. Others build what they need the first time an agent uses it (a few minutes, once).")
        actions: PrimaryButton {
            objectName: "prepareNow"
            visible: sec.dockerOn
            text: sec.androidOn ? qsTr("Prepare Docker") : qsTr("Prepare now")
            icon: "download"
            quiet: true
            implicitHeight: 30
            busy: sec.preparing || sec.anyPreparing
            enabled: !sec.preparing && !sec.anyPreparing && sec.anyToPrepare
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
                color: sec.err !== "" ? Ui.bad : Ui.secondary
                font.pixelSize: Ui.fontSmall + 1
            }
            Repeater {
                // (keyed: the list is read again as a build's steps come, and a row keeps its place, its bar and its switch)
                model: KeyedModel { key: "machine_id"; rows: sec.machinesRead }
                delegate: ColumnLayout {
                    id: mrow
                    objectName: "readinessRow"
                    required property var modelData
                    required property int index
                    readonly property var m: modelData
                    readonly property var cap: Res.dockerCap(m.capability)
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
                                visible: sec.dockerOn
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                readonly property bool bad: mrow.ready.state === "failed" || (mrow.m.online && mrow.cap.tier === "none")
                                text: {
                                    if (!mrow.m.online) return qsTr("Docker: offline")
                                    if (mrow.cap.tier === "none") return qsTr("Docker can't run here: %1").arg(mrow.cap.reason || qsTr("not supported"))
                                    if (mrow.cap.tier === "compose") return qsTr("Docker (no VM): no KVM on this machine")
                                    switch (mrow.ready.state) {
                                    case "ready": return Number(mrow.img.disk || 0) > 0 ? qsTr("Docker ready · VM image %1").arg(Res.bytes(mrow.img.disk)) : qsTr("Docker ready")
                                    case "preparing": return qsTr("Docker: %1").arg((mrow.img.progress || {}).text || qsTr("building the VM image")) // (a step without its text yet)
                                    case "failed": return mrow.img.reason ? qsTr("Docker couldn't be prepared here: %1").arg(mrow.img.reason) : qsTr("Docker couldn't be prepared here")
                                    }
                                    return qsTr("Docker: not prepared (the first agent to use it prepares it)")
                                }
                                color: bad ? Ui.bad : mrow.ready.state === "ready" ? Ui.text : Ui.secondary
                                font.pixelSize: Ui.fontSmall + 1
                            }
                            ProgressLine {
                                visible: sec.dockerOn && mrow.m.online && mrow.ready.state === "preparing"
                                Layout.fillWidth: true
                                Layout.topMargin: 2
                                share: { const p = mrow.img.progress || {}; return Number(p.total || 0) > 0 ? Number(p.done || 0) / Number(p.total) : -1 }
                            }
                            FixHelp { // what the user can do about it
                                visible: sec.dockerOn && mrow.m.online && (command !== "" || docs !== "")
                                Layout.fillWidth: true
                                cap: mrow.cap
                            }
                            NoVmSwitch { // (no KVM there: Docker without a VM, the owner's choice)
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                machineId: mrow.m.machine_id
                            }
                            // ---- Android devices: the project's version and shape here ----
                            Text {
                                objectName: "androidReadinessLine"
                                visible: sec.androidOn
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                readonly property var ac: Res.androidCap(mrow.m.capability)
                                readonly property var ar: (backend.resourceShared, sec.androidReadiness(mrow.m))
                                readonly property var it: ar.item || {}
                                readonly property string vname: Res.versionName(sec.androidApi)
                                readonly property bool bad: ar.state === "failed" || (mrow.m.online && ac.tier === "none")
                                text: {
                                    if (!mrow.m.online) return qsTr("Android devices: offline")
                                    if (ac.tier !== "device") return qsTr("Android devices can't run here: %1").arg(Res.androidCantLine(ac))
                                    switch (ar.state) {
                                    case "ready": return Number(it.disk || 0) > 0 ? qsTr("%1 ready · %2").arg(vname).arg(Res.bytes(it.disk)) : qsTr("%1 ready").arg(vname)
                                    case "preparing": {
                                        const p = it.progress || {}
                                        const t = p.text || qsTr("preparing")
                                        return p.unit === "bytes" && Number(p.total || 0) > 0 ? qsTr("%1: %2 · %3").arg(vname).arg(t).arg(Res.bytesOf(p.done || 0, p.total)) : qsTr("%1: %2").arg(vname).arg(t)
                                    }
                                    case "failed": return it.reason ? qsTr("%1 couldn't be prepared here: %2").arg(vname).arg(it.reason) : qsTr("%1 couldn't be prepared here").arg(vname)
                                    }
                                    // (a device starts only when an agent asks for one: switchboard_device_start)
                                    return qsTr("%1: not prepared (the first agent to ask for a device here prepares it)").arg(vname)
                                }
                                color: bad ? Ui.bad : ar.state === "ready" ? Ui.text : Ui.secondary
                                font.pixelSize: Ui.fontSmall + 1
                            }
                            ProgressLine {
                                readonly property var ar: (backend.resourceShared, sec.androidReadiness(mrow.m))
                                visible: sec.androidOn && mrow.m.online && ar.state === "preparing"
                                Layout.fillWidth: true
                                Layout.topMargin: 2
                                share: { const p = (ar.item || {}).progress || {}; return p.unit === "bytes" && Number(p.total || 0) > 0 ? Number(p.done || 0) / Number(p.total) : -1 }
                            }
                            FixHelp { // the host packages it lacks, to install there
                                readonly property var ac: Res.androidCap(mrow.m.capability)
                                visible: sec.androidOn && mrow.m.online && ac.tier === "none" && (command !== "" || docs !== "")
                                Layout.fillWidth: true
                                cap: ({ tier: ac.tier, command: ac.command || Res.androidPackagesCommand(ac), docs: ac.docs || Res.androidDocs })
                            }
                            // ---- the browser: its root here ----
                            Text {
                                objectName: "browserReadinessLine"
                                visible: sec.browserOn && sec.browserSupported
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                readonly property bool has: !!(mrow.m.capability && mrow.m.capability.browser)
                                readonly property var bc: Res.capOf(mrow.m.capability, "browser")
                                readonly property var br: (backend.resourceShared, sec.browserReadiness(mrow.m))
                                readonly property var it: br.item || {}
                                readonly property bool bad: br.state === "failed" || (mrow.m.online && has && bc.tier === "none")
                                text: {
                                    if (!mrow.m.online) return qsTr("Browser: offline")
                                    if (!has) return qsTr("Browser: %1").arg(Res.browserUpdateLine)
                                    if (bc.tier !== "browser") return qsTr("A browser can't run here: %1").arg(bc.reason || qsTr("not supported"))
                                    switch (br.state) {
                                    case "ready": return [qsTr("Browser ready"), it.chrome ? Res.chromeWord(it.chrome) : "", Number(it.disk || 0) > 0 ? Res.bytes(it.disk) : ""].filter(x => x).join(" · ")
                                    case "preparing": {
                                        const p = it.progress || {}
                                        const t = p.text || qsTr("building its root")
                                        return p.unit === "bytes" && Number(p.total || 0) > 0 ? qsTr("Browser: %1 · %2").arg(t).arg(Res.bytesOf(p.done || 0, p.total)) : qsTr("Browser: %1").arg(t)
                                    }
                                    case "failed": return it.reason ? qsTr("The browser couldn't be prepared here: %1").arg(it.reason) : qsTr("The browser couldn't be prepared here")
                                    }
                                    return qsTr("Browser: not prepared (the first agent to open a page here prepares it)")
                                }
                                color: bad ? Ui.bad : br.state === "ready" ? Ui.text : Ui.secondary
                                font.pixelSize: Ui.fontSmall + 1
                            }
                            ProgressLine {
                                readonly property var br: (backend.resourceShared, sec.browserReadiness(mrow.m))
                                visible: sec.browserOn && sec.browserSupported && mrow.m.online && br.state === "preparing"
                                Layout.fillWidth: true
                                Layout.topMargin: 2
                                share: { const p = (br.item || {}).progress || {}; return Number(p.total || 0) > 0 ? Math.min(1, Number(p.done || 0) / Number(p.total)) : -1 }
                            }
                            Text { // Set up there loads Switchboard's AppArmor profile: said first (Settings → Docker & devices does it)
                                objectName: "browserApparmorNote"
                                readonly property var bc: Res.capOf(mrow.m.capability, "browser")
                                visible: sec.browserOn && mrow.m.online && bc.tier === "none" && bc.fix === "apparmor"
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                text: Res.apparmorNote
                                color: Ui.secondary
                                font.pixelSize: Ui.fontSmall
                            }
                            FixHelp { // the how-to's "What a machine needs"
                                readonly property var bc: Res.capOf(mrow.m.capability, "browser")
                                visible: sec.browserOn && mrow.m.online && bc.tier === "none" && (command !== "" || docs !== "")
                                Layout.fillWidth: true
                                cap: ({ tier: bc.tier, command: bc.command || "", docs: bc.docs || Res.browserDocs })
                            }
                        }
                        PrimaryButton {
                            objectName: "readinessAct"
                            Layout.alignment: Qt.AlignTop
                            visible: sec.dockerOn && mrow.m.online && (mrow.cap.tier === "none" || mrow.ready.state === "failed")
                            implicitHeight: 28
                            quiet: true
                            icon: "refresh-cw"
                            text: mrow.cap.tier === "none" ? qsTr("Check again") : qsTr("Try again")
                            onClicked: sec.machineAct(mrow.m, mrow.cap.tier === "none" ? qsTr("Checked %1 again").arg(mrow.m.machine) : "")
                        }
                        PrimaryButton { // the browser's: set it up (AppArmor) or check the machine again, or prepare its root again
                            objectName: "readinessBrowserAct"
                            Layout.alignment: Qt.AlignTop
                            readonly property var bc: Res.capOf(mrow.m.capability, "browser")
                            readonly property bool failed: (backend.resourceShared, sec.browserReadiness(mrow.m).state === "failed")
                            visible: sec.browserOn && sec.browserSupported && mrow.m.online && !!(mrow.m.capability && mrow.m.capability.browser) && (bc.tier === "none" || failed)
                            implicitHeight: 28
                            quiet: true
                            icon: bc.tier === "none" && bc.fix === "apparmor" ? "shield-check" : "refresh-cw"
                            text: bc.tier !== "none" ? qsTr("Try again") : bc.fix === "apparmor" ? qsTr("Set up") : (sec.dockerOn && mrow.cap.tier === "none") || (sec.androidOn && Res.androidCap(mrow.m.capability).tier === "none") ? qsTr("Check browser again") : qsTr("Check again")
                            busy: !!sec.retryingBrowser[mrow.m.machine_id]
                            enabled: !busy
                            onClicked: bc.tier === "none" ? sec.machineAct(mrow.m, qsTr("Checked %1 again").arg(mrow.m.machine), "browser") : sec.prepareBrowser(mrow.m.machine_id)
                        }
                        PrimaryButton { // Android's: check the machine again, or try its version again
                            objectName: "readinessAndroidAct"
                            Layout.alignment: Qt.AlignTop
                            readonly property var ac: Res.androidCap(mrow.m.capability)
                            readonly property bool failed: (backend.resourceShared, sec.androidReadiness(mrow.m).state === "failed")
                            visible: sec.androidOn && mrow.m.online && (ac.tier === "none" || failed)
                            implicitHeight: 28
                            quiet: true
                            icon: "refresh-cw"
                            // (beside Docker's own: said which)
                            text: ac.tier === "none" ? (sec.dockerOn && mrow.cap.tier === "none" ? qsTr("Check Android again") : qsTr("Check again")) : qsTr("Try again")
                            busy: !!sec.retryingAndroid[mrow.m.machine_id]
                            enabled: !busy
                            onClicked: ac.tier === "none" ? sec.machineAct(mrow.m, qsTr("Checked %1 again").arg(mrow.m.machine), "android") : sec.retryAndroid(mrow.m)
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
            busy: sec.stoppingAll
            enabled: !sec.stoppingAll
            onConfirmed: {
                sec.stoppingAll = true
                backend.request("POST", "/projects/" + sec.pid + "/resources/stop", {}, (e) => { sec.stoppingAll = false; if (e) backend.toast(e) })
            }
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
                color: Ui.secondary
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
