import QtQuick
import QtQuick.Layouts

// The user's yes to spending their ChatGPT plan, asked once after signing in: no chat uses the
// plan before it, and automations only with their own.
ModalFrame {
    id: dlg
    size: "small"
    title: qsTr("You're using your ChatGPT plan")
    initialFocus: ok
    property bool saving: false
    property bool automations: false
    signal accepted(bool automations)
    onAboutToShow: automations = false
    gap: 14

    Text {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("Chats on its models, and the agents they start, count towards your plan's usage limits. Switchboard's own calls, such as chat titles, never use it.")
        color: Ui.text; font.pixelSize: Ui.fontBody
    }
    RowLayout {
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
                text: qsTr("They use your plan while you're away. You can change this later.")
                color: Ui.muted; font.pixelSize: Ui.fontSmall
            }
        }
        MiniSwitch { objectName: "consentAutomations"; checked: dlg.automations; label: qsTr("Allow automations"); onToggled: (on) => dlg.automations = on }
    }
    footer: [
        PrimaryButton { objectName: "consentLater"; text: qsTr("Not now"); quiet: true; enabled: !dlg.saving; onClicked: dlg.close() },
        PrimaryButton { id: ok; objectName: "consentOk"; text: qsTr("Got it"); busy: dlg.saving; onClicked: dlg.accepted(dlg.automations) }
    ]
}
