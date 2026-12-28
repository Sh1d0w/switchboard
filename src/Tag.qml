import QtQuick

// A small label in a tinted box: a role, a project, a state (the Dashboard, the Overview panel).
//   Tag { text: qsTr("Draft"); tone: Ui.muted }
Rectangle {
    id: tag
    property string text: ""
    property color tone: Ui.muted
    property bool mono: false
    radius: Ui.thumbCorner
    color: Qt.rgba(tone.r, tone.g, tone.b, 0.14)
    implicitWidth: tagText.implicitWidth + 12
    implicitHeight: 20
    Text {
        id: tagText
        anchors.centerIn: parent
        textFormat: Text.PlainText
        text: tag.text
        color: Ui.chipInk(tag.tone)
        font.pixelSize: Ui.fontSmall; font.family: tag.mono ? Ui.mono : font.family
    }
}
