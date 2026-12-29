import QtQuick

// Tells the pointer moving over a list's rows from the rows moving under it: the keys' scrolling
// leaves the highlight with them, the wheel's (view: the list it scrolls) gives it to the row
// that arrives.
//   HoverHandler { onPointChanged: if (hovered && pointer.moved(point.scenePosition)) list.currentIndex = index }
QtObject {
    property Flickable view: null
    property var seen: null
    function moved(p) {
        if (seen && seen.x === p.x && seen.y === p.y && !(view && view.moving)) return false
        seen = Qt.point(p.x, p.y)
        return true
    }
}
