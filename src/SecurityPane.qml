import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts

// Settings → Security: what the server needs of devices, and the Owner's controls over it
// (switchboard-core: docs/site/reference/client-contract.md, "Device auth"; canvas C+I).
// The status card says the mode and this device's place in it; then devices (revoke), the
// pairing codes an Owner hands out, the confirmations waiting (answered on the device that
// raised them — never its own), machine tokens (90 days, rotated here), the vault key (its
// state, export as a .sbvk file, rotation) and the audit log every one of them lands in.
ColumnLayout {
    id: pane
    objectName: "securityPane"
    spacing: 28
    property string err: ""
    property bool busy: false
    property string newToken: ""      // a machine token, shown once after rotating
    property string newTokenMachine: ""
    property string infoMsg: ""       // the vault rotation's next step (export the new key)
    property string claimSecret: ""
    property string pairScopePick: "owner"

    // (loaded when the tab opens — Settings.loadTab(12) — not at every launch: the pages are
    // all made at start, and an owner-only read against a gated or old server is wasted)

    function fmtDate(ms) {
        if (!ms) return "—"
        return Qt.formatDateTime(new Date(ms), "d MMM yyyy, HH:mm")
    }
    function deviceName(id) {
        if (id === backend.deviceId) return qsTr("this device")
        if (id === "") return qsTr("the bootstrap secret")
        if (id === "secret") return qsTr("the bootstrap secret") // (the audit's actor for a confirmation raised with the secret)
        for (const d of backend.securityDevices)
            if (d.id === id) return d.name || id
        return id
    }
    function actionText(a) {
        const map = ({
            "claim": qsTr("claimed the server"), "pair": qsTr("paired"), "revoke": qsTr("revoked a device"),
            "confirm_issue": qsTr("confirmed a change"), "confirm_answer": qsTr("answered a confirmation"),
            "confirm_cancel": qsTr("cancelled a confirmation"), "auth": qsTr("changed the security mode"),
            "pair_code": qsTr("generated a pairing code"), "device_update": qsTr("renamed or rescoped a device"),
            "machine": qsTr("rotated a machine token"), "vault": qsTr("changed the vault key"),
            "unpaired_optional": qsTr("unpaired request (optional mode)"),
            "unpaired_grace": qsTr("unpaired request (grace)")
        })
        return map[a] || a
    }
    // the audit's outcome word, in the app's words (the server's own detail for anything unseen)
    function outcomeText(o) {
        const map = ({
            "ok": qsTr("done"), "denied": qsTr("denied"), "approved": qsTr("approved"), "served": qsTr("served"),
            "minted": qsTr("new secret minted"), "rotated": qsTr("rotated")
        })
        if (map[o] !== undefined)
            return map[o]
        if (o.startsWith("refused"))
            return qsTr("refused: %1").arg(o.slice("refused".length).replace(/^[ (]+/, ""))
        return o
    }
    readonly property int daysLeft: {
        const until = backend.graceUntil
        if (until <= 0) return 0
        return Math.max(0, Math.ceil((until - (Date.now() + backend.clockOffset)) / 86400000))
    }

    // ===== the status card =====
    SettingsSection {
        title: qsTr("This server")
        description: qsTr("Every device that talks to this server is paired; the routes that hand over the server or its secrets need an Owner, and the riskiest a confirmation.")
        SettingsCard {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Icon { name: backend.securityMode === "enforced" ? "shield-check" : "lock"; size: 20; color: backend.securityMode === "enforced" ? Ui.ok : Ui.warn }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody
                        font.weight: Font.DemiBold
                        text: backend.securityMode === "enforced" ? qsTr("Enforced")
                            : backend.securityMode === "grace" ? qsTr("Grace period — %1 day(s) left").arg(pane.daysLeft)
                            : backend.securityMode === "locked" ? qsTr("Locked — no device yet")
                            : qsTr("Optional — not claimed yet")
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        text: backend.securityMode === "enforced" ? qsTr("Every request must come from a paired device.")
                            : backend.securityMode === "grace" ? qsTr("Devices that haven't paired are still served until %1, then every request must be paired.").arg(pane.fmtDate(backend.graceUntil))
                            : backend.securityMode === "locked" ? qsTr("The server answers nothing until its first device claims it with the bootstrap secret.")
                            : qsTr("Unpaired requests are served and logged, until the server is claimed — then a 14-day grace starts.")
                    }
                }
                ConfirmButton {
                    visible: backend.deviceScope === "owner" && ((backend.securityMode === "grace" && !backend.graceExpired) || backend.securityMode === "optional")
                    objectName: "enforceNow"
                    text: qsTr("Enforce now")
                    confirmText: qsTr("End the grace now?")
                    onConfirmed: backend.enforceSecurity(function (e) { if (e) pane.err = e })
                }
            }
            Rectangle { // this device's place
                Layout.fillWidth: true
                visible: backend.paired
                implicitHeight: row.implicitHeight + 16
                radius: Math.max(Ui.smallRadius, 3)
                color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
                border.width: 1
                border.color: Ui.line
                RowLayout {
                    id: row
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 8
                    Icon { name: "monitor"; size: 15; color: Ui.muted }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: qsTr("This app: %1").arg(backend.deviceName || "—")
                        color: Ui.strong
                        font.pixelSize: Ui.fontSmall
                    }
                    Chip { text: backend.deviceScope === "owner" ? qsTr("Owner") : qsTr("Device"); tint: backend.deviceScope === "owner" ? Ui.accent : Ui.muted; filled: backend.deviceScope === "owner" }
                    PrimaryButton {
                        quiet: true
                        text: qsTr("Sign out")
                        onClicked: backend.forgetDevice()
                    }
                }
            }
            // an upgraded server nobody claimed: the nudge (the gate's claim form is for a
            // server that refuses everything until claimed)
            ColumnLayout {
                Layout.fillWidth: true
                visible: backend.claimAvailable && !backend.paired
                spacing: 8
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Ui.strong
                    font.pixelSize: Ui.fontSmall
                    font.weight: Font.DemiBold
                    text: qsTr("Claim this server")
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    text: qsTr("This app becomes the first device — the Owner. Enter the bootstrap secret the server printed at its first start (0600 in its data directory).")
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Field {
                        Layout.fillWidth: true
                        echoMode: TextInput.Password
                        placeholderText: "SBO-…"
                        onTextChanged: pane.claimSecret = text
                        Keys.onReturnPressed: if (text.trim() !== "") pane.claim()
                    }
                    PrimaryButton {
                        text: qsTr("Claim")
                        enabled: !pane.busy && pane.claimSecret.trim() !== ""
                        onClicked: pane.claim()
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: pane.err !== ""
                    wrapMode: Text.Wrap
                    color: Ui.bad
                    font.pixelSize: Ui.fontSmall
                    text: pane.err
                }
            }
        }
    }

    function claim() {
        busy = true
        err = ""
        backend.claimServer(claimSecret.trim(), function (e) {
            busy = false
            if (e) err = e
        })
    }

    // ===== devices =====
    SettingsSection {
        title: qsTr("Devices")
        description: qsTr("Every app and machine that talks to this server, and the access it holds. Revoking signs it out at once: its stream closes, the confirmations it issued end.")
        SettingsCard {
            padding: 0
            spacing: 0
            Repeater {
                model: backend.securityDevices
                delegate: ColumnLayout {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    spacing: 0
                    Rectangle { visible: index > 0; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        Layout.topMargin: 12
                        Layout.bottomMargin: 12
                        spacing: 10
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            RowLayout {
                                spacing: 6
                                Text {
                                    textFormat: Text.PlainText
                                    text: modelData.name || modelData.id
                                    color: modelData.revoked_at ? Ui.muted : Ui.strong
                                    font.pixelSize: Ui.fontBody
                                    font.weight: Font.DemiBold
                                    font.strikeout: !!modelData.revoked_at
                                }
                                Chip {
                                    text: modelData.scope === "owner" ? qsTr("Owner") : qsTr("Device")
                                    tint: modelData.scope === "owner" ? Ui.accent : Ui.muted
                                    filled: modelData.scope === "owner"
                                }
                                Chip {
                                    visible: modelData.id === backend.deviceId
                                    text: qsTr("this device")
                                    tint: Ui.ok
                                }
                            }
                            Text {
                                textFormat: Text.PlainText
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                                text: modelData.revoked_at ? qsTr("Revoked %1").arg(pane.fmtDate(modelData.revoked_at))
                                    : qsTr("Paired %1 · last seen %2").arg(pane.fmtDate(modelData.created)).arg(pane.fmtDate(modelData.last_seen))
                            }
                        }
                        ConfirmButton {
                            visible: !modelData.revoked_at
                            text: qsTr("Revoke")
                            confirmText: qsTr("Revoke %1?").arg(modelData.name || modelData.id)
                            onConfirmed: backend.requestConfirmed("POST", "/auth/devices/" + modelData.id + "/revoke", {},
                                qsTr("Revoke %1").arg(modelData.name || modelData.id),
                                function (e) {
                                    if (e) { pane.err = e; return }
                                    if (modelData.id === backend.deviceId) backend.forgetDevice()
                                    backend.refresh()
                                })
                        }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.bottomMargin: 12
                visible: backend.securityDevices.length === 0
                wrapMode: Text.Wrap
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                text: qsTr("No devices yet — the server refuses everything until its first device claims it.")
            }
        }
    }

    // ===== add a device =====
    SettingsSection {
        title: qsTr("Add a device")
        description: qsTr("A single-use code, valid for ten minutes. The device pairs itself with the access chosen here — it can't ask for more.")
        SettingsCard {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Segmented {
                    objectName: "pairScope"
                    options: [{ key: "owner", label: qsTr("Owner") }, { key: "device", label: qsTr("Device") }]
                    current: pane.pairScopePick
                    tints: ({ owner: Ui.accent })
                    onPicked: (k) => pane.pairScopePick = k
                }
                Item { Layout.fillWidth: true }
                PrimaryButton {
                    objectName: "createPairCode"
                    text: qsTr("Create code")
                    enabled: !pane.busy
                    onClicked: {
                        pane.busy = true
                        backend.createPairCode(pane.pairScopePick, function (e, code) {
                            pane.busy = false
                            if (e) pane.err = e
                        })
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                visible: backend.pairCode.code !== undefined
                spacing: 6
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: codeRow.implicitHeight + 16
                    radius: Math.max(Ui.smallRadius, 3)
                    color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.08)
                    border.width: 1
                    border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.38)
                    RowLayout {
                        id: codeRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 10
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: backend.pairCode.code || ""
                            color: Ui.strong
                            font.pixelSize: Ui.fontTitle
                            font.weight: Font.DemiBold
                            font.family: "monospace"
                        }
                        CopyButton {
                            objectName: "pairCodeCopy"
                            text: backend.pairCode.code || ""
                            labelled: true
                        }
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    text: qsTr("%1 access · expires %2. Shown here only until it expires or is replaced.").arg(backend.pairCode.scope === "owner" ? qsTr("Owner") : qsTr("Device")).arg(pane.fmtDate(backend.pairCode.expires_at))
                }
            }
        }
    }

    // ===== confirmations =====
    SettingsSection {
        title: qsTr("Confirmations")
        description: qsTr("The riskiest changes wait for a confirmation: the bootstrap secret, or a card another Owner device answers. This device never answers its own.")
        SettingsCard {
            padding: 0
            spacing: 0
            visible: backend.securityConfirmations.length > 0
            Repeater {
                model: backend.securityConfirmations
                delegate: ColumnLayout {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    spacing: 0
                    Rectangle { visible: index > 0; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        Layout.topMargin: 12
                        Layout.bottomMargin: 12
                        spacing: 10
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: modelData.purpose || (modelData.method + " " + modelData.path)
                                color: Ui.strong
                                font.pixelSize: Ui.fontBody
                                font.weight: Font.DemiBold
                            }
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                elide: Text.ElideMiddle
                                text: modelData.method + " " + modelData.path
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                                font.family: "monospace"
                            }
                            Text {
                                textFormat: Text.PlainText
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                                text: qsTr("Raised by %1 · %2").arg(pane.deviceName(modelData.device_id)).arg(pane.fmtDate(modelData.created))
                            }
                        }
                        Chip {
                            text: modelData.status || ""
                            tint: modelData.status === "pending" ? Ui.warn
                                : modelData.status === "approved" ? Ui.ok
                                : modelData.status === "denied" ? Ui.bad : Ui.muted
                            filled: modelData.status === "pending"
                        }
                        RowLayout {
                            visible: modelData.status === "pending"
                            spacing: 8
                            // a card this device raised (or one raised with the secret): it waits,
                            // or it is cancelled — never answered here
                            PrimaryButton {
                                visible: modelData.device_id === backend.deviceId || modelData.device_id === ""
                                quiet: true
                                text: qsTr("Cancel")
                                onClicked: backend.cancelConfirmation(modelData.id, function (e) { if (e) pane.err = e })
                            }
                            PrimaryButton {
                                visible: modelData.device_id !== backend.deviceId && modelData.device_id !== ""
                                text: qsTr("Approve")
                                onClicked: backend.answerConfirmation(modelData.id, true, function (e) { if (e) pane.err = e })
                            }
                            PrimaryButton {
                                visible: modelData.device_id !== backend.deviceId && modelData.device_id !== ""
                                quiet: true
                                tone: Ui.bad
                                text: qsTr("Deny")
                                onClicked: backend.answerConfirmation(modelData.id, false, function (e) { if (e) pane.err = e })
                            }
                        }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: 12
                Layout.bottomMargin: 12
                visible: backend.securityConfirmations.length === 0
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                text: qsTr("No confirmations — the waiting ones show here, newest first.")
            }
        }
    }

    // ===== machine tokens =====
    SettingsSection {
        title: qsTr("Machine tokens")
        description: qsTr("A machine's token lives 90 days. Rotating ends the old one at once: the new one has to be put on the machine by hand (its token file), or the machine re-enrolled. Until then the machine waits with its work intact.")
        SettingsCard {
            padding: 0
            spacing: 0
            visible: backend.machines.length > 0
            Repeater {
                model: backend.machines
                delegate: ColumnLayout {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    spacing: 0
                    Rectangle { visible: index > 0; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        Layout.topMargin: 12
                        Layout.bottomMargin: 12
                        spacing: 10
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                textFormat: Text.PlainText
                                text: modelData.name || modelData.id
                                color: Ui.strong
                                font.pixelSize: Ui.fontBody
                                font.weight: Font.DemiBold
                            }
                            Text {
                                textFormat: Text.PlainText
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                                text: modelData.token_issued ? qsTr("Token issued %1").arg(pane.fmtDate(modelData.token_issued))
                                    : qsTr("Token age unknown — rotating starts its 90 days")
                            }
                        }
                        PrimaryButton {
                            quiet: true
                            text: qsTr("Rotate")
                            enabled: !pane.busy
                            onClicked: {
                                pane.busy = true
                                pane.newToken = ""
                                backend.rotateMachineToken(modelData.id, function (e, token) {
                                    pane.busy = false
                                    if (e) { pane.err = e; return }
                                    pane.newTokenMachine = modelData.name || modelData.id
                                    pane.newToken = token
                                })
                            }
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        Layout.bottomMargin: 12
                        visible: pane.newToken !== "" && pane.newTokenMachine === (modelData.name || modelData.id)
                        spacing: 6
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            color: Ui.warn
                            font.pixelSize: Ui.fontSmall
                            text: qsTr("Shown once: put this token on %1 now — the old one ended when you rotated. The machine waits with its work until it has one.").arg(pane.newTokenMachine)
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Field {
                                Layout.fillWidth: true
                                readOnly: true
                                text: pane.newToken
                            }
                            CopyButton {
                                objectName: "machineTokenCopy"
                                text: pane.newToken
                                labelled: true
                            }
                        }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: 12
                Layout.bottomMargin: 12
                visible: backend.machines.length === 0
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                text: qsTr("No machines yet.")
            }
        }
    }

    // ===== the vault key =====
    SettingsSection {
        title: qsTr("Vault key")
        description: qsTr("The server's vault key, kept apart from backups: exports and restores are gated on it. Rotate it when a key may have leaked; old keys stay for decrypting old backups.")
        SettingsCard {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Icon { name: "key-round"; size: 20; color: Ui.accent }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody
                        font.weight: Font.DemiBold
                        text: backend.vaultStatus.key_id ? qsTr("Key %1").arg(backend.vaultStatus.key_id) : qsTr("No vault key yet")
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        text: backend.vaultStatus.exported_at ? qsTr("Exported %1 · %2 old key(s) kept").arg(pane.fmtDate(backend.vaultStatus.exported_at)).arg(backend.vaultStatus.old_keys || 0)
                            : qsTr("Never exported. Export it and keep the file apart from your backups.")
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                PrimaryButton {
                    quiet: true
                    objectName: "vaultExport"
                    text: qsTr("Export key file…")
                    enabled: !pane.busy && backend.vaultStatus.key_id !== undefined
                    onClicked: vaultSaveDialog.open()
                }
                ConfirmButton {
                    objectName: "vaultRotate"
                    text: qsTr("Rotate key…")
                    confirmText: qsTr("Rotate? Old backups need the old keys.")
                    onConfirmed: {
                        pane.busy = true
                        backend.requestConfirmed("POST", "/vault/rotate", {}, qsTr("Rotate the vault key"), function (e, data) {
                            pane.busy = false
                            if (e) { pane.err = e; return }
                            backend.loadSecurityData()
                            // the new key leaves the server only through the export: say so
                            pane.infoMsg = qsTr("Rotated to %1 — export the key file now to keep the new key.").arg(data.key_id || "")
                        })
                    }
                }
                Item { Layout.fillWidth: true }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: pane.infoMsg !== ""
                wrapMode: Text.Wrap
                color: Ui.warn
                font.pixelSize: Ui.fontSmall
                text: pane.infoMsg
            }
        }
    }

    FileDialog {
        id: vaultSaveDialog
        objectName: "vaultSaveDialog"
        title: qsTr("Export the vault key")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "sbvk"
        nameFilters: [qsTr("Vault key (*.sbvk)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DownloadLocation)
        onAccepted: {
            pane.busy = true
            backend.requestConfirmed("POST", "/vault/export", {}, qsTr("Export the vault key"), function (e, data) {
                pane.busy = false
                if (e) { pane.err = e; return }
                const res = backend.saveTextFile(selectedFile.toString(), JSON.stringify(data, null, 2))
                if (res.ok) backend.toast(qsTr("Vault key saved to %1").arg(res.path))
                else pane.err = qsTr("The file could not be written.")
            })
        }
    }

    // ===== the audit log =====
    SettingsSection {
        title: qsTr("Audit log")
        description: qsTr("Every pairing, revocation, confirmation and unpaired request, newest first.")
        SettingsCard {
            padding: 0
            spacing: 0
            Repeater {
                model: backend.securityAudit
                delegate: ColumnLayout {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    spacing: 0
                    Rectangle { visible: index > 0; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        Layout.topMargin: 8
                        Layout.bottomMargin: 8
                        spacing: 10
                        Text {
                            textFormat: Text.PlainText
                            Layout.preferredWidth: 130
                            text: pane.fmtDate(modelData.ts)
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: {
                                const a = modelData.action || ""
                                let s = pane.actionText(a)
                                if (modelData.target && (a.startsWith("confirm") || a === "revoke" || a === "auth"
                                    || a === "pair_code" || a === "machine" || a === "vault"))
                                    s += " · " + modelData.target
                                else if (modelData.target && a === "device_update")
                                    s += " · " + pane.deviceName(modelData.target)
                                return s
                            }
                            color: Ui.strong
                            font.pixelSize: Ui.fontSmall
                        }
                        Text {
                            textFormat: Text.PlainText
                            // (an empty actor is the server's own doing — bootstrap minting, a
                            //  refused pair from an unpaired caller — not the secret's; the
                            //  confirmation list's empty raiser really is the secret)
                            text: modelData.device_id === "" ? qsTr("the server") : pane.deviceName(modelData.device_id)
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                        }
                        Chip {
                            text: pane.outcomeText(modelData.outcome || "")
                            tint: (modelData.outcome || "").startsWith("denied") || (modelData.outcome || "").startsWith("refused") ? Ui.bad
                                : modelData.outcome === "ok" || modelData.outcome === "served" ? Ui.ok : Ui.muted
                        }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: 12
                Layout.bottomMargin: 12
                visible: backend.securityAudit.length === 0
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                text: qsTr("Nothing logged yet.")
            }
        }
    }
}