import QtQuick

// The pointing hand over a link (a web page, an artifact, a chat named by its id) in the Text or
// TextEdit it sits in: Qt shows none by itself. Off a link it sets nothing, so the text's own
// cursor (the I-beam of a selectable TextEdit) or a clickable card's around it still shows.
//   TextEdit { textFormat: TextEdit.RichText; …; LinkCursor {} }
// The text must get the hover: nothing that takes hover (an Item with a HoverHandler, a hover
// MouseArea) may lie over it; put such an area around the text, as its parent, instead.
HoverHandler {
    cursorShape: parent && parent.hoveredLink !== "" ? Qt.PointingHandCursor : undefined
}
