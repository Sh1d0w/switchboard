import QtQuick
import Switchboard

// Something wrong or due, said in the sidebar above Settings only while it lasts; a click opens
// its page of Settings.
Rectangle {
    id: sl
    property bool shown: false
    property string icon: ""
    property string text: ""
    property string tip: ""
    property color tint: Ui.warn
    signal clicked()
    visible: opacity > 0
    opacity: shown ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
    implicitHeight: 32
    radius: Ui.rowCorner
    color: hover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Icon { id: ic; anchors.left: parent.left; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter; name: sl.icon; size: 16; color: sl.tint }
    Text {
        id: label
        anchors.left: ic.right; anchors.leftMargin: 10
        anchors.right: parent.right; anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        textFormat: Text.PlainText
        text: sl.text
        color: sl.tint
        font.pixelSize: Ui.fontBody
        elide: Text.ElideRight
    }
    Accessible.role: Accessible.Button
    Accessible.name: sl.text
    Accessible.onPressAction: sl.clicked()
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: sl.clicked() }
    Tip.shown: hover.hovered && (sl.tip !== "" || label.truncated)
    Tip.text: sl.tip || sl.text
}
