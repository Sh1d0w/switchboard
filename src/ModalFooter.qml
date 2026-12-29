import QtQuick
import QtQuick.Layouts

// The row a modal ends with: Cancel, then its one filled button at the right (main); whatever
// isn't the answer at the left (side). ModalFrame has one; a view with pages of its own puts one
// at the end of a page. (side comes last here, so Tab reaches it after the main button)
//   ModalFooter { main: [ PrimaryButton { … } ]; side: PrimaryButton { … } }
Item {
    id: foot
    property alias main: mainRow.data
    property alias side: sideRow.data
    property bool shown: true
    property bool lined: true // (a small modal has no line)
    property int below: 13
    property int insetLeft: 20 // (a page's: in line with its columns)
    property int insetRight: 20
    Layout.fillWidth: true
    implicitHeight: !shown ? 0 : lined ? 60 : 34 + 20 + below
    visible: implicitHeight > 0
    Rectangle { visible: foot.lined; width: parent.width; height: 1; color: Ui.line }
    RowLayout {
        id: mainRow
        anchors { right: parent.right; rightMargin: foot.insetRight; bottom: parent.bottom; bottomMargin: foot.below }
        height: 34
        spacing: 8
    }
    RowLayout {
        id: sideRow
        anchors { left: parent.left; leftMargin: foot.insetLeft; right: mainRow.left; rightMargin: 12; bottom: mainRow.bottom }
        height: 34
        spacing: 8
    }
}
