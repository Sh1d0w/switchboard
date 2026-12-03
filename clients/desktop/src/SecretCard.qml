import QtQuick
import QtQuick.Layouts

// A code or token shown once (an invitation, a reset code, a personal access token): what
// it's for, the value with a copy button, and Done, which forgets it.
//   SecretCard { title: qsTr("…"); value: pane.code; note: qsTr("…"); onDone: pane.code = "" }
SettingsCard {
    id: card
    property string title: ""
    property string value: ""
    property string note: qsTr("It's shown only now.")
    signal done()
    visible: value !== ""
    tone: Ui.accent
    spacing: 10
    Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: card.title; color: Ui.strong; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        Field { objectName: "secretValue"; Layout.fillWidth: true; text: card.value; readOnly: true; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1 }
        CopyButton { text: card.value; tip: qsTr("Copy") }
    }
    RowLayout {
        Layout.fillWidth: true
        Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: card.note; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
        PrimaryButton { quiet: true; text: qsTr("Done"); onClicked: card.done() }
    }
}
