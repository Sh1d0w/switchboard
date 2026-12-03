import QtQuick
import QtQuick.Layouts
import Switchboard

// Setting up a second factor: the server makes the secret (POST /me/totp/start), shown as a
// QR code to scan and as text to type; a code from the authenticator app proves it was
// scanned (POST /me/totp). done() once it's kept.
ColumnLayout {
    id: setup
    spacing: 12
    property var secret: null   // {secret, uri}
    property bool busy: false
    property string err: ""
    signal done()

    function start() {
        err = ""; busy = true; code.text = ""
        backend.request("POST", "/me/totp/start", null, (e, r) => {
            setup.busy = false
            if (e) { setup.err = e; return }
            setup.secret = r
            Qt.callLater(() => code.forceActiveFocus())
        })
    }
    function confirm() {
        if (busy || code.text.trim() === "") return
        err = ""; busy = true
        backend.request("POST", "/me/totp", { code: code.text.trim() }, (e) => {
            setup.busy = false
            if (e) { setup.err = e; code.selectAll(); code.forceActiveFocus(); return }
            setup.secret = null
            setup.done()
        })
    }
    // the key in groups of four, easier to type
    function grouped(s) { return (s || "").replace(/(.{4})/g, "$1 ").trim() }

    RowLayout {
        visible: setup.secret !== null
        Layout.fillWidth: true
        spacing: 22
        Rectangle { // (dark on white, whatever the theme: what cameras read best)
            Layout.alignment: Qt.AlignTop
            implicitWidth: 196; implicitHeight: 196
            radius: Math.max(Ui.radius, 8)
            color: "white"
            QrCode {
                objectName: "totpQr"
                anchors.fill: parent
                anchors.margins: 6
                text: setup.secret ? setup.secret.uri : ""
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: 8
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("1. Scan this code with your authenticator app (Aegis, 2FAS, Google Authenticator, 1Password…).")
                color: Ui.strong; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Can't scan it? Type this key into the app instead:")
                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Text {
                    textFormat: Text.PlainText
                    objectName: "totpSecret"
                    Layout.fillWidth: true
                    text: setup.grouped(setup.secret ? setup.secret.secret : "")
                    color: Ui.text; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1
                    wrapMode: Text.WrapAnywhere
                }
                CopyButton { text: setup.secret ? setup.secret.secret : ""; tip: qsTr("Copy the key") }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.topMargin: 6
                text: qsTr("2. Enter the 6-digit code the app shows:")
                color: Ui.strong; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Field {
                    id: code
                    objectName: "totpCodeField"
                    Layout.preferredWidth: 140
                    font.family: Ui.mono
                    inputMethodHints: Qt.ImhDigitsOnly
                    maximumLength: 8
                    placeholderText: "123456"
                    onAccepted: setup.confirm()
                }
                PrimaryButton { objectName: "totpConfirm"; text: qsTr("Turn it on"); busy: setup.busy; enabled: code.text.trim().length >= 6; onClicked: setup.confirm() }
            }
        }
    }
    Text {
        textFormat: Text.PlainText
        objectName: "totpError"
        visible: setup.err !== ""
        Layout.fillWidth: true
        text: setup.err
        color: Ui.bad; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
}
