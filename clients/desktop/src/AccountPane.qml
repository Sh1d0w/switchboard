import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → My account: who you are on this server, where you're signed in, your password,
// your second factor, and personal access tokens for scripts (sbctl, CI). Sign out ends this
// app's session; the token was only ever in its memory.
ColumnLayout {
    id: pane
    spacing: 28
    property string err: ""
    property string note: ""
    property var sessions: []
    property var tokens: []
    property string newToken: ""
    property bool settingUp: false // the second factor's setup is open

    function load() {
        err = ""; note = ""
        backend.loadServer()
        backend.request("GET", "/me/sessions", null, (e, r) => { if (e) pane.err = e; else pane.sessions = r || [] })
        backend.request("GET", "/me/tokens", null, (e, r) => { if (e) pane.err = e; else pane.tokens = r || [] })
    }
    function kindName(k) { return ({ desktop: qsTr("Desktop app"), phone: qsTr("Phone"), cli: qsTr("Command line") })[k] || k }

    // ---- who ----
    SettingsCard {
        padding: 20
        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            IconTile { size: 48; icon: "user" }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Text { textFormat: Text.PlainText; text: backend.user.display || backend.user.name || ""; color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: "@" + (backend.user.name || "") + " · " + (backend.user.admin ? qsTr("Admin") : qsTr("Member"))
                    color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                }
            }
            PrimaryButton { objectName: "signOut"; quiet: true; icon: "log-out"; text: qsTr("Sign out"); onClicked: backend.signOut() }
        }
    }

    // ---- sessions ----
    SettingsSection {
        title: qsTr("Where you're signed in")
        description: qsTr("Every app that signed in as you. Signing one out ends it at once.")
        SettingsCard {
            padding: 0
            spacing: 0
            Repeater {
                model: pane.sessions
                SettingsListRow {
                    required property var modelData
                    required property int index
                    divider: index > 0
                    leadingWidth: 34
                    leading: IconTile { icon: modelData.kind === "phone" ? "smartphone" : modelData.kind === "cli" ? "terminal" : "laptop"; tint: modelData.current ? Ui.ok : Ui.accent }
                    title: modelData.device || pane.kindName(modelData.kind)
                    subtitle: pane.kindName(modelData.kind) + " · " + qsTr("last used %1").arg(Ui.ago(modelData.last_used)) + " · " + qsTr("ends %1").arg(Ui.day(modelData.expires))
                    badges: Chip { visible: !!modelData.current; text: qsTr("This app"); tint: Ui.ok }
                    actionsWidth: 110
                    actions: PrimaryButton {
                        quiet: true; flat: true
                        text: qsTr("Sign out")
                        onClicked: modelData.current ? backend.signOut()
                                   : backend.request("DELETE", "/me/sessions/" + modelData.id, null, (e) => { pane.err = e || ""; pane.load() })
                    }
                }
            }
        }
    }

    // ---- password ----
    SettingsSection {
        title: qsTr("Password")
        description: qsTr("Changing it signs you out everywhere else.")
        SettingsCard {
            spacing: 8
            GridLayout {
                Layout.fillWidth: true
                columns: 3
                columnSpacing: 10
                rowSpacing: 4
                FieldLabel { text: qsTr("Current password") }
                FieldLabel { text: qsTr("New password") }
                FieldLabel { text: qsTr("The new one again") }
                Field { id: oldPw; Layout.fillWidth: true; echoMode: TextInput.Password }
                Field { id: newPw; Layout.fillWidth: true; echoMode: TextInput.Password }
                Field { id: newPw2; Layout.fillWidth: true; echoMode: TextInput.Password; onAccepted: pwSave.clicked() }
            }
            RowLayout {
                Layout.fillWidth: true
                Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("At least 12 characters."); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                PrimaryButton {
                    id: pwSave
                    text: qsTr("Change password")
                    enabled: oldPw.text !== "" && newPw.text !== ""
                    onClicked: {
                        pane.err = ""; pane.note = ""
                        if (newPw.text !== newPw2.text) { pane.err = qsTr("The new passwords don't match."); return }
                        backend.requestStatus("PUT", "/me/password", { old: oldPw.text, new: newPw.text }, (status, e, data) => {
                            if (e) { pane.err = Ui.accountError(status, e, data); return }
                            oldPw.text = newPw.text = newPw2.text = ""
                            pane.note = qsTr("Password changed. Your other sessions were signed out.")
                            pane.load()
                        })
                    }
                }
            }
        }
    }

    // ---- second factor ----
    SettingsSection {
        title: qsTr("Second factor")
        description: qsTr("A code from an authenticator app when you sign in, as well as your password. Admins need one.")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: backend.user.totp ? qsTr("On") : qsTr("Off")
                description: backend.user.totp ? qsTr("Signing in asks for a code from your authenticator app.")
                           : qsTr("Set it up with Aegis, 2FAS, Google Authenticator, 1Password or any TOTP app.")
                controlWidth: 200
                Chip { visible: !!backend.user.totp; icon: "shield-check"; text: qsTr("Protected"); tint: Ui.ok; implicitHeight: 24 }
                ConfirmButton {
                    visible: !!backend.user.totp
                    text: qsTr("Remove")
                    onConfirmed: backend.request("DELETE", "/me/totp", null, (e) => { pane.err = e || ""; backend.loadServer() })
                }
                PrimaryButton {
                    visible: !backend.user.totp && !pane.settingUp
                    text: qsTr("Set up")
                    onClicked: { pane.settingUp = true; totpSetup.start() }
                }
                below: TotpSetup {
                    id: totpSetup
                    visible: pane.settingUp && !backend.user.totp
                    Layout.fillWidth: true
                    onDone: { pane.settingUp = false; backend.loadServer(); pane.note = qsTr("Your second factor is on.") }
                }
            }
        }
    }

    // ---- personal access tokens ----
    SettingsSection {
        title: qsTr("Access tokens")
        description: qsTr("For scripts and tools (sbctl, CI) that call the server as you. A token can't manage your account; a read-only one changes nothing.")
        SecretCard {
            title: qsTr("Your new token. Copy it now: it's shown only once.")
            value: pane.newToken
            note: qsTr("Use it as Authorization: Bearer <token>, or with sbctl (SB_TOKEN).")
            onDone: pane.newToken = ""
        }
        SettingsCard {
            padding: 0
            spacing: 0
            Repeater {
                model: pane.tokens
                SettingsListRow {
                    required property var modelData
                    required property int index
                    divider: index > 0
                    leadingWidth: 34
                    leading: IconTile { icon: "key-round" }
                    title: modelData.name
                    subtitle: qsTr("last used %1").arg(Ui.ago(modelData.last_used)) + " · " + qsTr("ends %1").arg(Ui.day(modelData.expires))
                    badges: Chip { visible: !!modelData.read_only; text: qsTr("Read-only"); tint: Ui.muted }
                    actionsWidth: 120
                    actions: ConfirmButton {
                        text: qsTr("Revoke")
                        onConfirmed: backend.request("DELETE", "/me/tokens/" + modelData.id, null, (e) => { pane.err = e || ""; pane.load() })
                    }
                }
            }
            SettingRow {
                divider: pane.tokens.length > 0
                title: qsTr("New token")
                description: qsTr("Name it after what will use it.")
                controlWidth: 420
                Field { id: tokName; objectName: "tokenName"; Layout.fillWidth: true; placeholderText: qsTr("e.g. CI on GitHub") }
                Field { id: tokDays; objectName: "tokenDays"; Layout.preferredWidth: 64; text: "30"; horizontalAlignment: TextInput.AlignHCenter; validator: IntValidator { bottom: 1; top: 365 } }
                Text { textFormat: Text.PlainText; text: qsTr("days"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                below: RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    MiniSwitch { id: tokRo; objectName: "tokenReadOnly"; onToggled: (on) => checked = on }
                    Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("Read-only"); color: Ui.text; font.pixelSize: Ui.fontSmall + 1 }
                    PrimaryButton {
                        objectName: "tokenCreate"
                        text: qsTr("Create token")
                        enabled: tokName.text.trim() !== "" && Number(tokDays.text) > 0
                        onClicked: backend.request("POST", "/me/tokens", { name: tokName.text.trim(), days: Number(tokDays.text), read_only: tokRo.checked }, (e, r) => {
                            pane.err = e || ""
                            if (e) return
                            pane.newToken = r.token
                            tokName.text = ""
                            pane.load()
                        })
                    }
                }
            }
        }
    }

    SettingsCard {
        visible: pane.note !== ""
        tone: Ui.ok
        RowLayout {
            Layout.fillWidth: true
            Icon { name: "circle-check"; size: 15; color: Ui.ok }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: pane.note; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
            IconButton { icon: "x"; iconSize: 14; implicitWidth: 22; implicitHeight: 22; tip: qsTr("Dismiss"); onClicked: pane.note = "" }
        }
    }
    ErrorBanner { text: pane.err; onDismissed: pane.err = "" }
}
