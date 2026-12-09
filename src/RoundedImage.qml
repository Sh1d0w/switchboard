import QtQuick
import QtQuick.Effects

// An image cropped to fill its box, with rounded corners; it fades in once decoded.
Item {
    id: ri
    property alias source: img.source
    property alias status: img.status
    property real radius: 10
    property int decodeWidth: Math.max(64, Math.round(width * 2)) // sharp on HiDPI, small in memory
    // height / width of the picture itself, once known
    readonly property real aspect: img.implicitWidth > 0 ? img.implicitHeight / img.implicitWidth : 0
    // the picture's size as decoded (its shape; scaled down to decodeWidth)
    readonly property real pictureWidth: img.implicitWidth
    readonly property real pictureHeight: img.implicitHeight

    Image {
        id: img
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        sourceSize.width: ri.decodeWidth
        asynchronous: true
        smooth: true
        visible: false
    }
    MultiEffect {
        anchors.fill: img
        source: img
        maskEnabled: true
        maskSource: mask
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1.0
        opacity: img.status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Ui.slow } }
    }
    Item {
        id: mask
        anchors.fill: parent
        layer.enabled: true
        layer.smooth: true
        visible: false
        Rectangle { anchors.fill: parent; radius: ri.radius; color: "black" }
    }
}
