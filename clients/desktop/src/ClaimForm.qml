import QtQuick
import QtQuick.Layouts

// Claim this server: its setup code (read from the server when this app can: this
// computer's data directory, or over SSH where the app set it up), then the first admin's
// name and password. The second factor comes next (AccountGate). On a server whose
// accounts are off it's Turn on accounts, and can go back.
ColumnLayout {
    id: form
    spacing: 10
    property bool busy: false
    property string err: ""
    property string from: ""     // where the code was read: "local", "ssh <target>", "" (typed)
    property bool reading: true

    function read() {
        reading = true
        backend.readSetupCode((c, where) => {
            form.reading = false
            if (c && code.text.trim() === "") { code.text = c; form.from = where }
            Qt.callLater(() => (code.text ? name : code).forceActiveFocus())
        })
    }
    function submit() {
        if (busy) return
        err = ""
        if (pass.text !== pass2.text) { err = qsTr("The passwords don't match."); return }
        busy = true
        backend.claim(code.text, name.text, pass.text, (status, e, data) => {
            form.busy = false
            if (e) form.err = Ui.accountError(status, e, data)
        })
    }

    Text {
        textFormat: Text.PlainText
        text: backend.auth === "off" ? qsTr("Turn on accounts") : qsTr("Claim this server")
        color: Ui.strong; font.pixelSize: 24; font.weight: Font.DemiBold
    }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        Layout.bottomMargin: 6
        text: backend.auth === "off"
            ? qsTr("You become this server's first admin, and everyone signs in from then on. Next you'll set up a second factor with an authenticator app.")
            : qsTr("This Switchboard is new. Claim it to become its first admin; next you'll set up a second factor with an authenticator app.")
        color: Ui.muted; font.pixelSize: Ui.fontBody + 1; wrapMode: Text.Wrap
    }
    FieldLabel { text: qsTr("Setup code") }
    Field {
        id: code
        objectName: "setupCodeField"
        Layout.fillWidth: true
        font.family: Ui.mono
        placeholderText: form.reading ? qsTr("Reading it from the server…") : "XXXX-XXXX-XXXX-XXXX"
        onTextEdited: form.from = ""
        onAccepted: name.forceActiveFocus()
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 7
        Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: form.from ? "circle-check" : "info"; size: 14; color: form.from ? Ui.ok : Ui.muted }
        Text {
            textFormat: Text.PlainText
            objectName: "setupCodeHint"
            Layout.fillWidth: true
            text: form.from === "local" ? qsTr("Read from this computer's server.")
                : form.from ? qsTr("Read from the server over SSH (%1).").arg(form.from.replace(/^ssh /, ""))
                : qsTr("The server prints it in its log (journalctl --user -u switchboardd) and keeps it in setup-code in its data directory (~/.local/share/switchboard/setup-code). It works for an hour, then a new one replaces it.")
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
        }
    }
    FieldLabel { text: qsTr("Your name") }
    Field { id: name; objectName: "nameField"; Layout.fillWidth: true; placeholderText: qsTr("What you'll sign in with: letters, digits and . _ - @"); onAccepted: pass.forceActiveFocus() }
    FieldLabel { text: qsTr("Password") }
    Field { id: pass; objectName: "passwordField"; Layout.fillWidth: true; echoMode: TextInput.Password; onAccepted: pass2.forceActiveFocus() }
    FieldLabel { text: qsTr("The password again") }
    Field { id: pass2; objectName: "password2Field"; Layout.fillWidth: true; echoMode: TextInput.Password; onAccepted: form.submit() }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        text: qsTr("At least 12 characters (a few words make a good one).")
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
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
            text: backend.auth === "off" ? qsTr("Turn on accounts") : qsTr("Claim it")
            busy: form.busy
            enabled: code.text.trim() !== "" && name.text.trim() !== "" && pass.text !== ""
            onClicked: form.submit()
        }
        Text {
            visible: backend.auth === "off"
            textFormat: Text.PlainText
            text: qsTr("Not now")
            color: nHover.hovered ? Ui.strong : Ui.link
            font.pixelSize: Ui.fontSmall + 1
            HoverHandler { id: nHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: backend.claimServer(false) }
        }
    }
    Component.onCompleted: read()
}
