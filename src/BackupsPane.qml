import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts

// Settings → Backups: everything on the server (projects, chats, memory, settings, keys),
// encrypted with a key only the user keeps, on S3-compatible storage of their own. Off
// until set up: a destination that passes a test, then the key, saved by the user.
ColumnLayout {
    id: pane
    objectName: "backupsPane"
    spacing: 28
    readonly property var v: backend.backup || ({})
    readonly property var s: v.settings || ({})
    readonly property var st: v.status || ({})
    readonly property var job: v.job || null
    readonly property bool running: !!job && !job.finished
    property string mode: ""        // "" | setup | key | vault | change | restore
    property string newKey: ""      // shown once, right after setup
    property string newKeyID: ""    // its fingerprint: turning backups on names the key shown
    property bool keySaved: false
    property bool vaultSaved: false // the vault key's .sbvk was downloaded and kept offline
    property string vaultErr: ""
    property bool vaultBusy: false
    property string err: ""
    property bool busy: false
    property string testResult: ""  // "" | ok | the error
    property var list: []
    property bool listLoaded: false
    readonly property var hours: Array.from({ length: 24 }, (_, h) => Qt.formatTime(new Date(2000, 0, 1, h, 0), "HH:mm"))
    readonly property var keeps: [3, 7, 14, 30, 60, 90]

    function reload() { backend.loadBackup(); if (s.enabled) loadList() }
    function loadList() { backend.request("GET", "/backup/list", null, (e, r) => { pane.list = e ? [] : r; pane.listLoaded = true }) }
    function ago(ms) {
        const m = Math.round((Date.now() - ms) / 60000)
        const h = Math.round(m / 60), d = Math.round(m / 1440)
        return m < 1 ? qsTr("just now") : m === 1 ? qsTr("a minute ago") : m < 60 ? qsTr("%1 minutes ago").arg(m)
             : h === 1 ? qsTr("an hour ago") : m < 48 * 60 ? qsTr("%1 hours ago").arg(h) : qsTr("%1 days ago").arg(d)
    }
    function size(n) {
        return n >= 1e9 ? (n / 1e9).toLocaleString(Qt.locale(), 'f', 1) + " GB" : n >= 1e6 ? (n / 1e6).toLocaleString(Qt.locale(), 'f', 1) + " MB" : Math.max(1, Math.round(n / 1e3)) + " KB"
    }
    function when(ms) { return new Date(ms).toLocaleString(Qt.locale(), Locale.ShortFormat) }
    function test() {
        busy = true; testResult = ""; err = ""
        backend.request("POST", "/backup/test", storage.value(), (e) => { busy = false; testResult = e ? e : "ok" })
    }
    function saveDestination() {
        busy = true; err = ""
        const body = Object.assign(storage.value(), mode === "change" ? { current_key: currentKey.text.trim() } : {})
        backend.requestConfirmed("PUT", "/backup/destination", body, qsTr("Set the backup destination"), (e, r) => {
            busy = false
            if (e === "cancelled") return // (given up: the form stays, as it was)
            if (e) { err = e; return }
            currentKey.text = ""
            if (r.key) { newKey = r.key; newKeyID = r.key_id; keySaved = false; mode = "key" } else mode = ""
            reload()
        })
    }
    function enable(on) {
        backend.requestConfirmed("POST", "/backup/enable", { on: on, key_id: newKeyID }, on ? qsTr("Turn backups on") : qsTr("Turn backups off"), (e) => {
            if (e === "cancelled") return // (given up: the form stays, as it was)
            err = e || ""
            if (!e && on) { newKey = ""; newKeyID = ""; mode = "" }
            reload()
        })
    }
    // after the backup key: the vault key's .sbvk is kept apart from backups (the server no
    // longer carries it in them), so the wizard asks for it before turning backups on — but
    // only when the server has a vault key at all (older servers don't). Whether it does is the
    // server's answer to /vault, so the decision waits for that answer rather than guessing from
    // an empty status (the pane's load may not have come back yet)
    property bool vaultAsking: false
    // the server checks devices and this app isn't a paired Owner: the vault key isn't read for
    // it (the server refuses that to anyone else), and the step says so in words
    readonly property bool needsOwner: backend.securityMode !== "" && backend.securityMode !== "none"
                                       && !(backend.paired && backend.deviceScope === "owner")
    function toVault() {
        if (vaultAsking) return
        if (backend.vaultLoaded)
            return vaultStep()
        vaultAsking = true
        backend.loadSecurityData(() => { vaultAsking = false; vaultStep() })
    }
    function vaultStep() {
        // (a /vault that didn't answer is not "no vault key": the step stays, with the server's
        //  word and a retry — Continue again. Before, a timeout or a 5xx read as "no vault" and
        //  the wizard turned backups on without ever asking for the .sbvk)
        if (!backend.vaultLoaded) {
            vaultErr = backend.vaultError !== "" ? backend.vaultError : qsTr("The server didn't answer about its vault key.")
            return
        }
        vaultErr = ""
        if (backend.vaultStatus.key_id) { vaultSaved = false; mode = "vault" }
        else enable(true)
    }
    function downloadVaultKey() {
        vaultBusy = true; vaultErr = ""
        backend.requestConfirmed("POST", "/vault/export", {}, qsTr("Export the vault key"), (e, data) => {
            vaultBusy = false
            if (e === "cancelled") return // (given up: the form stays, as it was)
            if (e) { vaultErr = e; return }
            const res = backend.saveTextFile(vaultSaveDialog.selectedFile.toString(), JSON.stringify(data, null, 2))
            if (!res.ok) { vaultErr = qsTr("The file could not be written."); return }
            vaultSaved = true
            backend.toast(qsTr("Vault key saved to %1").arg(res.path))
            // (written and synced: only now does the server count the key as exported; a stale
            //  export says so, and the user exports again)
            backend.ackVaultExport(data, (e2) => { if (e2) { vaultSaved = false; vaultErr = e2 } })
        })
    }
    function schedule(body) { backend.request("PUT", "/backup/schedule", body, (e) => { err = e || ""; backend.loadBackup() }) }
    function copyKey() { clip.text = newKey; clip.selectAll(); clip.copy(); clip.text = ""; copied.restart() }

    Component.onCompleted: reload()
    // (the vault step names the server's vault key: ask for it when the pane is shown, not when
    //  it's made — the Settings pages are all made at start, and SecurityPane loads it too)
    onVisibleChanged: if (visible) { reload(); backend.loadSecurityData() }
    Timer { // follow a job while one runs
        interval: 800; repeat: true
        running: pane.visible && pane.running
        onTriggered: backend.loadBackup()
        onRunningChanged: if (!running && pane.visible) pane.loadList()
    }
    TextEdit { id: clip; visible: false }
    Timer { id: copied; interval: 1600 }

    // ===== off: what backups are, and the way in =====
    SettingsCard {
        visible: (!pane.s.configured || !pane.s.key_saved) && pane.mode === "" // (a setup left unfinished starts over)
        padding: 20
        spacing: 14
        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            IconTile { size: 44; icon: "cloud-upload"; Layout.alignment: Qt.AlignTop }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Text { textFormat: Text.PlainText; text: qsTr("Backups are off"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Back up everything on this server, encrypted with a key only you keep, to storage you own: AWS S3, Cloudflare R2, Backblaze B2, Wasabi or MinIO. If this server is ever lost, a new one picks up where it left off.")
                    color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap; lineHeight: 1.1
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 60
            spacing: 12
            PrimaryButton { text: qsTr("Set up backups"); icon: "cloud-upload"; onClicked: { pane.mode = "setup"; pane.err = ""; pane.testResult = "" } }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("Nothing is uploaded until you set it up."); color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; elide: Text.ElideRight }
        }
    }

    // ===== setup or change: where they go =====
    SettingsSection {
        visible: pane.mode === "setup" || pane.mode === "change"
        title: pane.mode === "change" ? qsTr("Change where backups go") : qsTr("1. Where backups go")
        description: qsTr("A bucket and an access key that can list, read, write and delete in it. Backups are encrypted here before they leave.")
        onVisibleChanged: if (visible) { if (pane.mode === "change" || pane.s.configured) storage.load(pane.s); pane.testResult = "" }
        SettingsCard {
            spacing: 8
            StorageFields { id: storage; Layout.fillWidth: true; secretSaved: !!pane.s.configured && pane.mode === "change"; onSubmitted: pane.test() }
            FieldLabel { visible: pane.mode === "change" && !!pane.s.key_saved; text: qsTr("Current backup key") }
            Field {
                id: currentKey
                visible: pane.mode === "change" && !!pane.s.key_saved
                Layout.fillWidth: true
                echoMode: TextInput.Password
                font.family: Ui.mono
                placeholderText: "sbk1-…"
            }
            Text {
                textFormat: Text.PlainText
                visible: pane.mode === "change" && !!pane.s.key_saved
                Layout.fillWidth: true
                text: qsTr("Backups hold every secret on this server, so sending them somewhere else needs the key: anyone who can reach this server could otherwise redirect them.")
                color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
            }
            RowLayout {
                visible: pane.testResult !== ""
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 8
                Icon { name: pane.testResult === "ok" ? "circle-check" : "circle-x"; size: 15; color: pane.testResult === "ok" ? Ui.ok : Ui.bad }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: pane.testResult === "ok" ? qsTr("Connected: it can write, list, read and delete there.") : pane.testResult
                    color: pane.testResult === "ok" ? Ui.ok : Ui.bad; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                spacing: 8
                PrimaryButton { text: qsTr("Test connection"); quiet: true; icon: "plug"; enabled: storage.complete && !pane.busy; onClicked: pane.test() }
                Item { Layout.fillWidth: true }
                PrimaryButton { text: qsTr("Cancel"); quiet: true; flat: true; onClicked: { pane.mode = ""; pane.err = "" } }
                PrimaryButton { text: pane.mode === "change" ? qsTr("Save") : qsTr("Continue"); enabled: storage.complete; busy: pane.busy; onClicked: pane.saveDestination() }
            }
        }
    }

    // ===== the key, shown once =====
    SettingsSection {
        visible: pane.mode === "key"
        title: qsTr("2. Save your backup key")
        description: qsTr("Backups are encrypted with this key. Keep it in your password manager, away from this server. It is shown only now.")
        SettingsCard {
            spacing: 12
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: keyText.implicitHeight + 28
                radius: Math.max(Ui.radius, 8)
                color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.35)
                border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5)
                Text {
                    id: keyText
                    textFormat: Text.PlainText
                    x: 14; y: 14
                    width: parent.width - 60
                    text: pane.newKey
                    color: Ui.strong
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontBody + 1
                    wrapMode: Text.WrapAnywhere
                }
                IconButton {
                    anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                    icon: copied.running ? "check" : "copy"
                    tint: copied.running ? Ui.ok : Ui.text
                    tip: qsTr("Copy")
                    onClicked: pane.copyKey()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Icon { name: "shield"; size: 15; color: Ui.warn; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("To restore you need this key and the storage's details, nothing else. Whoever has both this key and the backups has everything on this server: chats, model keys, Git tokens, secrets.")
                    color: Ui.text; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                CheckBox { id: saved; padding: 0; checked: pane.keySaved; onToggled: pane.keySaved = checked }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("I've saved the key somewhere safe")
                    color: Ui.strong; font.pixelSize: Ui.fontBody
                    TapHandler { onTapped: pane.keySaved = !pane.keySaved }
                }
                PrimaryButton { text: qsTr("Continue"); icon: "arrow-right"; enabled: pane.keySaved && !pane.vaultAsking; busy: pane.vaultAsking; onClicked: pane.toVault() }
            }
            RowLayout {
                visible: pane.vaultErr !== "" && pane.mode !== "vault"
                Layout.fillWidth: true
                spacing: 8
                Icon { name: "circle-x"; size: 15; color: Ui.bad }
                Text { textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; text: pane.vaultErr; color: Ui.bad; font.pixelSize: Ui.fontSmall + 1 }
                // (a server that checks devices reads its vault key to a paired Owner only: the
                //  way there, in place of a Continue that can't succeed)
                PrimaryButton {
                    objectName: "vaultOpenSecurity"
                    visible: pane.needsOwner
                    quiet: true
                    text: qsTr("Open Security")
                    onClicked: backend.openSettings(12)
                }
            }
        }
    }

    // ===== the vault key, kept apart from backups (only when the server has one) =====
    SettingsSection {
        visible: pane.mode === "vault"
        title: qsTr("3. Back up the server vault key")
        description: qsTr("Backups no longer include the vault key. Without it, a restored database cannot open any stored API key, Git token, MCP sign-in or project secret.")
        SettingsCard {
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                IconTile { size: 40; icon: "key-round"; tint: Ui.warn; Layout.alignment: Qt.AlignTop }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Server vault key") + (backend.vaultStatus.key_id ? qsTr("  ·  key %1").arg(backend.vaultStatus.key_id) : "")
                        color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("switchboard-vault-key-%1.sbvk · hidden until you confirm the export").arg(backend.vaultStatus.key_id || "")
                        color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono
                    }
                }
                PrimaryButton {
                    objectName: "vaultDownload"
                    text: qsTr("Download .sbvk"); icon: "download"
                    busy: pane.vaultBusy
                    onClicked: vaultSaveDialog.open()
                }
            }
            RowLayout {
                visible: pane.vaultErr !== ""
                Layout.fillWidth: true
                spacing: 8
                Icon { name: "circle-x"; size: 15; color: Ui.bad }
                Text { textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; text: pane.vaultErr; color: Ui.bad; font.pixelSize: Ui.fontSmall + 1 }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Icon { name: "shield"; size: 15; color: Ui.warn; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Keep the file away from this server: anyone with the vault key and a copy of the database or a backup can read every secret. Store it in a password manager or print it. Rotating the key (Settings → Security) writes a new one; an old .sbvk stays the only key for archives made before the rotation, so keep those until they leave retention.")
                    color: Ui.text; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                CheckBox { id: vaultSavedBox; padding: 0; checked: pane.vaultSaved; onToggled: pane.vaultSaved = checked }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("I saved the vault key somewhere away from this server")
                    color: Ui.strong; font.pixelSize: Ui.fontBody
                    TapHandler { onTapped: pane.vaultSaved = !pane.vaultSaved }
                }
                PrimaryButton { text: qsTr("Turn on backups"); icon: "shield-check"; enabled: pane.vaultSaved; onClicked: pane.enable(true) }
            }
        }
    }
    FileDialog {
        id: vaultSaveDialog
        objectName: "backupsVaultSaveDialog"
        title: qsTr("Export the vault key")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "sbvk"
        nameFilters: [qsTr("Vault key (*.sbvk)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DownloadLocation)
        onAccepted: pane.downloadVaultKey()
    }

    // ===== set up: state, schedule, destination, the backups =====
    SettingsCard { // the state at a glance
        id: stateCard
        visible: !!pane.s.configured && !!pane.s.key_saved && pane.mode === ""
        readonly property color stateTone: !pane.s.enabled ? Ui.muted : pane.v.warning ? Ui.warn : Ui.ok
        tone: stateTone
        padding: 18
        spacing: 12
        RowLayout {
            spacing: 14
            Layout.fillWidth: true
            IconTile {
                size: 40
                Layout.alignment: Qt.AlignTop
                icon: !pane.s.enabled ? "pause" : pane.v.warning ? "triangle-alert" : "shield-check"
                tint: stateCard.stateTone
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Text {
                    textFormat: Text.PlainText
                    text: !pane.s.enabled ? qsTr("Backups are off")
                        : pane.running && pane.job.kind === "backup" ? qsTr("Backing up…")
                        : pane.st.last_success ? qsTr("Last backup %1").arg(pane.ago(pane.st.last_success.at))
                        : qsTr("No backup yet")
                    color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: !pane.s.enabled ? qsTr("The destination and key are kept, and so are the backups already stored. Nothing is uploaded until you turn them on again.")
                        : pane.v.warning ? pane.v.warning
                        : pane.st.last_success ? qsTr("%1 · %2 files · %3").arg(pane.size(pane.st.last_success.size)).arg(pane.st.last_success.files).arg(pane.when(pane.st.last_success.at))
                            + (pane.v.next ? "\n" + qsTr("Next: %1").arg(pane.when(pane.v.next)) : "")
                        : pane.v.next ? qsTr("The first one starts within a minute.") : ""
                    color: pane.v.warning && pane.s.enabled ? Ui.text : Ui.secondary
                    font.pixelSize: Ui.fontSmall + 1
                }
            }
        }
        Rectangle { // the backup under way
            visible: pane.running && pane.job.kind === "backup"
            Layout.fillWidth: true
            Layout.leftMargin: 54
            implicitHeight: 6; radius: 3
            color: Ui.selection
            Rectangle {
                height: parent.height; radius: 3; color: Ui.accent
                width: parent.width * (pane.job && pane.job.total > 0 ? Math.min(1, pane.job.done / pane.job.total) : 0.04)
                Behavior on width { NumberAnimation { duration: 500; easing.type: Easing.OutCubic } }
            }
        }
        RowLayout {
            Layout.leftMargin: 54
            spacing: 8
            PrimaryButton {
                visible: !!pane.s.enabled
                text: qsTr("Back up now"); icon: "cloud-upload"
                busy: pane.running && pane.job.kind === "backup"
                enabled: !pane.running
                onClicked: backend.request("POST", "/backup/run", null, (e) => { pane.err = e || ""; backend.loadBackup() })
            }
            PrimaryButton {
                visible: !!pane.s.paused
                text: qsTr("Resume backups"); quiet: true
                onClicked: pane.enable(true)
            }
            PrimaryButton {
                visible: !pane.s.enabled
                text: qsTr("Turn on backups"); icon: "shield-check"
                onClicked: pane.enable(true)
            }
            PrimaryButton {
                visible: !!pane.s.enabled
                text: qsTr("Turn off"); quiet: true; flat: true
                onClicked: pane.enable(false)
            }
        }
    }

    SettingsSection {
        visible: !!pane.s.configured && !!pane.s.key_saved && pane.mode === ""
        title: qsTr("Schedule and storage")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                visible: !!pane.s.enabled
                title: qsTr("Back up every day")
                description: qsTr("At the hour you pick, in this computer's time.")
                controlWidth: 180
                Select {
                    Layout.preferredWidth: 96
                    enabled: !!pane.s.daily
                    model: pane.hours
                    currentIndex: pane.s.hour || 0
                    onActivated: (i) => pane.schedule({ hour: i })
                }
                MiniSwitch { checked: !!pane.s.daily; onToggled: (on) => pane.schedule({ daily: on }) }
            }
            SettingRow {
                visible: !!pane.s.enabled
                divider: true
                title: qsTr("Keep the last")
                description: qsTr("Older backups are deleted from the storage.")
                controlWidth: 180
                Select {
                    Layout.preferredWidth: 96
                    model: pane.keeps
                    currentIndex: Math.max(0, pane.keeps.indexOf(pane.s.keep || 14))
                    onActivated: (i) => pane.schedule({ keep: pane.keeps[i] })
                }
            }
            SettingRow {
                divider: !!pane.s.enabled
                title: qsTr("Destination")
                description: qsTr("%1/%2 at %3").arg(pane.s.bucket || "").arg((pane.s.prefix || "").replace(/\/$/, "")).arg((pane.s.endpoint || "").replace(/^https?:\/\//, "")).replace("/ at", " at")
                    + (pane.s.key_id ? "  ·  " + qsTr("key %1").arg(pane.s.key_id) : "")
                controlWidth: 120
                PrimaryButton { text: qsTr("Change"); quiet: true; onClicked: { pane.mode = "change"; pane.err = "" } }
            }
        }
    }

    // the backups stored
    SettingsSection {
        visible: !!pane.s.configured && !!pane.s.key_saved && pane.mode === "" && pane.list.length > 0
        title: qsTr("Stored backups")
        SettingsCard {
            padding: 0
            spacing: 0
            Repeater {
                model: pane.list
                SettingsListRow {
                    id: lrow
                    required property var modelData
                    required property int index
                    readonly property bool checking: pane.running && pane.job.kind === "verify" && pane.job.name === modelData.name
                    readonly property var checked: pane.job && pane.job.kind === "verify" && pane.job.name === modelData.name && pane.job.finished ? pane.job : null
                    divider: index > 0
                    title: pane.when(new Date(modelData.created).getTime())
                    titleWeight: Font.Medium
                    subtitle: lrow.checked ? (lrow.checked.error ? lrow.checked.error : qsTr("All %1 files check out").arg(lrow.checked.result.files))
                        : lrow.checking ? qsTr("Checking… %1%").arg(pane.job.total > 0 ? Math.round(100 * pane.job.done / pane.job.total) : 0) : ""
                    leadingWidth: 20
                    leading: Icon {
                        name: lrow.checked ? (lrow.checked.error ? "circle-x" : "circle-check") : "archive"
                        size: 16
                        color: lrow.checked ? (lrow.checked.error ? Ui.bad : Ui.ok) : Ui.muted
                    }
                    metaWidth: 80
                    meta: Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignRight; textFormat: Text.PlainText; text: pane.size(lrow.modelData.size); color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono }
                    actionsWidth: 90
                    actions: PrimaryButton {
                        text: qsTr("Verify"); quiet: true; flat: true
                        implicitHeight: 28
                        busy: lrow.checking
                        enabled: !pane.running
                        onClicked: backend.request("POST", "/backup/verify", { name: lrow.modelData.name }, (e) => { pane.err = e || ""; backend.loadBackup() })
                    }
                }
            }
        }
    }

    // ===== restore =====
    SettingsCard {
        visible: !!pane.v.empty && pane.mode === "" && !pane.s.configured
        padding: 0
        spacing: 0
        SettingRow {
            title: qsTr("Bring back a server from a backup")
            description: qsTr("This server is new, so a backup can be restored into it: its projects, chats and settings take its place.")
            controlWidth: 120
            PrimaryButton { text: qsTr("Restore"); icon: "archive-restore"; quiet: true; onClicked: { pane.mode = "restore"; restore.reset() } }
        }
    }
    SettingsSection {
        visible: pane.mode === "restore"
        title: qsTr("Restore from a backup")
        actions: PrimaryButton { visible: restore.step !== "progress"; text: restore.step === "done" ? qsTr("Done") : qsTr("Cancel"); quiet: true; flat: true; onClicked: pane.mode = "" }
        SettingsCard {
            RestoreFlow {
                id: restore
                objectName: "backupsRestoreFlow"
                Layout.fillWidth: true
                onRestored: { backend.refresh(); pane.reload() }
            }
        }
    }

    // what's in a backup
    SettingsSection {
        visible: pane.mode === "" || pane.mode === "setup"
        title: qsTr("What's in a backup")
        SettingsCard {
            spacing: 10
            Repeater {
                model: [
                    { icon: "check", tone: Ui.ok, text: qsTr("Projects, chats and their transcripts, memory with its history, artifacts, attachments, every chat's committed branch, settings, model keys, Git connections, automations, machines and usage.") },
                    { icon: "minus", tone: Ui.muted, text: qsTr("Not in it: work a running chat hasn't committed yet, and project images (they rebuild from each project's bootstrap).") },
                    { icon: "lock", tone: Ui.muted, text: qsTr("Encrypted (AES-256) on this server before upload. It holds all your secrets: keep the key safe.") }
                ]
                RowLayout {
                    required property var modelData
                    spacing: 10
                    Layout.fillWidth: true
                    Icon { name: modelData.icon; size: 14; color: modelData.tone; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                    Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: modelData.text; color: Ui.text; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap; lineHeight: 1.1 }
                }
            }
            RowLayout {
                visible: !pane.v.empty
                Layout.fillWidth: true
                spacing: 10
                Icon { name: "archive-restore"; size: 14; color: Ui.muted; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("To restore: set up a new Switchboard and choose Restore from a backup on its first screen, or run swbctl restore on the server (switchboard-core: docs/disaster-recovery.md).")
                    color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap; lineHeight: 1.1
                }
            }
        }
    }

    ErrorBanner { text: pane.err; onDismissed: pane.err = "" }
}
