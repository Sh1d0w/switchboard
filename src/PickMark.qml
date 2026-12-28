import QtQuick

// The filled dot on the picked one of a few cards.
Rectangle {
    id: mark
    property bool on: false
    implicitWidth: 18
    implicitHeight: 18
    radius: height / 2
    color: on ? Ui.accent : "transparent"
    border.width: on ? 0 : 1.5
    border.color: Ui.line
    Behavior on color { ColorAnimation { duration: Ui.normal } }
    Icon {
        anchors.centerIn: parent
        name: "check"; size: 12; color: Ui.accentText
        opacity: mark.on ? 1 : 0
        scale: mark.on ? 1 : 0.5
        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
        Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
    }
}
