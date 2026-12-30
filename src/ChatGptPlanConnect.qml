import QtQuick
import QtQuick.Layouts

// Settings → Models: signing in with ChatGPT, to run agents on the user's plan. Without a
// provider, the way in (Add a provider); with it, what its card holds: its state, what the plan
// may be used for, and signing in again. The words are OpenAI's where it asks for its own
// (switchboard-core: docs/site/how-to/chatgpt-plan.md).
ColumnLayout {
    id: cgp
    property var provider: null
    property bool saving: false
    // (the page's: a provider's card is made anew whenever the list reloads)
    property string err: ""
    property bool tried: false
    signal signIn(bool other)
    signal confirmAsked()
    signal automationsPicked(bool on)
    signal errDismissed()

    readonly property var plan: provider && provider.chatgpt_plan || ({})
    readonly property string step: backend.chatGptStep
    property bool pasting: false
    property string pasteErr: ""
    onStepChanged: pasting = false
    function finish() { if (pasted.text.trim() !== "") pasteErr = backend.pasteChatGptPlan(pasted.text) }
    spacing: 12

    Text {
        visible: !cgp.provider
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("Run agents on your ChatGPT plan instead of an API key. Plus and Pro can share their usage with Switchboard; with another plan, OpenAI decides. The sign-in stays on the server, and agents never see it.")
        color: Ui.muted; font.pixelSize: Ui.fontBody
    }
    Text { // why it stopped working
        objectName: "chatGptWhy"
        visible: cgp.plan.state === "reconnect" && cgp.step === ""
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: cgp.plan.state_detail || qsTr("The sign-in ended. Sign in again to go on using your plan.")
        color: Ui.bad; font.pixelSize: Ui.fontBody
    }
    Text {
        visible: cgp.plan.state !== "reconnect" && cgp.plan.consent === false
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("No chat uses your plan until you confirm it.")
        color: Ui.text; font.pixelSize: Ui.fontBody
    }

    // ---- the browser has the word ----
    Rectangle {
        objectName: "chatGptWaiting"
        Layout.fillWidth: true
        visible: cgp.step !== ""
        implicitHeight: visible ? wait.implicitHeight + 24 : 0
        radius: Ui.cardCorner
        color: Ui.fill
        ColumnLayout {
            id: wait
            x: 14; y: 12
            width: parent.width - 28
            spacing: 10
            RowLayout {
                spacing: 10
                Spinner { size: 16; running: cgp.step !== "" }
                Text {
                    textFormat: Text.PlainText
                    text: cgp.step === "starting" ? qsTr("Opening ChatGPT…") : cgp.step === "finishing" ? qsTr("Connecting your plan…") : qsTr("Waiting for you in the browser…")
                    color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                }
            }
            Text {
                visible: cgp.step === "browser"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Sign in and allow Switchboard to use your plan. This carries on by itself. If the browser can't come back, paste the address it ended on.")
                color: Ui.muted; font.pixelSize: Ui.fontBody
            }
            RowLayout {
                visible: cgp.step === "browser"
                spacing: 8
                PrimaryButton { objectName: "chatGptPaste"; text: cgp.pasting ? qsTr("Hide") : qsTr("Paste the address instead"); icon: "clipboard-paste"; quiet: true; onClicked: cgp.pasting = !cgp.pasting }
                PrimaryButton { objectName: "chatGptCancel"; text: qsTr("Cancel"); quiet: true; flat: true; onClicked: backend.cancelChatGptPlan() }
            }
            RowLayout {
                visible: cgp.pasting && cgp.step === "browser"
                Layout.fillWidth: true
                spacing: 8
                Field {
                    id: pasted
                    objectName: "chatGptAddress"
                    Layout.fillWidth: true
                    placeholderText: "http://127.0.0.1:…/callback?code=…"
                    onAccepted: cgp.finish()
                    onTextChanged: cgp.pasteErr = ""
                    onVisibleChanged: text = "" // (it holds a sign-in's code)
                }
                PrimaryButton { objectName: "chatGptFinish"; text: qsTr("Finish"); enabled: pasted.text.trim() !== ""; onClicked: cgp.finish() }
            }
            Text {
                objectName: "chatGptPasteError"
                visible: cgp.pasteErr !== "" && cgp.pasting && cgp.step === "browser"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: cgp.pasteErr
                color: Ui.bad; font.pixelSize: Ui.fontBody
            }
        }
    }

    RowLayout { // the user's second yes
        visible: !!cgp.provider && cgp.plan.consent === true
        Layout.fillWidth: true
        spacing: 12
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text { textFormat: Text.PlainText; text: qsTr("Allow automations"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Scheduled automations and memory tidies may use your plan while you're away.")
                color: Ui.muted; font.pixelSize: Ui.fontSmall
            }
        }
        MiniSwitch {
            objectName: "chatGptAutomations"
            enabled: !cgp.saving
            checked: cgp.plan.automations === true
            label: qsTr("Allow automations")
            onToggled: (on) => cgp.automationsPicked(on)
        }
    }
    RowLayout {
        visible: cgp.step === ""
        spacing: 8
        PrimaryButton {
            objectName: "chatGptConfirm"
            visible: cgp.plan.state !== "reconnect" && cgp.plan.consent === false
            text: qsTr("Use my plan")
            implicitHeight: 28
            onClicked: cgp.confirmAsked()
        }
        PrimaryButton {
            objectName: "chatGptContinue"
            visible: !cgp.provider || cgp.plan.state === "reconnect"
            text: cgp.provider ? qsTr("Reconnect") : qsTr("Continue with ChatGPT")
            icon: "log-in"
            trailingIcon: "external-link"
            implicitHeight: cgp.provider ? 28 : 34
            onClicked: cgp.signIn(false)
        }
        PrimaryButton {
            objectName: "chatGptManage"
            visible: !!cgp.provider
            text: qsTr("Manage usage"); trailingIcon: "external-link"; quiet: true; implicitHeight: 28
            onClicked: backend.openLink(cgp.plan.usage_url)
        }
        PrimaryButton {
            objectName: "chatGptOther"
            visible: !!cgp.provider || cgp.tried // (OpenAI's page may have been stuck on, or refused, an account that isn't the one meant)
            text: qsTr("Use a different account"); quiet: true; flat: true; implicitHeight: 28
            onClicked: cgp.signIn(true)
        }
    }
    ErrorBanner {
        objectName: "chatGptError"
        Layout.fillWidth: true
        text: cgp.err
        onDismissed: cgp.errDismissed()
    }
}
