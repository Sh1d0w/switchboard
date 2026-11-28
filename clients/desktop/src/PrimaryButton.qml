import QtQuick

// The one emphasised action on a surface.
Rectangle {
    id: b
    property alias text: label.text
    property bool quiet: false
    property bool busy: false
    signal clicked()
    implicitWidth: label.implicitWidth + 28
    implicitHeight: 32
    radius: Math.max(Ui.smallRadius, 3)
    opacity: enabled ? 1 : 0.45
    color: quiet ? (hover.hovered ? Ui.selection : "transparent")
                 : (press.pressed ? Qt.darker(Ui.accent, 1.15) : hover.hovered ? Qt.lighter(Ui.accent, 1.08) : Ui.accent)
    border.color: quiet ? Ui.line : "transparent"
    border.width: 1
    scale: press.pressed ? 0.97 : 1
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Behavior on scale { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
    Text {
        id: label
        anchors.centerIn: parent
        color: b.quiet ? Ui.strong : Ui.accentText
        font.pixelSize: Ui.fontBody
        font.weight: Font.DemiBold
        opacity: b.busy ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
    }
    Spinner { anchors.centerIn: parent; running: b.busy; size: 14; tint: b.quiet ? Ui.accent : Ui.accentText }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { id: press; enabled: b.enabled && !b.busy; onTapped: b.clicked() }
}
