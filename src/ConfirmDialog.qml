import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The confirmation dialog: a high-risk change (restore, vault export and rotation, a provider
// or project change, …) the server holds until it is confirmed (switchboard-core:
// docs/site/reference/client-contract.md, "Confirmations"). Two ways, as the server allows:
// the bootstrap secret, entered here, issues a single-use token; or a card another Owner
// device answers (it pops up there as an approval request) — this device never answers its own.
// Until one of them happens the request waits (backend holds it, exact bytes); Cancel gives
// it up — and cancels a raised card, so no device answers a dead request.
Popup {
    id: dlg
    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.NoClose // (only Confirm, the card's answer or Cancel closes it)
    visible: backend.confirmWaiting
    anchors.centerIn: Overlay.overlay
    width: Math.min(480, (parent ? parent.width : 1000) - 80)
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.5) }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 10); border.color: Ui.line }

    property string secretText: ""
    property real nowMs: Date.now() + backend.clockOffset
    readonly property real leftMs: backend.confirmOnCard && backend.confirmExpiresAt > 0 ? backend.confirmExpiresAt - nowMs : 0
    function fmtLeft(ms) {
        const s = Math.max(0, Math.ceil(ms / 1000))
        return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0")
    }
    Timer { interval: 1000; repeat: true; running: backend.confirmOnCard; onTriggered: dlg.nowMs = Date.now() + backend.clockOffset }
    property bool busy: false
    // (the secret leaves the field when the dialog closes, not just when it opens: a bootstrap
    // secret isn't left sitting in a hidden field until the next confirmation)
    onVisibleChanged: {
        secretText = ""
        secretField.text = ""
        if (visible)
            busy = false
    }
    // the server the change (and the secret) goes to, when it isn't this app's own: the restore
    // flows confirm against the server being restored into
    readonly property string confirmHost: {
        const b = backend.confirmBase
        if (b === "" || backend.serverAddress(b) === backend.serverAddress(backend.serverUrl))
            return ""
        return new URL(b).host
    }
    Connections {
        target: backend
        // the server's words arrive on confirmChanged (confirmError is its NOTIFY): a wrong
        // secret says so and lets you type again; the request going on (or the dialog closing)
        // ends the busy
        function onConfirmChanged() {
            dlg.busy = false
            if (!backend.confirmWaiting) dlg.busy = false
        }
    }

    contentItem: ColumnLayout {
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 20
            Layout.bottomMargin: 0
            spacing: 12
            Icon { name: "shield-check"; size: 22; color: Ui.accent }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Confirm this change")
                    color: Ui.strong
                    font.pixelSize: Ui.fontTitle
                    font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: backend.confirmPurpose
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
            }
        }

        // what the change is, exactly (the credential is bound to it)
        Rectangle {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.preferredHeight: row.implicitHeight + 16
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
                Text {
                    textFormat: Text.PlainText
                    text: backend.confirmMethod
                    color: Ui.accent
                    font.pixelSize: Ui.fontSmall
                    font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    text: backend.confirmPath
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.family: "monospace"
                }
            }
        }

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            visible: dlg.confirmHost !== ""
            wrapMode: Text.Wrap
            color: Ui.warn
            font.pixelSize: Ui.fontSmall
            text: qsTr("Sent to %1 — the secret you type here goes to that server, not the one this app uses.").arg(dlg.confirmHost)
        }

        // ---- the two ways ----
        ColumnLayout { // the bootstrap secret
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            visible: !backend.confirmOnCard
            spacing: 8
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                text: qsTr("Enter the bootstrap secret to confirm with it, or ask another Owner device — the request pops up there at once. This device cannot confirm its own change.")
            }
            Field {
                id: secretField
                objectName: "confirmSecret"
                Layout.fillWidth: true
                echoMode: TextInput.Password
                placeholderText: qsTr("Bootstrap secret")
                enabled: !dlg.busy
                onTextChanged: { dlg.secretText = text }
                Keys.onReturnPressed: if (text.trim() !== "" && !dlg.busy) dlg.confirm()
            }
        }
        ColumnLayout { // the raised card, waiting
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            visible: backend.confirmOnCard
            spacing: 10
            RowLayout {
                spacing: 10
                Spinner { size: 16; running: backend.confirmOnCard }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Waiting for another Owner device to approve…")
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                text: dlg.leftMs > 0 ? qsTr("It pops up on your other Owner devices. %1 left: until one of them answers, or you cancel, this change waits.").arg(dlg.fmtLeft(dlg.leftMs))
                                     : qsTr("It pops up on your other Owner devices. Until one of them answers, or you cancel, this change waits.")
            }
            Text {
                objectName: "confirmNoApprovers"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: backend.confirmApprovers === 0
                color: Ui.warn
                font.pixelSize: Ui.fontSmall
                text: qsTr("No other Owner device is online to see it now. Open Switchboard on one, or cancel and use the bootstrap secret.")
            }
        }

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            visible: backend.confirmError !== ""
            wrapMode: Text.Wrap
            color: Ui.bad
            font.pixelSize: Ui.fontSmall
            text: backend.confirmError
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 20
            Layout.topMargin: 0
            spacing: 10
            Item { Layout.fillWidth: true }
            PrimaryButton {
                quiet: true
                objectName: "confirmCancel"
                text: qsTr("Cancel")
                enabled: !dlg.busy
                onClicked: backend.cancelConfirmWait()
            }
            PrimaryButton {
                visible: !backend.confirmOnCard
                objectName: "confirmGo"
                text: qsTr("Confirm")
                enabled: !dlg.busy && dlg.secretText.trim() !== ""
                onClicked: dlg.confirm()
            }
            PrimaryButton {
                visible: !backend.confirmOnCard
                quiet: true
                objectName: "confirmCard"
                text: qsTr("Ask another device")
                enabled: !dlg.busy
                onClicked: dlg.askCard()
            }
        }
    }

    function confirm() {
        busy = true
        backend.confirmWithSecret(secretText.trim())
    }
    // (busy before the card goes out: a second click would raise a second card and orphan the first)
    function askCard() {
        busy = true
        backend.confirmWithCard()
    }
}