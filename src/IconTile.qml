import QtQuick

// An icon in the room of a tile, with nothing drawn around it: what leads a row in Settings (a provider, a machine,
// a Git host). A status light can sit on its corner.
//   IconTile { icon: "server"; status: Ui.ok }
Item {
    id: tile
    property string icon: ""
    property color tint: Ui.text
    property int size: 34
    property color status: "transparent" // the corner light (none when transparent)
    implicitWidth: Math.round(size * 0.8)
    implicitHeight: size
    Icon { id: glyph; anchors.centerIn: parent; name: tile.icon; size: Math.round(tile.size * 0.58); color: tile.tint }
    Rectangle {
        visible: tile.status.a > 0
        width: 10; height: 10; radius: height / 2
        x: glyph.x + glyph.width - 5; y: glyph.y - 3
        color: tile.status
        border.width: 2
        border.color: Ui.surface
        Behavior on color { ColorAnimation { duration: Ui.normal } }
    }
}
