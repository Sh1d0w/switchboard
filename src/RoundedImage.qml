import QtQuick
import QtQuick.Effects

// An image cropped to fill its box (or whole in it: fillMode), with rounded corners; it fades in once decoded. The corners
// come from a MultiEffect mask; Qt Quick's software renderer (no GPU: some VMs and remote
// sessions) draws no shader effects, so there the picture shows plainly, square-cornered.
Item {
    id: ri
    readonly property bool software: GraphicsInfo.api === GraphicsInfo.Software
    property alias source: img.source
    property alias status: img.status
    property alias fillMode: img.fillMode
    property real radius: Ui.cardCorner
    property int decodeWidth: Math.max(64, Math.round(width * 2)) // sharp on HiDPI, small in memory
    property int decodeHeight: 0 // (a long picture's limit; 0: none)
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
        sourceSize.height: ri.decodeHeight
        asynchronous: true
        smooth: true
        visible: ri.software
        opacity: !ri.software || status === Image.Ready ? 1 : 0
        Behavior on opacity { enabled: ri.software; NumberAnimation { duration: Ui.slow } }
    }
    MultiEffect {
        visible: !ri.software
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
        layer.enabled: !ri.software
        layer.smooth: true
        visible: false
        Rectangle { anchors.fill: parent; radius: ri.radius; color: "black" }
    }
}
