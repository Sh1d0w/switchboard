import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings → Backups: everything on the server (projects, chats, memory, settings, keys),
// encrypted with a key only the user keeps, on S3-compatible storage of their own. Off
// until set up: a destination that passes a test, then the key, saved by the user.
ColumnLayout {
    id: pane
    objectName: "backupsPane"
    spacing: 12
    readonly property var v: backend.backup || ({})
    readonly property var s: v.settings || ({})
    readonly property var st: v.status || ({})
    readonly property var job: v.job || null
    readonly property bool running: !!job && !job.finished
    property string mode: ""        // "" | setup | key | change | restore
    property string newKey: ""      // shown once, right after setup
    property string newKeyID: ""    // its fingerprint: turning backups on names the key shown
    property bool keySaved: false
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
        backend.request("PUT", "/backup/destination", body, (e, r) => {
            busy = false
            if (e) { err = e; return }
            currentKey.text = ""
            if (r.key) { newKey = r.key; newKeyID = r.key_id; keySaved = false; mode = "key" } else mode = ""
            reload()
        })
    }
    function enable(on) {
        backend.request("POST", "/backup/enable", { on: on, key_id: newKeyID }, (e) => {
            err = e || ""
            if (!e && on) { newKey = ""; newKeyID = ""; mode = "" }
            reload()
        })
    }
    function schedule(body) { backend.request("PUT", "/backup/schedule", body, (e) => { err = e || ""; backend.loadBackup() }) }
    function copyKey() { clip.text = newKey; clip.selectAll(); clip.copy(); clip.text = ""; copied.restart() }

    Component.onCompleted: reload()
    onVisibleChanged: if (visible) reload()
    Timer { // follow a job while one runs
        interval: 800; repeat: true
        running: pane.visible && pane.running
        onTriggered: backend.loadBackup()
        onRunningChanged: if (!running && pane.visible) pane.loadList()
    }
    TextEdit { id: clip; visible: false }
    Timer { id: copied; interval: 1600 }

    // ===== off: what backups are, and the way in =====
    Rectangle {
        visible: (!pane.s.configured || !pane.s.key_saved) && pane.mode === "" // (a setup left unfinished starts over)
        Layout.fillWidth: true
        implicitHeight: offCol.implicitHeight + 40
        radius: Math.max(Ui.radius, 10)
        color: Ui.surface
        border.color: Ui.line
        ColumnLayout {
            id: offCol
            x: 20; y: 20
            width: parent.width - 40
            spacing: 10
            Rectangle {
                width: 40; height: 40; radius: 20
                color: Ui.accentSoft
                Icon { anchors.centerIn: parent; name: "cloud-upload"; size: 20; color: Ui.accent }
            }
            Text { textFormat: Text.PlainText; text: qsTr("Backups are off"); color: Ui.strong; font.pixelSize: Ui.fontLarge + 1; font.weight: Font.DemiBold }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Back up everything on this server — projects, chats, memory, artifacts, settings, model keys and Git connections — encrypted with a key only you keep, to storage you own: AWS S3, Cloudflare R2, Backblaze B2, Wasabi or MinIO. If this server is ever lost, a new one picks up where it left off.")
                color: Ui.muted; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap; lineHeight: 1.15
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Nothing is uploaded until you set it up.")
                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
            }
            PrimaryButton { Layout.topMargin: 4; text: qsTr("Set up backups"); icon: "cloud-upload"; onClicked: { pane.mode = "setup"; pane.err = ""; pane.testResult = "" } }
        }
    }

    // ===== setup or change: where they go =====
    ColumnLayout {
        visible: pane.mode === "setup" || pane.mode === "change"
        Layout.fillWidth: true
        spacing: 8
        onVisibleChanged: if (visible) { if (pane.mode === "change" || pane.s.configured) storage.load(pane.s); pane.testResult = "" }
        Text {
            textFormat: Text.PlainText
            text: pane.mode === "change" ? qsTr("Change where backups go") : qsTr("1. Where backups go")
            color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Create a bucket and an access key that can list, read, write and delete in it. Backups are encrypted here before they leave, so the storage never sees what's in them.")
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
        }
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
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.topMargin: 4
            spacing: 10
            PrimaryButton { text: qsTr("Test connection"); quiet: true; icon: "plug"; enabled: storage.complete && !pane.busy; onClicked: pane.test() }
            PrimaryButton { text: pane.mode === "change" ? qsTr("Save") : qsTr("Continue"); enabled: storage.complete; busy: pane.busy; onClicked: pane.saveDestination() }
            PrimaryButton { text: qsTr("Cancel"); quiet: true; flat: true; onClicked: { pane.mode = ""; pane.err = "" } }
        }
        RowLayout {
            visible: pane.testResult !== ""
            spacing: 8
            Icon { name: pane.testResult === "ok" ? "circle-check" : "circle-x"; size: 15; color: pane.testResult === "ok" ? Ui.ok : Ui.bad }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: pane.testResult === "ok" ? qsTr("Connected: it can write, list, read and delete there.") : pane.testResult
                color: pane.testResult === "ok" ? Ui.ok : Ui.bad; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
            }
        }
    }

    // ===== the key, shown once =====
    ColumnLayout {
        visible: pane.mode === "key"
        Layout.fillWidth: true
        spacing: 10
        Text { textFormat: Text.PlainText; text: qsTr("2. Save your backup key"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Backups are encrypted with this key. Keep it in your password manager, away from this server: to restore, you need it and the storage's details, nothing else. It is shown only now.")
            color: Ui.muted; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: keyText.implicitHeight + 28
            radius: Math.max(Ui.radius, 8)
            color: Ui.surface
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
            spacing: 8
            Icon { name: "shield"; size: 15; color: Ui.warn; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Whoever has both this key and the backups has everything on this server: chats, model keys, Git tokens, secrets.")
                color: Ui.text; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
            }
        }
        RowLayout {
            spacing: 8
            CheckBox { id: saved; padding: 0; checked: pane.keySaved; onToggled: pane.keySaved = checked }
            Text {
                textFormat: Text.PlainText
                text: qsTr("I've saved the key somewhere safe")
                color: Ui.strong; font.pixelSize: Ui.fontBody
                TapHandler { onTapped: pane.keySaved = !pane.keySaved }
            }
        }
        PrimaryButton { text: qsTr("Turn on backups"); icon: "shield-check"; enabled: pane.keySaved; onClicked: pane.enable(true) }
    }

    // ===== set up: state, schedule, destination, the backups =====
    ColumnLayout {
        visible: !!pane.s.configured && !!pane.s.key_saved && pane.mode === ""
        Layout.fillWidth: true
        spacing: 12

        Rectangle { // the state at a glance
            id: stateCard
            Layout.fillWidth: true
            implicitHeight: stCol.implicitHeight + 28
            radius: Math.max(Ui.radius, 10)
            readonly property color tone: !pane.s.enabled ? Ui.muted : pane.v.warning ? Ui.warn : Ui.ok
            color: Qt.rgba(tone.r, tone.g, tone.b, 0.07)
            border.color: Qt.rgba(tone.r, tone.g, tone.b, 0.45)
            Behavior on color { ColorAnimation { duration: Ui.normal } }
            ColumnLayout {
                id: stCol
                x: 16; y: 14
                width: parent.width - 32
                spacing: 8
                RowLayout {
                    spacing: 10
                    Layout.fillWidth: true
                    Icon {
                        name: !pane.s.enabled ? "pause" : pane.v.warning ? "triangle-alert" : "shield-check"
                        size: 18
                        color: stateCard.tone
                    }
                    Column {
                        Layout.fillWidth: true
                        spacing: 2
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
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: !pane.s.enabled ? qsTr("The destination and key are kept, and so are the backups already stored. Nothing is uploaded until you turn them on again.")
                                : pane.v.warning ? pane.v.warning
                                : pane.st.last_success ? qsTr("%1 · %2 files · %3").arg(pane.size(pane.st.last_success.size)).arg(pane.st.last_success.files).arg(pane.when(pane.st.last_success.at))
                                    + (pane.v.next ? "\n" + qsTr("Next: %1").arg(pane.when(pane.v.next)) : "")
                                : pane.v.next ? qsTr("The first one starts within a minute.") : ""
                            color: pane.v.warning && pane.s.enabled ? Ui.text : Ui.muted
                            font.pixelSize: Ui.fontSmall + 1
                        }
                    }
                }
                Rectangle { // the backup under way
                    visible: pane.running && pane.job.kind === "backup"
                    Layout.fillWidth: true
                    height: 6; radius: 3
                    color: Ui.selection
                    Rectangle {
                        height: parent.height; radius: 3; color: Ui.accent
                        width: parent.width * (pane.job && pane.job.total > 0 ? Math.min(1, pane.job.done / pane.job.total) : 0.04)
                        Behavior on width { NumberAnimation { duration: 500; easing.type: Easing.OutCubic } }
                    }
                }
                RowLayout {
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
        }

        // schedule
        RowLayout {
            visible: !!pane.s.enabled
            Layout.fillWidth: true
            spacing: 10
            Switch { padding: 0; checked: !!pane.s.daily; onToggled: pane.schedule({ daily: checked }) }
            Text { textFormat: Text.PlainText; text: qsTr("Every day at"); color: Ui.text; font.pixelSize: Ui.fontBody }
            Select {
                Layout.preferredWidth: 110
                enabled: !!pane.s.daily
                model: pane.hours
                currentIndex: pane.s.hour || 0
                onActivated: (i) => pane.schedule({ hour: i })
            }
            Item { Layout.fillWidth: true }
            Text { textFormat: Text.PlainText; text: qsTr("Keep the last"); color: Ui.text; font.pixelSize: Ui.fontBody }
            Select {
                Layout.preferredWidth: 76
                model: pane.keeps
                currentIndex: Math.max(0, pane.keeps.indexOf(pane.s.keep || 14))
                onActivated: (i) => pane.schedule({ keep: pane.keeps[i] })
            }
        }

        // destination
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Icon { name: "database"; size: 15; color: Ui.muted }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                text: qsTr("%1/%2 at %3").arg(pane.s.bucket || "").arg((pane.s.prefix || "").replace(/\/$/, "")).arg((pane.s.endpoint || "").replace(/^https?:\/\//, "")).replace("/ at", " at")
                color: Ui.text; font.pixelSize: Ui.fontBody
            }
            Text { textFormat: Text.PlainText; visible: !!pane.s.key_id; text: qsTr("key %1").arg(pane.s.key_id); color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
            PrimaryButton { text: qsTr("Change"); quiet: true; flat: true; onClicked: { pane.mode = "change"; pane.err = "" } }
        }

        // the backups stored
        FieldLabel { visible: pane.list.length > 0; text: qsTr("Stored backups") }
        Repeater {
            model: pane.list
            Rectangle {
                id: lrow
                required property var modelData
                readonly property bool checking: pane.running && pane.job.kind === "verify" && pane.job.name === modelData.name
                readonly property var checked: pane.job && pane.job.kind === "verify" && pane.job.name === modelData.name && pane.job.finished ? pane.job : null
                Layout.fillWidth: true
                implicitHeight: 42
                radius: Math.max(Ui.radius, 6)
                color: lh.hovered ? Ui.surface : "transparent"
                border.color: Ui.line
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                HoverHandler { id: lh }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12; anchors.rightMargin: 6
                    spacing: 10
                    Icon { name: "archive"; size: 14; color: Ui.muted }
                    Text { textFormat: Text.PlainText; text: pane.when(new Date(lrow.modelData.created).getTime()); color: Ui.strong; font.pixelSize: Ui.fontBody }
                    Text { textFormat: Text.PlainText; text: pane.size(lrow.modelData.size); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: lrow.checked ? (lrow.checked.error ? lrow.checked.error : qsTr("all %1 files check out").arg(lrow.checked.result.files))
                            : lrow.checking ? qsTr("checking… %1%").arg(pane.job.total > 0 ? Math.round(100 * pane.job.done / pane.job.total) : 0) : ""
                        color: lrow.checked && lrow.checked.error ? Ui.bad : lrow.checked ? Ui.ok : Ui.muted
                        font.pixelSize: Ui.fontSmall + 1
                    }
                    PrimaryButton {
                        text: qsTr("Verify"); quiet: true; flat: true
                        busy: lrow.checking
                        enabled: !pane.running
                        onClicked: backend.request("POST", "/backup/verify", { name: lrow.modelData.name }, (e) => { pane.err = e || ""; backend.loadBackup() })
                    }
                }
            }
        }
    }

    // ===== restore =====
    Rectangle {
        visible: !!pane.v.empty && pane.mode === "" && !pane.s.configured
        Layout.fillWidth: true
        implicitHeight: rsCol.implicitHeight + 28
        radius: Math.max(Ui.radius, 10)
        color: "transparent"
        border.color: Ui.line
        RowLayout {
            id: rsCol
            x: 16; y: 14
            width: parent.width - 32
            spacing: 12
            Icon { name: "archive-restore"; size: 18; color: Ui.accent; Layout.alignment: Qt.AlignTop }
            Column {
                Layout.fillWidth: true
                spacing: 3
                Text { textFormat: Text.PlainText; text: qsTr("Bring back a server from a backup"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    text: qsTr("This server is new, so a backup can be restored into it: its projects, chats and settings take its place.")
                    color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                }
            }
            PrimaryButton { text: qsTr("Restore"); quiet: true; onClicked: { pane.mode = "restore"; restore.reset() } }
        }
    }
    ColumnLayout {
        visible: pane.mode === "restore"
        Layout.fillWidth: true
        spacing: 10
        RowLayout {
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("Restore from a backup"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
            PrimaryButton { visible: restore.step !== "progress"; text: restore.step === "done" ? qsTr("Done") : qsTr("Cancel"); quiet: true; flat: true; onClicked: pane.mode = "" }
        }
        RestoreFlow {
            id: restore
            objectName: "backupsRestoreFlow"
            Layout.fillWidth: true
            onRestored: { backend.refresh(); pane.reload() }
        }
    }

    // what's in a backup
    ColumnLayout {
        visible: pane.mode === "" || pane.mode === "setup"
        Layout.fillWidth: true
        Layout.topMargin: 4
        spacing: 6
        Repeater {
            model: [
                { icon: "check", tone: Ui.ok, text: qsTr("In a backup: projects, chats and their transcripts, memory with its history, artifacts, attachments, every chat's committed branch, settings, model keys, Git connections, automations, machines and usage.") },
                { icon: "info", tone: Ui.muted, text: qsTr("Not in it: work a running chat hasn't committed yet, and project images (they rebuild from each project's bootstrap).") },
                { icon: "lock", tone: Ui.muted, text: qsTr("Encrypted (AES-256) on this server before upload. It holds all your secrets: keep the key safe.") }
            ]
            RowLayout {
                required property var modelData
                spacing: 8
                Layout.fillWidth: true
                Icon { name: modelData.icon; size: 13; color: modelData.tone; Layout.alignment: Qt.AlignTop; Layout.topMargin: 2 }
                Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: modelData.text; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
            }
        }
        Text {
            textFormat: Text.PlainText
            visible: !pane.v.empty
            Layout.fillWidth: true
            Layout.topMargin: 4
            text: qsTr("To restore: set up a new Switchboard and choose Restore from a backup on its first screen, or run switchboardd restore on the server (docs/disaster-recovery.md).")
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
        }
    }

    Text { textFormat: Text.PlainText; visible: pane.err !== ""; Layout.fillWidth: true; text: pane.err; color: Ui.bad; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
}
