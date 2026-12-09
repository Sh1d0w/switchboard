import QtQuick
import QtQuick.Effects

// SoftShadow before Qt 6.9: the rectangle's shape with MultiEffect's shadow. The shape itself
// is drawn too, under the card that covers it.
Item {
    id: fb
    property real radius: 0
    property real offsetY: 0
    property real blur: 20
    property color color: Qt.rgba(0, 0, 0, 0.4)
    Rectangle {
        id: shape
        anchors.fill: parent
        radius: fb.radius
        color: fb.color
        visible: false
    }
    MultiEffect {
        source: shape
        anchors.fill: shape
        autoPaddingEnabled: true
        shadowEnabled: true
        shadowColor: fb.color
        blurMax: 48
        shadowBlur: Math.min(1, fb.blur / 48)
        shadowVerticalOffset: fb.offsetY
    }
}
