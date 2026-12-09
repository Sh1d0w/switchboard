import QtQuick
import QtQuick.Effects

// SoftShadow on Qt 6.9 and later.
RectangularShadow {
    property real offsetY: 0
    offset.y: offsetY
    spread: 0
}
