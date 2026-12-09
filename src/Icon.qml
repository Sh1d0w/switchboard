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
    // the colour as QML writes it, without the # (rrggbb, or aarrggbb when see-through): one
    // short expression, since a transcript makes thousands of icons as it scrolls
    source: name !== "" ? "image://icon/" + name + "/" + String(color).slice(1) : ""
    // in logical pixels: Image renders it at the screen's device pixel ratio itself, and
    // its implicit size (what layouts use) stays the icon's size
    sourceSize.width: size
    sourceSize.height: size
    fillMode: Image.PreserveAspectFit
    smooth: true
    cache: true
    asynchronous: false
}
