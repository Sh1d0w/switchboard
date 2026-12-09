import QtQuick
import QtQuick.Controls
import Switchboard

// The pointing hand over a link (a web page, an artifact, a chat named by its id) in the Text or
// TextEdit it sits in: Qt shows none by itself. Off a link it sets nothing, so the text's own
// cursor (the I-beam of a selectable TextEdit) or a clickable card's around it still shows.
//   TextEdit { textFormat: TextEdit.RichText; …; LinkCursor {} }
// The text must get the hover: nothing that takes hover (an Item with a HoverHandler, a hover
// MouseArea) may lie over it; put such an area around the text, as its parent, instead.
// Over a colour's swatch (a "color:#rrggbb" link, Markdown::colorSwatches) it also shows the
// colour's hex and rgb(), and that a click copies it (Backend::openLink).
HoverHandler {
    id: link
    cursorShape: parent && parent.hoveredLink !== "" ? Qt.PointingHandCursor : undefined
    readonly property string color: parent && parent.hoveredLink.startsWith("color:") ? parent.hoveredLink.slice(6) : ""
    // (made on the first hover of a swatch: a transcript has thousands of texts, few of them colours)
    property Item tip: null
    onColorChanged: if (color !== "" && !tip) tip = tipC.createObject(parent)
    property Component tipC: Component {
        Item {
            x: link.point.position.x
            y: link.point.position.y - 6
            ToolTip.visible: link.color !== ""
            ToolTip.delay: 300
            ToolTip.text: link.color + "  ·  " + HexColors.css(link.color) + "\n" + qsTr("Click to copy")
        }
    }
}
