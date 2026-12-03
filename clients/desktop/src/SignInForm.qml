import QtQuick
import QtQuick.Layouts

// Sign in: name and password (and the authenticator's code when the server asks for it), or
// an invitation's code (a new account), or a reset code from an admin (a new password, then
// sign in with it).
ColumnLayout {
    id: form
    spacing: 10
    property string mode: "signin" // signin | invite | reset
    property bool needCode: false
    property bool busy: false
    property string err: ""
    property string note: ""       // a reset went through: sign in with the new password

    function show(m) {
        mode = m; err = ""; note = ""; needCode = false
        pass.text = ""; pass2.text = ""; code.text = ""; totp.text = ""
        Qt.callLater(() => (m === "signin" ? (name.text ? pass : name) : code).forceActiveFocus())
    }
    function submit() {
        if (busy) return
        err = ""
        if (mode !== "signin" && pass.text !== pass2.text) { err = qsTr("The passwords don't match."); return }
        busy = true
        const answer = (status, e, data) => {
            busy = false
            if (!e) return
            if (status === 401 && data && data.totp) {
                const first = !form.needCode
                form.needCode = true
                if (first) { Qt.callLater(() => totp.forceActiveFocus()); return } // (asked for, not wrong)
            }
            form.err = Ui.accountError(status, e, data)
        }
        if (mode === "signin")
            backend.signIn(name.text, pass.text, needCode ? totp.text : "", answer)
        else
            backend.acceptCode(code.text, name.text, pass.text, (status, e, data) => {
                if (!e && data && data.ok) { // a reset: now sign in with it
                    const pw = pass.text
                    form.show("signin")
                    name.text = data.name || name.text
                    pass.text = pw
                    form.note = qsTr("Your new password is set. Sign in with it.")
                    form.busy = false
                    Qt.callLater(() => (form.needCode ? totp : pass).forceActiveFocus())
                    return
                }
                answer(status, e, data)
            })
    }

    Text {
        textFormat: Text.PlainText
        text: form.mode === "signin" ? qsTr("Sign in") : form.mode === "invite" ? qsTr("Join with an invitation") : qsTr("Set a new password")
        color: Ui.strong; font.pixelSize: 24; font.weight: Font.DemiBold
    }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        Layout.bottomMargin: 6
        text: form.mode === "signin" ? (backend.signInReason ? backend.signInReason.charAt(0).toUpperCase() + backend.signInReason.slice(1) + "." : qsTr("Sign in to %1.").arg(backend.serverUrl))
            : form.mode === "invite" ? qsTr("Enter the code an admin gave you, and choose the name and password you'll sign in with.")
            : qsTr("Enter the reset code an admin gave you, and choose a new password.")
        color: Ui.muted; font.pixelSize: Ui.fontBody + 1; wrapMode: Text.Wrap
    }
    FieldLabel { visible: form.mode !== "signin"; text: form.mode === "invite" ? qsTr("Invitation code") : qsTr("Reset code") }
    Field { id: code; objectName: "codeField"; visible: form.mode !== "signin"; Layout.fillWidth: true; font.family: Ui.mono; onAccepted: name.visible ? name.forceActiveFocus() : pass.forceActiveFocus() }
    FieldLabel { visible: form.mode !== "reset"; text: qsTr("Name") }
    Field {
        id: name
        objectName: "nameField"
        visible: form.mode !== "reset"
        Layout.fillWidth: true
        placeholderText: form.mode === "invite" ? qsTr("What you'll sign in with: letters, digits and . _ - @") : ""
        onAccepted: pass.forceActiveFocus()
    }
    FieldLabel { text: form.mode === "reset" ? qsTr("New password") : qsTr("Password") }
    Field { id: pass; objectName: "passwordField"; Layout.fillWidth: true; echoMode: TextInput.Password; onAccepted: pass2.visible ? pass2.forceActiveFocus() : form.needCode ? totp.forceActiveFocus() : form.submit() }
    FieldLabel { visible: form.mode !== "signin"; text: qsTr("The password again") }
    Field { id: pass2; objectName: "password2Field"; visible: form.mode !== "signin"; Layout.fillWidth: true; echoMode: TextInput.Password; onAccepted: form.submit() }
    Text {
        textFormat: Text.PlainText
        visible: form.mode !== "signin"
        Layout.fillWidth: true
        text: qsTr("At least 12 characters (a few words make a good one).")
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
    FieldLabel { visible: form.needCode && form.mode === "signin"; text: qsTr("Code from your authenticator app") }
    Field {
        id: totp
        objectName: "totpField"
        visible: form.needCode && form.mode === "signin"
        Layout.fillWidth: true
        font.family: Ui.mono
        inputMethodHints: Qt.ImhDigitsOnly
        maximumLength: 8
        onAccepted: form.submit()
    }
    Text {
        textFormat: Text.PlainText
        visible: form.note !== "" && form.err === ""
        Layout.fillWidth: true
        text: form.note
        color: Ui.ok; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
    Text {
        textFormat: Text.PlainText
        objectName: "formError"
        visible: form.err !== ""
        Layout.fillWidth: true
        text: form.err
        color: Ui.bad; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
    RowLayout {
        Layout.topMargin: 6
        spacing: 14
        PrimaryButton {
            objectName: "submitButton"
            text: form.mode === "signin" ? qsTr("Sign in") : form.mode === "invite" ? qsTr("Create my account") : qsTr("Set password")
            icon: form.mode === "signin" ? "log-in" : ""
            busy: form.busy
            enabled: pass.text !== "" && (form.mode === "reset" || name.text.trim() !== "") && (form.mode === "signin" || code.text.trim() !== "")
            onClicked: form.submit()
        }
    }
    Flow { // the other ways in
        Layout.fillWidth: true
        Layout.topMargin: 12
        spacing: 18
        Repeater {
            model: [{ key: "signin", label: qsTr("Sign in instead") }, { key: "invite", label: qsTr("Have an invitation?") }, { key: "reset", label: qsTr("Use a reset code") }]
                .filter(l => l.key !== form.mode)
            Text {
                required property var modelData
                textFormat: Text.PlainText
                objectName: "link-" + modelData.key
                text: modelData.label
                color: lHover.hovered ? Ui.strong : Ui.link
                font.pixelSize: Ui.fontSmall + 1
                HoverHandler { id: lHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: form.show(modelData.key) }
            }
        }
    }
    Component.onCompleted: Qt.callLater(() => name.forceActiveFocus())
}
