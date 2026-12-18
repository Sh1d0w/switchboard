import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A list row's ⋯ menu: what the row can do beyond its one inline action.
//   RowMenu { items: [{ key: "test", icon: "refresh-cw", label: qsTr("Re-test") }]; onPicked: (k) => … }
IconButton {
    id: more
    property var items: []
    signal picked(string key)
    icon: "ellipsis"
    tip: qsTr("More")
    active: menu.visible
    onClicked: menu.visible ? menu.close() : menu.open()
    Popup {
        id: menu
        y: more.height + 4
        x: more.width - width
        width: 250
        padding: 5
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
        background: Rectangle { radius: Math.max(Ui.radius, 8); color: Ui.raised; border.color: Ui.line }
        contentItem: Column {
            spacing: 1
            Repeater {
                model: more.items
                Rectangle {
                    required property var modelData
                    objectName: "rowMenu_" + modelData.key
                    width: 240
                    height: 32
                    radius: Math.max(Ui.smallRadius, 5)
                    color: mh.hovered ? Ui.selection : "transparent"
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 9
                        Icon { name: modelData.icon; size: 15; color: Ui.text }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: modelData.label
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                            elide: Text.ElideRight
                        }
                    }
                    HoverHandler { id: mh; cursorShape: Qt.PointingHandCursor }
                    TapHandler {
                        gesturePolicy: TapHandler.ReleaseWithinBounds
                        onTapped: { menu.close(); more.picked(modelData.key) }
                    }
                }
            }
        }
    }
}
