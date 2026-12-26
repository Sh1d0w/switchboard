import QtQuick

// An icon on a soft tile of its tint: what leads a row in Settings (a provider, a machine,
// a Git host). A status light can sit on its corner.
//   IconTile { icon: "server"; status: Ui.ok }
Rectangle {
    id: tile
    property string icon: ""
    property color tint: Ui.accentInk
    property int size: 34
    property color status: "transparent" // the corner light (none when transparent)
    implicitWidth: size
    implicitHeight: size
    radius: size < 28 ? Ui.thumbCorner : Ui.rowCorner
    color: Qt.rgba(tint.r, tint.g, tint.b, 0.14)
    Behavior on color { ColorAnimation { duration: Ui.normal } }
    Icon { anchors.centerIn: parent; name: tile.icon; size: Math.round(tile.size * 0.5); color: tile.tint }
    Rectangle {
        visible: tile.status.a > 0
        width: 10; height: 10; radius: height / 2
        x: tile.width - 8; y: -2
        color: tile.status
        border.width: 2
        border.color: Ui.surface
        Behavior on color { ColorAnimation { duration: Ui.normal } }
    }
}
