import QtQuick
import QtQuick.Layouts

// What went wrong, on a Settings page: shown while `text` is set, dismissed with its x
// (which clears it through dismissed()). A page that scrolls brings it into view.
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
    onTextChanged: if (text !== "") later.restart()
    Timer { id: later; interval: 60; onTriggered: banner.reveal() } // (once the page has laid it out)
    // scroll the page it's on (the nearest Flickable) so all of it shows
    function reveal() {
        let f = parent
        while (f && f.contentY === undefined) f = f.parent
        if (!f || !visible) return
        const y = mapToItem(f.contentItem, 0, 0).y
        if (y + height + 16 > f.contentY + f.height)
            f.contentY = Math.min(y + height + 16 - f.height, Math.max(0, f.contentHeight - f.height))
        else if (y < f.contentY)
            f.contentY = Math.max(0, y - 16)
    }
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
