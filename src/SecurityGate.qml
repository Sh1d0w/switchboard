import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The pairing gate: what stands in for the app until this device is paired with the server
// (switchboard-core: docs/site/reference/client-contract.md, "Device auth"). The server says
// which fits (backend.securityGate): "claim" — a server with no device yet, claimed with the
// bootstrap secret it printed at its first start — or "pair" — a code from an Owner device
// (Settings → Security → Add a device), or the bootstrap secret when a claim is still open.
Rectangle {
    id: gate
    color: Ui.bg
    property bool yielded: false // (Settings shows over the gate: the server's address is there)
    readonly property bool active: backend.securityGate !== ""
    visible: active && !yielded
    property bool busy: false
    property string err: ""
    property string secretText: ""
    property string codeText: ""
    // which form shows: the secret (a server with no device yet) or a pairing code; the link
    // between them needs a claim still open (backend.claimAvailable)
    property bool useSecret: false
    readonly property bool claimMode: useSecret && (backend.securityGate === "claim" || backend.claimAvailable)
    // a server on this computer with its bootstrap-secret file here: the claim can read the file
    // — asked with the address shown, never done by itself (an address alone, an SSH tunnel to
    // a remote loopback port or another user's listener, proves nothing about whose file it is)
    readonly property bool canClaimHere: claimMode && backend.securityGate === "claim" && backend.canClaimHere(backend.serverUrl)
    // (the fields clear on show and on hide: a secret typed for a gate that went away isn't left
    // sitting in the field — and a field still holding an old secret would keep Claim disabled)
    onVisibleChanged: {
        err = ""
        busy = false
        secretText = ""
        codeText = ""
        secretField.text = ""
        codeField.text = ""
        if (visible)
            useSecret = backend.securityGate === "claim"
    }
    Connections {
        target: backend
        function onSecurityChanged() { err = ""; useSecret = backend.securityGate === "claim" }
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(460, parent.width - 64)
        spacing: 14

        AppIcon { Layout.alignment: Qt.AlignHCenter; size: 56 }
        Text {
            textFormat: Text.PlainText
            Layout.alignment: Qt.AlignHCenter
            text: gate.claimMode ? qsTr("Claim this server")
                : backend.securityGateNote.startsWith(qsTr("This device was signed out")) ? qsTr("This device was signed out")
                : qsTr("Pair this app")
            color: Ui.strong
            font.pixelSize: Ui.fontHead
            font.weight: Font.DemiBold
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            color: Ui.muted
            font.pixelSize: Ui.fontBody
            text: gate.claimMode
                ? qsTr("This server has no device yet. This app becomes its first device — the Owner: it manages the server, its other devices and the confirmations.")
                : backend.securityGateNote !== "" ? backend.securityGateNote
                : qsTr("Enter the code an Owner device gave you: Settings → Security → Add a device on that device. A code works once, for ten minutes.")
        }

        // ---- the claim form ----
        ColumnLayout {
            Layout.fillWidth: true
            visible: gate.claimMode
            spacing: 8
            Text {
                textFormat: Text.PlainText
                text: qsTr("Bootstrap secret")
                color: Ui.strong
                font.pixelSize: Ui.fontSmall
                font.weight: Font.DemiBold
            }
            Field {
                id: secretField
                objectName: "gateSecret"
                Layout.fillWidth: true
                echoMode: TextInput.Password
                placeholderText: "SBO-…"
                enabled: !gate.busy
                onTextChanged: { gate.secretText = text; gate.err = "" }
                Keys.onReturnPressed: if (text.trim() !== "") gate.claim()
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                text: qsTr("The server prints it at its first start and keeps it 0600 in its data directory (bootstrap-secret). To see it again, run swbctl auth bootstrap on that computer.")
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                text: qsTr("Sent to %1.").arg(new URL(backend.serverUrl).host)
            }
            // (the server runs from this computer's data directory: its secret file can be read
            //  instead of typed — one click, with the address it goes to in plain sight)
            ColumnLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                visible: gate.canClaimHere
                spacing: 6
                PrimaryButton {
                    objectName: "gateClaimHere"
                    quiet: true
                    icon: "key-round"
                    text: qsTr("Use this computer's bootstrap secret")
                    enabled: !gate.busy
                    onClicked: gate.claimHere()
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    text: qsTr("Reads the secret file in this computer's Switchboard data directory and sends it to %1. Use it only when that server runs from this computer.").arg(new URL(backend.serverUrl).host)
                }
            }
        }

        // ---- the pair form ----
        ColumnLayout {
            Layout.fillWidth: true
            visible: !gate.claimMode
            spacing: 8
            Text {
                textFormat: Text.PlainText
                text: qsTr("Pairing code")
                color: Ui.strong
                font.pixelSize: Ui.fontSmall
                font.weight: Font.DemiBold
            }
            Field {
                id: codeField
                objectName: "gateCode"
                Layout.fillWidth: true
                placeholderText: "XXXX-XXXX"
                enabled: !gate.busy
                onTextChanged: { gate.codeText = text.toUpperCase(); gate.err = "" }
                Keys.onReturnPressed: if (text.trim().length >= 8) gate.pair()
            }
        }

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: gate.err !== ""
            wrapMode: Text.Wrap
            color: Ui.bad
            font.pixelSize: Ui.fontSmall
            text: gate.err
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 4
            spacing: 10
            PrimaryButton {
                objectName: "gateGo"
                text: gate.claimMode ? qsTr("Claim and continue") : qsTr("Pair")
                enabled: !gate.busy && (gate.claimMode ? gate.secretText.trim() !== "" : gate.codeText.trim().length >= 8)
                onClicked: gate.claimMode ? gate.claim() : gate.pair()
            }
            PrimaryButton {
                visible: backend.claimAvailable && !gate.claimMode
                quiet: true
                text: qsTr("Use the bootstrap secret instead")
                enabled: !gate.busy
                onClicked: { gate.useSecret = true; gate.err = "" }
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.alignment: Qt.AlignHCenter
            visible: backend.claimAvailable && gate.claimMode
            text: qsTr("Have a pairing code instead?")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: { gate.useSecret = false; gate.err = "" }
            }
        }
        Spinner {
            Layout.alignment: Qt.AlignHCenter
            visible: gate.busy
            running: gate.busy
            size: 18
        }
    }

    function claim() {
        busy = true
        err = ""
        backend.claimServer(secretText.trim(), function (e) {
            busy = false
            if (e) err = e
        })
    }
    function claimHere() {
        busy = true
        err = ""
        backend.claimHere(backend.serverUrl, function (e) {
            busy = false
            if (e) err = e
        })
    }
    function pair() {
        busy = true
        err = ""
        backend.pairWithCode(codeText.trim().replace(/-/g, ""), function (e) {
            busy = false
            if (e) err = e
        })
    }
}