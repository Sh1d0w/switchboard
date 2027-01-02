import QtQuick
import QtQuick.Layouts

// One setting in a card: its name and a short description on the left, its control in a
// fixed-width column on the right (so controls line up down the card), and optional
// content below (a custom value, a hint). Rows after the first set divider: true.
//   SettingsCard { padding: 0; spacing: 0
//       SettingRow { title: qsTr("Show every tool call"); description: qsTr("…"); MiniSwitch { … } } }
ColumnLayout {
    id: row
    property string title: ""
    property string description: ""
    property string hint: ""           // the longer story, behind a help icon beside the title
    property string hintDoc: ""        // and its page in the docs
    property bool divider: false       // a line above: the rows after the first
    property int controlWidth: 200
    property int inset: 16             // left and right, inside a card without padding
    default property alias control: slot.data
    property alias below: extra.data   // under the row, across its width
    Layout.fillWidth: true
    spacing: 0

    Rectangle { visible: row.divider; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: row.inset
        Layout.rightMargin: row.inset
        Layout.topMargin: 14
        Layout.bottomMargin: extra.children.length > 0 && extra.visibleChildren.length > 0 ? 8 : 14
        spacing: 24
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            spacing: 3
            RowLayout {
                spacing: 6
                Text {
                    textFormat: Text.PlainText
                    text: row.title
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.DemiBold
                }
                InfoTip { visible: row.hint !== ""; text: row.hint; doc: row.hintDoc }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: text !== ""
                text: row.description
                color: Ui.muted
                font.pixelSize: Ui.fontBody
                wrapMode: Text.Wrap
                lineHeight: 1.1
            }
        }
        RowLayout { // the control, right-aligned in its column
            id: slot
            Layout.preferredWidth: row.controlWidth
            Layout.maximumWidth: row.controlWidth
            Layout.alignment: Qt.AlignVCenter
            spacing: 8
            Item { Layout.fillWidth: true }
        }
    }
    ColumnLayout {
        id: extra
        Layout.fillWidth: true
        Layout.leftMargin: row.inset
        Layout.rightMargin: row.inset
        Layout.bottomMargin: visibleChildren.length > 0 ? 14 : 0
        Layout.maximumHeight: visibleChildren.length > 0 ? Infinity : 0 // (content hidden as it loads would leave its height)
        spacing: 8
    }
}
