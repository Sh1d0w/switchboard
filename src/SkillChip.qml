import QtQuick

// A skill's name as a small accent pill: on a message sent as /name, and in the composer
// while a message starts with one.
//   SkillChip { name: "bootstrap" }
Rectangle {
    id: chip
    property string name: ""
    property string prefix: qsTr("skill")
    implicitWidth: row.implicitWidth + 14
    implicitHeight: 20
    width: implicitWidth
    height: implicitHeight
    radius: height / 2
    color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.16)
    border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5
        Icon { name: "wand-sparkles"; size: 11; color: Ui.accentInk; anchors.verticalCenter: parent.verticalCenter }
        Text {
            textFormat: Text.PlainText
            anchors.verticalCenter: parent.verticalCenter
            text: chip.prefix
            color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.8)
            font.pixelSize: Ui.fontSmall
            visible: chip.prefix !== ""
        }
        Text {
            textFormat: Text.PlainText
            anchors.verticalCenter: parent.verticalCenter
            text: "/" + chip.name
            color: Ui.accentInk
            font.pixelSize: Ui.fontSmall
            font.family: Ui.mono
            font.weight: Font.DemiBold
        }
    }
}
