import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A list row's ⋯ menu: what the row can do beyond its one inline action.
// Up and Down move over its items, Enter picks one, Esc closes.
//   RowMenu { items: [{ key: "test", icon: "refresh-cw", label: qsTr("Re-test") }]; onPicked: (k) => … }
IconButton {
    id: more
    property var items: []
    property int current: -1
    signal picked(string key)
    icon: "ellipsis"
    tip: qsTr("More")
    active: menu.visible
    onClicked: menu.visible ? menu.close() : menu.open()
    function pick(i) {
        if (i < 0 || i >= items.length) return
        menu.close()
        more.picked(items[i].key)
    }
    Popup {
        id: menu
        y: more.height + 4
        x: more.width - width
        width: 250
        padding: 5
        margins: 8 // (kept inside the window)
        focus: true // (Esc and the arrows reach it at once)
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        onAboutToShow: more.current = -1
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
        background: Rectangle { radius: Math.max(Ui.radius, 8); color: Ui.raised; border.color: Ui.line }
        contentItem: Column {
            spacing: 1
            focus: true
            Keys.onUpPressed: more.current = more.current <= 0 ? more.items.length - 1 : more.current - 1
            Keys.onDownPressed: more.current = (more.current + 1) % more.items.length
            Keys.onReturnPressed: more.pick(more.current)
            Keys.onEnterPressed: more.pick(more.current)
            Repeater {
                model: more.items
                Rectangle {
                    id: item
                    required property var modelData
                    required property int index
                    objectName: "rowMenu_" + modelData.key
                    width: menu.availableWidth
                    height: 32
                    radius: Math.max(Ui.smallRadius, 5)
                    color: more.current === index ? Ui.selection : "transparent"
                    Accessible.role: Accessible.MenuItem
                    Accessible.name: modelData.label
                    Accessible.onPressAction: more.pick(index)
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 9
                        Icon { name: item.modelData.icon; size: 15; color: Ui.text }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: item.modelData.label
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                            elide: Text.ElideRight
                        }
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) more.current = item.index }
                    TapHandler {
                        gesturePolicy: TapHandler.ReleaseWithinBounds
                        onTapped: more.pick(item.index)
                    }
                }
            }
        }
    }
}
