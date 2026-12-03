import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The password (and code) again, for what hands over the server: inviting people, backups,
// updating it… (a 403 reauth). Confirmed, what was asked goes through on its own; cancelled,
// it's refused.
Sheet {
    id: dlg
    title: qsTr("Confirm it's you")
    subtitle: qsTr("This changes who can reach or run the server, so it asks for your password again.")
    width: Math.min(460, (parent ? parent.width : 800) - 60)
    property bool busy: false
    property string err: ""
    property bool settled: false // confirmed: closing doesn't cancel
    readonly property bool needCode: !!backend.user.totp

    function confirm() {
        if (busy || pass.text === "") return
        busy = true; err = ""
        backend.reauth(pass.text, code.text, (e, data) => {
            dlg.busy = false
            if (e) { dlg.err = Ui.accountError(data && data.retry_after ? 429 : 0, e, data); return }
            dlg.settled = true
            dlg.close()
        })
    }
    Connections {
        target: backend
        function onReauthRequested() {
            dlg.settled = false; dlg.err = ""; pass.text = ""; code.text = ""
            dlg.open()
        }
    }
    onOpened: pass.forceActiveFocus()
    onClosed: if (!settled) backend.cancelReauth()

    FieldLabel { text: qsTr("Password") }
    Field { id: pass; objectName: "reauthPassword"; Layout.fillWidth: true; echoMode: TextInput.Password; onAccepted: dlg.needCode ? code.forceActiveFocus() : dlg.confirm() }
    FieldLabel { visible: dlg.needCode; text: qsTr("Code from your authenticator app") }
    Field { id: code; objectName: "reauthCode"; visible: dlg.needCode; Layout.fillWidth: true; font.family: Ui.mono; maximumLength: 8; inputMethodHints: Qt.ImhDigitsOnly; onAccepted: dlg.confirm() }
    Text {
        textFormat: Text.PlainText
        visible: dlg.err !== ""
        Layout.fillWidth: true
        Layout.bottomMargin: 6
        text: dlg.err
        color: Ui.bad; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
    Item { implicitHeight: 4 }

    footer: [
        Item { Layout.fillWidth: true },
        PrimaryButton { quiet: true; text: qsTr("Cancel"); onClicked: dlg.close() },
        PrimaryButton { objectName: "reauthConfirm"; text: qsTr("Confirm"); busy: dlg.busy; enabled: pass.text !== "" && (!dlg.needCode || code.text.trim() !== ""); onClicked: dlg.confirm() }
    ]
}
