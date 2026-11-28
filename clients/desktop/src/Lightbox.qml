import QtQuick

// Full-window image view. Click or Esc closes it.
Rectangle {
    id: box
    property string url: ""
    property bool shown: false
    function show(u) { url = u; shown = true }
    function hide() { shown = false }
    anchors.fill: parent
    color: Qt.rgba(0, 0, 0, 0.86)
    opacity: shown ? 1 : 0
    visible: opacity > 0
    z: 200
    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
    Image {
        anchors.fill: parent
        anchors.margins: 40
        source: box.url
        sourceSize.width: 2560
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        scale: box.shown ? 1 : 0.96
        Behavior on scale { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
    }
    TapHandler { onTapped: box.hide() }
}
