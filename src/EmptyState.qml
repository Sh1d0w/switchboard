import QtQuick
import QtQuick.Layouts

// What a list or page shows with nothing in it yet: an icon, one line that says so, a
// short second line, and the way forward when there is one.
//   EmptyState { icon: "gauge"; title: qsTr("No usage yet"); text: qsTr("…"); actionText: qsTr("Add one"); onAction: … }
ColumnLayout {
    id: es
    property string icon: "inbox"
    property string title: ""
    property string text: ""
    property string actionText: ""
    property string actionIcon: ""
    signal action()
    Layout.fillWidth: true
    spacing: 6
    Item { Layout.fillWidth: true; implicitHeight: 0 } // (lets it take the whole width, so its parts centre)

    Rectangle {
        Layout.alignment: Qt.AlignHCenter
        Layout.bottomMargin: 6
        implicitWidth: 44; implicitHeight: 44
        radius: 22
        color: Ui.accentSoft
        Icon { anchors.centerIn: parent; name: es.icon; size: 20; color: Ui.accent }
    }
    Text {
        textFormat: Text.PlainText
        Layout.alignment: Qt.AlignHCenter
        text: es.title
        color: Ui.strong
        font.pixelSize: Ui.fontBody + 1
        font.weight: Font.DemiBold
    }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        Layout.maximumWidth: 380
        Layout.alignment: Qt.AlignHCenter
        visible: text !== ""
        horizontalAlignment: Text.AlignHCenter
        text: es.text
        color: Ui.secondary
        font.pixelSize: Ui.fontSmall + 1
        wrapMode: Text.Wrap
        lineHeight: 1.1
    }
    PrimaryButton {
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 8
        visible: es.actionText !== ""
        text: es.actionText
        icon: es.actionIcon
        quiet: true
        onClicked: es.action()
    }
}
