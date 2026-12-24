import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// Restoring a backup into a new, empty server: where the backups are and the key, pick
// one, then follow it while the server restores it and restarts with it. The server does
// the work (it downloads, checks every file and swaps it in); this only asks and shows.
ColumnLayout {
    id: flow
    spacing: 10
    property string baseUrl: ""   // the server to restore into ("": the one this app uses)
    property string step: "storage" // storage | pick | progress | done | vaultMismatch
    property var backups: []
    property string picked: ""
    property string err: ""
    property bool busy: false
    property var job: null
    property bool sawRestart: false
    property int schema: 0        // the newest database version the server reads
    property string vaultMismatch: "" // the server's words when the vault key doesn't open the archive
    property string vaultFile: ""     // the .sbvk loaded from disk (shown by name, not by content)
    property string vaultFileText: "" // its content: the server takes the file or a bare key
    signal restored(var result)
    signal tokenStale() // (the server no longer knows this app's token for baseUrl: pair again)

    function call(method, path, body, cb) {
        // (a stored token the server refuses for this address — revoked, or reset outside this
        //  app — is dropped and the caller asked to pair again, instead of a raw pair_required)
        const wrapped = (e, r) => {
            if ((e === "pair_required" || e === "device_revoked") && baseUrl !== "") {
                backend.resetDeviceToken(baseUrl)
                poll.stop() // (a refusal mid-progress would otherwise re-fire every tick)
                busy = false
                err = ""
                tokenStale()
                return
            }
            cb(e, r)
        }
        if (baseUrl) backend.requestAt(baseUrl, method, path, body, wrapped)
        else backend.request(method, path, body, wrapped)
    }
    // the owner+confirm routes (listing and restoring): when the server holds them, the
    // confirmation dialog answers for them — on the server being restored into
    function callConfirmed(method, path, body, purpose, cb) {
        if (baseUrl) backend.requestConfirmedAt(baseUrl, method, path, body, purpose, cb)
        else backend.requestConfirmed(method, path, body, purpose, cb)
    }
    function reset() { step = "storage"; err = ""; busy = false; job = null; sawRestart = false; backups = []; picked = ""; vaultMismatch = ""; vaultFile = ""; vaultFileText = "" }
    function find() {
        if (!storage.complete || key.text.trim() === "") { err = qsTr("Fill in the storage and your backup key."); return }
        busy = true; err = ""
        call("GET", "/backup", null, (e, r) => {
            if (e) { busy = false; err = e; return }
            if (!r.empty) { busy = false; err = qsTr("That server is already in use: a backup is restored only into a new, empty Switchboard."); return }
            flow.schema = r.schema || 0
            callConfirmed("POST", "/restore/list", storage.value(), qsTr("List the backup archives"), (e2, list) => {
                busy = false
                if (e2) { err = e2; return }
                backups = list || []
                const ok = backups.filter(b => !flow.schema || b.schema <= flow.schema)
                picked = ok.length ? ok[0].name : ""
                if (!backups.length) err = qsTr("No backups there. Check the bucket and folder.")
                else step = "pick"
            })
        })
    }
    function start(discard) {
        busy = true; err = ""; vaultMismatch = ""
        const body = Object.assign(storage.value(), { key: key.text.trim(), name: picked })
        if (discard) body.discard_credentials = true // (blank the sealed credentials: the Owner confirmed the restore itself)
        else {
            const vk = vaultFileText !== "" ? vaultFileText : vaultKey.text.trim()
            if (vk !== "")
                body.vault_key = vk // (archives made after the vault key: the server checks it against the archive's)
        }
        callConfirmed("POST", "/restore", body, qsTr("Restore from backup"), (e) => {
            busy = false
            if (e) {
                // the vault key the server refused: its words name both key ids (canvas K)
                if (/vault key/i.test(e)) { vaultMismatch = e; step = "vaultMismatch"; return }
                err = e
                return
            }
            job = { phase: "downloading", done: 0, total: 0 }
            step = "progress"
            poll.start()
        })
    }
    function fmtSize(n) {
        return n >= 1e9 ? (n / 1e9).toLocaleString(Qt.locale(), 'f', 1) + " GB" : n >= 1e6 ? (n / 1e6).toLocaleString(Qt.locale(), 'f', 1) + " MB"
             : Math.max(1, Math.round(n / 1e3)) + " KB"
    }
    Timer {
        id: poll
        interval: 600
        repeat: true
        onTriggered: flow.call("GET", "/restore", null, (e, r) => {
            const j = r && r.job
            if (!e && j && j.kind === "restore" && j.phase !== "done") {
                flow.job = j
                if (j.phase === "restarting") flow.sawRestart = true
                if (j.phase === "failed") {
                    poll.stop()
                    // the vault gate fires in the restore job, after POST /restore answered: the
                    // server's refusal names both key ids, so it gets the canvas-K screen like the
                    // synchronous refusal does
                    if (/vault key/i.test(j.error)) { flow.vaultMismatch = j.error; flow.step = "vaultMismatch" }
                    else { flow.err = j.error; flow.step = "pick" }
                }
                return
            }
            if (!flow.sawRestart) return
            // restarted: it answers again, and holds the restored data
            flow.call("GET", "/backup", null, (e2, b) => {
                if (e2 || b.empty) return
                poll.stop()
                // (the restore reset the server's devices: the token this app held for it is
                // void — drop it before connecting, so the claim gate asks again)
                backend.resetDeviceToken(flow.baseUrl)
                flow.step = "done"
                flow.restored(flow.job ? flow.job.result : {})
            })
        })
    }

    // ---- where the backups are ----
    ColumnLayout {
        visible: flow.step === "storage"
        Layout.fillWidth: true
        spacing: 8
        StorageFields { id: storage; objectName: flow.objectName + "Storage"; Layout.fillWidth: true; onSubmitted: flow.find() }
        FieldLabel { text: qsTr("Backup key") }
        Field {
            id: key
            objectName: flow.objectName + "Key"
            Layout.fillWidth: true
            placeholderText: "sbk1-…"
            font.family: Ui.mono
            echoMode: showKey.checked ? TextInput.Normal : TextInput.Password
            onAccepted: flow.find()
            IconButton {
                id: showKey
                property bool checked: false
                anchors.right: parent.right; anchors.rightMargin: 3; anchors.verticalCenter: parent.verticalCenter
                icon: checked ? "eye-off" : "eye"; iconSize: 14
                tip: checked ? qsTr("Hide") : qsTr("Show")
                onClicked: checked = !checked
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("The key you saved when you turned backups on. Without it the backups can't be opened.")
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
        }
        FieldLabel { text: qsTr("Vault key") }
        Field {
            id: vaultKey
            objectName: flow.objectName + "VaultKey"
            Layout.fillWidth: true
            placeholderText: qsTr("only for backups made after the vault key existed")
            font.family: Ui.mono
            echoMode: TextInput.Password
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            PrimaryButton {
                objectName: flow.objectName + "SbvkLoad"
                quiet: true
                text: qsTr("Load .sbvk file…")
                icon: "folder"
                onClicked: sbvkDialog.open()
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                visible: flow.vaultFile !== ""
                color: Ui.ok
                font.pixelSize: Ui.fontSmall
                text: qsTr("Loaded: %1").arg(flow.vaultFile)
            }
            IconButton {
                visible: flow.vaultFile !== ""
                icon: "x"; iconSize: 14
                tip: qsTr("Forget the loaded file")
                onClicked: { flow.vaultFile = ""; flow.vaultFileText = "" }
            }
        }
        FileDialog {
            id: sbvkDialog
            objectName: flow.objectName + "SbvkDialog"
            title: qsTr("Load the vault key")
            fileMode: FileDialog.OpenFile
            nameFilters: [qsTr("Vault key (*.sbvk)"), qsTr("All files (*)")]
            // (Qt 6's FileDialog: selectedFile — the Qt 5 dialog's fileUrl/fileName don't exist
            //  here, and reading them threw before anything loaded)
            onAccepted: {
                const url = String(sbvkDialog.selectedFile)
                const text = backend.readTextFile(url)
                if (text === "") {
                    flow.err = qsTr("That file could not be read.")
                    return
                }
                flow.vaultFileText = text
                flow.vaultFile = decodeURIComponent(url.split("/").pop())
                flow.err = ""
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Backups made after the server's vault key existed ask for it: load the .sbvk file you exported (Settings → Security), or type the key. The server refuses a missing or mismatched key before swapping anything in.")
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
        }
        PrimaryButton { Layout.topMargin: 4; text: qsTr("Find backups"); icon: "search"; busy: flow.busy; onClicked: flow.find() }
    }

    // ---- pick one ----
    ColumnLayout {
        visible: flow.step === "pick"
        Layout.fillWidth: true
        spacing: 6
        Text {
            textFormat: Text.PlainText
            text: flow.backups.length === 1 ? qsTr("One backup") : qsTr("%1 backups, newest first").arg(flow.backups.length)
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
        }
        Repeater {
            model: flow.step === "pick" ? flow.backups : []
            Rectangle {
                id: brow
                required property var modelData
                required property int index
                readonly property bool newer: flow.schema > 0 && modelData.schema > flow.schema
                readonly property bool chosen: flow.picked === modelData.name
                Layout.fillWidth: true
                implicitHeight: 48
                radius: Math.max(Ui.radius, 8)
                opacity: newer ? 0.55 : 1
                color: chosen ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.08) : bh.hovered && !newer ? Ui.surface : "transparent"
                border.color: chosen ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.6) : Ui.line
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                HoverHandler { id: bh; cursorShape: brow.newer ? Qt.ArrowCursor : Qt.PointingHandCursor }
                TapHandler { enabled: !brow.newer; onTapped: flow.picked = brow.modelData.name }
                KeyPress { corner: brow.radius; enabled: !brow.newer; onPressed: flow.picked = brow.modelData.name }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14; anchors.rightMargin: 14
                    spacing: 12
                    Rectangle {
                        width: 16; height: 16; radius: 8
                        color: brow.chosen ? Ui.accent : "transparent"
                        border.color: brow.chosen ? Ui.accent : Ui.muted
                        border.width: 1.5
                        Rectangle { anchors.centerIn: parent; visible: brow.chosen; width: 6; height: 6; radius: 3; color: Ui.accentText }
                    }
                    Column {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            textFormat: Text.PlainText
                            text: { const d = new Date(brow.modelData.created); return d.toLocaleDateString(Qt.locale(), "dddd d MMMM yyyy") + "  ·  " + d.toLocaleTimeString(Qt.locale(), Locale.ShortFormat) }
                            color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: brow.newer ? qsTr("Made by a newer Switchboard (%1): update this server to restore it").arg(brow.modelData.build)
                                             : qsTr("%1 · Switchboard %2").arg(flow.fmtSize(brow.modelData.size)).arg(brow.modelData.build)
                            color: brow.newer ? Ui.warn : Ui.muted; font.pixelSize: Ui.fontSmall + 1
                        }
                    }
                    Chip { visible: brow.index === 0 && !brow.newer; text: qsTr("latest"); tint: Ui.accent; filled: true }
                }
            }
        }
        RowLayout {
            Layout.topMargin: 6
            spacing: 10
            PrimaryButton { text: qsTr("Restore this backup"); icon: "archive-restore"; enabled: flow.picked !== ""; busy: flow.busy; onClicked: flow.start(false) }
            PrimaryButton { text: qsTr("Back"); quiet: true; onClicked: { flow.step = "storage"; flow.err = "" } }
        }
    }

    // ---- the vault key the server refused (canvas K): nothing changed; pick another file,
    // or restore without the sealed credentials (the Owner confirmed the restore itself) ----
    ColumnLayout {
        visible: flow.step === "vaultMismatch"
        Layout.fillWidth: true
        spacing: 10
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
                    text: qsTr("That vault key doesn't open this backup")
                    color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("The restore stopped before changing anything. Check which .sbvk file belongs to this server.")
                    color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                }
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: flow.vaultMismatch
            color: Ui.warn; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Pick the file exported after the last vault key rotation, or download it again from the old server. If that key is lost, you can restore without credentials: chats, projects and settings come back, but provider keys, Git tokens, MCP sign-ins and project secrets are blanked and must be entered again.")
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
        }
        RowLayout {
            Layout.topMargin: 4
            spacing: 10
            PrimaryButton {
                objectName: "vaultChooseAnother"
                text: qsTr("Change the vault key…"); icon: "key-round"
                onClicked: { flow.step = "storage"; flow.err = ""; vaultKey.forceActiveFocus() }
            }
            ConfirmButton {
                objectName: "vaultDiscard"
                text: qsTr("Restore without credentials…")
                confirmText: qsTr("Blank the stored keys?")
                enabled: flow.picked !== ""
                onConfirmed: flow.start(true)
            }
            Item { Layout.fillWidth: true }
            PrimaryButton { text: qsTr("Back"); quiet: true; flat: true; onClicked: { flow.step = "pick"; flow.vaultMismatch = "" } }
        }
    }

    // ---- restoring ----
    ColumnLayout {
        visible: flow.step === "progress" || flow.step === "done"
        Layout.fillWidth: true
        spacing: 10
        readonly property var phases: [
            { key: "downloading", text: qsTr("Downloading, decrypting and checking every file") },
            { key: "restarting", text: qsTr("Starting the server with the restored data") }
        ]
        Repeater {
            model: parent.phases
            RowLayout {
                id: ph
                required property var modelData
                required property int index
                readonly property int at: !flow.job ? 0 : flow.step === "done" ? 2 : flow.job.phase === "restarting" ? 1 : 0
                readonly property int state_: index < at ? 2 : index === at ? 1 : 0
                spacing: 10
                opacity: state_ === 0 ? 0.45 : 1
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                Item {
                    width: 16; height: 16
                    Spinner { anchors.centerIn: parent; running: ph.state_ === 1; size: 14 }
                    CheckMark { anchors.centerIn: parent; shown: ph.state_ === 2; tint: Ui.ok }
                    Rectangle { anchors.centerIn: parent; visible: ph.state_ === 0; width: 6; height: 6; radius: 3; color: Ui.muted }
                }
                // (one pass: each file is checked against the manifest as it arrives)
                Text { textFormat: Text.PlainText; text: ph.modelData.text; color: Ui.text; font.pixelSize: Ui.fontBody }
            }
        }
        Rectangle { // progress of the download
            Layout.fillWidth: true
            Layout.topMargin: 2
            height: 6; radius: 3
            color: Ui.selection
            Rectangle {
                height: parent.height; radius: 3
                color: flow.step === "done" ? Ui.ok : Ui.accent
                width: parent.width * (flow.step === "done" || (flow.job && flow.job.phase === "restarting") ? 1
                                      : flow.job && flow.job.total > 0 ? Math.min(1, flow.job.done / flow.job.total) : 0.04)
                Behavior on width { NumberAnimation { duration: 500; easing.type: Easing.OutCubic } }
                Behavior on color { ColorAnimation { duration: Ui.normal } }
            }
        }
        Text {
            textFormat: Text.PlainText
            text: flow.step === "done" ? qsTr("Restored. Chats come back stopped and start again from their branches when you message them; project images rebuild on first use.")
                : flow.job && flow.job.total > 0 ? qsTr("%1 of %2").arg(flow.fmtSize(flow.job.done)).arg(flow.fmtSize(flow.job.total)) : qsTr("Starting…")
            Layout.fillWidth: true
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
        }
    }

    Text {
        textFormat: Text.PlainText
        visible: flow.err !== ""
        Layout.fillWidth: true
        text: flow.err
        color: Ui.bad; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
}
