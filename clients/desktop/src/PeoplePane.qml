import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → People (admins): who has an account, invitations, and how long sign-ins last.
// Changes to people ask for the password again (the server's re-auth). A reset gives a
// one-time code to pass on; the person enters it under Use a reset code.
ColumnLayout {
    id: pane
    spacing: 28
    property string err: ""
    property var users: []
    property var invites: []
    property var limits: ({})
    property string code: ""       // an invitation or reset code, shown once
    property string codeTitle: ""
    property string codeNote: ""
    property bool saved: false

    function load() {
        err = ""
        backend.request("GET", "/users", null, (e, r) => { if (e) pane.err = e; else pane.users = r || [] })
        backend.request("GET", "/users/invites", null, (e, r) => { if (e) pane.err = e; else pane.invites = r || [] })
        backend.request("GET", "/settings/sessions", null, (e, r) => {
            if (e) { pane.err = e; return }
            pane.limits = r
            desktopDays.text = r.desktop_days; phoneDays.text = r.phone_days; phoneMax.text = r.phone_max_days
            relock.text = r.relock_minutes; tokenDays.text = r.token_days
        })
    }
    function act(method, path, body, then) {
        err = ""
        backend.request(method, path, body, (e, r) => {
            if (e) pane.err = e
            else if (then) then(r)
            pane.load()
        })
    }
    component DaysField: Field {
        Layout.preferredWidth: 72
        horizontalAlignment: TextInput.AlignHCenter
        validator: IntValidator { bottom: 0; top: 1440 }
        onTextEdited: pane.saved = false
    }
    function nameOf(id) { const u = users.find(u => u.id === id); return u ? (u.display || u.name) : "" }

    // ---- people ----
    SettingsSection {
        title: qsTr("People")
        description: qsTr("Everyone who can sign in to this server. Disabling someone signs them out everywhere and revokes their tokens.")
        SecretCard {
            title: pane.codeTitle
            value: pane.code
            note: pane.codeNote
            onDone: pane.code = ""
        }
        SettingsCard {
            padding: 0
            spacing: 0
            Repeater {
                model: pane.users
                SettingsListRow {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool me: modelData.id === backend.user.id
                    divider: index > 0
                    leadingWidth: 34
                    leading: IconTile { icon: "user"; tint: row.modelData.disabled ? Ui.muted : Ui.accent }
                    title: modelData.display || modelData.name
                    subtitle: "@" + modelData.name + " · " + qsTr("last seen %1").arg(Ui.ago(modelData.last_seen))
                    badges: [
                        Chip { visible: row.me; text: qsTr("You"); tint: Ui.ok },
                        Chip { visible: !!row.modelData.admin; text: qsTr("Admin"); tint: Ui.accent },
                        Chip { visible: !row.modelData.totp; text: qsTr("No second factor"); tint: Ui.warn },
                        Chip { visible: !!row.modelData.disabled; text: qsTr("Disabled"); tint: Ui.bad }
                    ]
                    actionsWidth: 420
                    actions: [
                        PrimaryButton {
                            visible: !row.me
                            quiet: true; flat: true
                            text: row.modelData.disabled ? qsTr("Enable") : qsTr("Disable")
                            onClicked: pane.act("PATCH", "/users/" + row.modelData.id, { disabled: !row.modelData.disabled })
                        },
                        PrimaryButton {
                            visible: !row.me
                            quiet: true; flat: true
                            objectName: "resetPassword-" + row.modelData.name
                            text: qsTr("Reset password")
                            onClicked: pane.act("POST", "/users/" + row.modelData.id + "/reset-password", null, (r) => {
                                pane.codeTitle = qsTr("A reset code for %1. Give it to them: they enter it under Use a reset code when signing in.").arg(row.modelData.display || row.modelData.name)
                                pane.codeNote = qsTr("It works once, for a day. It's shown only now.")
                                pane.code = r.code
                            })
                        },
                        PrimaryButton {
                            visible: !row.me && !!row.modelData.totp
                            quiet: true; flat: true
                            text: qsTr("Reset second factor")
                            onClicked: pane.act("POST", "/users/" + row.modelData.id + "/reset-totp", null)
                        },
                        ConfirmButton {
                            visible: !row.me
                            text: qsTr("Remove")
                            onConfirmed: pane.act("DELETE", "/users/" + row.modelData.id, null)
                        }
                    ]
                }
            }
        }
    }

    // ---- invitations ----
    SettingsSection {
        title: qsTr("Invitations")
        description: qsTr("For now everyone you invite is an admin: they can use and manage the whole server.")
        SettingsCard {
            padding: 0
            spacing: 0
            Repeater {
                model: pane.invites
                SettingsListRow {
                    required property var modelData
                    required property int index
                    divider: index > 0
                    leadingWidth: 34
                    leading: IconTile { icon: modelData.user_id ? "key-round" : "mail" }
                    title: modelData.user_id ? qsTr("Password reset for %1").arg(pane.nameOf(modelData.user_id)) : (modelData.display || qsTr("Invitation"))
                    subtitle: qsTr("made %1 · ends %2").arg(Ui.ago(modelData.created)).arg(Ui.day(modelData.expires))
                    actionsWidth: 120
                    actions: ConfirmButton {
                        text: qsTr("Revoke")
                        onConfirmed: pane.act("DELETE", "/users/invites/" + modelData.id, null)
                    }
                }
            }
            SettingRow {
                divider: pane.invites.length > 0
                title: qsTr("Invite someone")
                description: qsTr("They get a code to enter under Have an invitation? when they sign in, with this server's address.")
                controlWidth: 360
                Field { id: inviteName; objectName: "inviteName"; Layout.fillWidth: true; placeholderText: qsTr("Their name (optional)") }
                PrimaryButton {
                    objectName: "inviteCreate"
                    icon: "plus"
                    text: qsTr("Invite")
                    onClicked: pane.act("POST", "/users/invites", { display: inviteName.text.trim(), admin: true }, (r) => {
                        pane.codeTitle = inviteName.text.trim() ? qsTr("An invitation for %1. Send them this code and the server's address (%2).").arg(inviteName.text.trim()).arg(backend.serverUrl)
                                                                : qsTr("An invitation. Send this code and the server's address (%1).").arg(backend.serverUrl)
                        pane.codeNote = qsTr("It works once, for a week. It's shown only now.")
                        pane.code = r.code
                        inviteName.text = ""
                    })
                }
            }
        }
    }

    // ---- how long sign-ins last ----
    SettingsSection {
        title: qsTr("Sessions")
        description: qsTr("How long a sign-in lasts before the app asks again. Shorter is safer; it applies to new sign-ins.")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow { title: qsTr("Desktop"); description: qsTr("Days a desktop app stays signed in (1 to 90)."); controlWidth: 140; DaysField { id: desktopDays } Text { text: qsTr("days"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 } }
            SettingRow { divider: true; title: qsTr("Phone"); description: qsTr("Days a phone stays signed in since it was last used (1 to 90)."); controlWidth: 140; DaysField { id: phoneDays } Text { text: qsTr("days"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 } }
            SettingRow { divider: true; title: qsTr("Phone at most"); description: qsTr("Days a phone stays signed in however often it's used (up to 365)."); controlWidth: 140; DaysField { id: phoneMax } Text { text: qsTr("days"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 } }
            SettingRow { divider: true; title: qsTr("Phone lock"); description: qsTr("Minutes away before the phone asks for a fingerprint or face again (0: every time)."); controlWidth: 140; DaysField { id: relock } Text { text: qsTr("min"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 } }
            SettingRow { divider: true; title: qsTr("Access tokens"); description: qsTr("The longest a personal access token may last (1 to 365)."); controlWidth: 140; DaysField { id: tokenDays } Text { text: qsTr("days"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 } }
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 16
                Layout.topMargin: 4
                Item { Layout.fillWidth: true }
                Text { visible: pane.saved; textFormat: Text.PlainText; text: qsTr("Saved"); color: Ui.ok; font.pixelSize: Ui.fontSmall + 1 }
                PrimaryButton {
                    text: qsTr("Save")
                    onClicked: pane.act("PUT", "/settings/sessions", {
                        desktop_days: Number(desktopDays.text), phone_days: Number(phoneDays.text), phone_max_days: Number(phoneMax.text),
                        relock_minutes: Number(relock.text), token_days: Number(tokenDays.text)
                    }, () => pane.saved = true)
                }
            }
        }
    }
    ErrorBanner { text: pane.err; onDismissed: pane.err = "" }
}
