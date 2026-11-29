import QtQuick
import QtQuick.Layouts

// What went wrong, on a Settings page: shown while `text` is set, dismissed with its x
// (which clears it through dismissed()).
//   ErrorBanner { text: pane.err; onDismissed: pane.err = "" }
Rectangle {
    id: banner
    property string text: ""
    signal dismissed()
    Layout.fillWidth: true
    visible: text !== ""
    implicitHeight: row.implicitHeight + 16
    radius: Math.max(Ui.smallRadius, 8)
    color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.1)
    border.color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.4)
    RowLayout {
        id: row
        x: 12; y: 8
        width: parent.width - 18
        spacing: 8
        Icon { name: "circle-alert"; size: 15; color: Ui.bad; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
        Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: banner.text; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
        IconButton { Layout.alignment: Qt.AlignTop; icon: "x"; iconSize: 14; implicitWidth: 22; implicitHeight: 22; tip: qsTr("Dismiss"); onClicked: banner.dismissed() }
    }
}
