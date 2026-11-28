import QtQuick

// One icon from the bundled set (Lucide outline icons, src/icons): drawn crisp at its
// size and tinted with any colour, so it follows the theme. Use these, never text
// glyphs or emoji.
//   Icon { name: "settings"; size: 16; color: Ui.muted }
Image {
    id: icon
    property string name: ""
    property int size: 16
    property color color: Ui.text
    width: size
    height: size
    // (#aarrggbb from QML becomes rrggbbaa for the provider)
    readonly property string hex: {
        const s = String(color).slice(1)
        return s.length === 8 ? s.slice(2) + s.slice(0, 2) : s
    }
    source: name !== "" ? "image://icon/" + name + "/" + hex : ""
    // in logical pixels: Image renders it at the screen's device pixel ratio itself, and
    // its implicit size (what layouts use) stays the icon's size
    sourceSize: Qt.size(size, size)
    fillMode: Image.PreserveAspectFit
    smooth: true
    cache: true
    asynchronous: false
}
