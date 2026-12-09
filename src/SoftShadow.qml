import QtQuick

// A soft shadow under a rounded rectangle (fill it over the rectangle, below it). Qt 6.9's
// RectangularShadow draws it exactly and cheaply; older Qt (Debian 13 has 6.8, which agents'
// containers use to build and test this app) gets the same look from MultiEffect.
//   SoftShadow { anchors.fill: card; radius: card.radius; offsetY: 6; blur: 24; color: … }
Item {
    id: shadow
    property real radius: 0
    property real offsetY: 0
    property real blur: 20
    property color color: Qt.rgba(0, 0, 0, 0.4)
    Loader {
        id: impl
        anchors.fill: parent
        source: Ui.rectangularShadow ? "SoftShadowNative.qml" : "SoftShadowFallback.qml"
        onLoaded: {
            item.radius = Qt.binding(() => shadow.radius)
            item.offsetY = Qt.binding(() => shadow.offsetY)
            item.blur = Qt.binding(() => shadow.blur)
            item.color = Qt.binding(() => shadow.color)
        }
    }
}
