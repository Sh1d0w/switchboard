import QtQuick

// The one emphasised action on a surface; quiet for secondary ones (outlined), flat for
// actions repeated in rows (no outline until hovered).
Rectangle {
    id: b
    property alias text: label.text
    property bool quiet: false
    property bool flat: false
    property color tone: Ui.accent // the fill of an emphasised button (Ui.bad: destructive)
    property bool busy: false
    property string icon: "" // a name from the bundled set (see Icon.qml), before the text
    signal clicked()
    implicitWidth: content.implicitWidth + 30
    implicitHeight: 34
    radius: Math.max(Ui.smallRadius, 3)
    opacity: enabled ? 1 : 0.45
    color: quiet ? (hover.hovered ? Ui.selection : "transparent")
                 : (press.pressed ? Qt.darker(tone, 1.15) : hover.hovered ? Qt.lighter(tone, 1.08) : tone)
    border.color: quiet && !flat ? Ui.line : "transparent"
    border.width: 1
    scale: press.pressed ? 0.97 : 1
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Behavior on scale { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
    Row {
        id: content
        anchors.centerIn: parent
        spacing: 6
        opacity: b.busy ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        Icon { visible: b.icon !== ""; name: b.icon; size: 14; color: label.color; anchors.verticalCenter: parent.verticalCenter }
        Text {
            textFormat: Text.PlainText
            id: label
            anchors.verticalCenter: parent.verticalCenter
            color: b.quiet ? (b.flat && !hover.hovered ? Ui.text : Ui.strong) : b.tone === Ui.accent ? Ui.accentText : Ui.bg
            font.pixelSize: Ui.fontBody
            font.weight: Font.DemiBold
        }
    }
    Spinner { anchors.centerIn: parent; running: b.busy; size: 14; tint: b.quiet ? Ui.accent : Ui.accentText }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { id: press; enabled: b.enabled && !b.busy; onTapped: b.clicked() }
}
