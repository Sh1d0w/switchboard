import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A titled group on a Settings page: a title, an optional one-line description, actions on
// the right of the title (a Segmented, a button), then its content (usually cards).
//   SettingsSection { title: qsTr("Providers"); description: qsTr("…"); SettingsCard { … } }
ColumnLayout {
    id: sec
    property string title: ""
    property string description: ""
    property string hint: ""            // longer detail, behind a help icon
    property string hintDoc: ""         // and its page in the docs
    property alias actions: act.data
    default property alias content: body.data
    property alias contentSpacing: body.spacing
    Layout.fillWidth: true
    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        visible: sec.title !== "" || sec.description !== "" || act.children.length > 0
        spacing: 12
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignBottom
            spacing: 3
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: sec.title !== ""
                Text {
                    textFormat: Text.PlainText
                    text: sec.title
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody + 1
                    font.weight: Font.DemiBold
                }
                InfoTip { visible: sec.hint !== ""; text: sec.hint; doc: sec.hintDoc }
                Item { Layout.fillWidth: true } // (a layout grows only as far as a child of it does: without a description the actions would follow the title)
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: text !== ""
                text: sec.description
                color: Ui.secondary
                font.pixelSize: Ui.fontSmall + 1
                wrapMode: Text.Wrap
                lineHeight: 1.1
            }
        }
        RowLayout {
            id: act
            Layout.alignment: Qt.AlignBottom
            spacing: 8
        }
    }
    ColumnLayout {
        id: body
        Layout.fillWidth: true
        spacing: 10
    }
}
