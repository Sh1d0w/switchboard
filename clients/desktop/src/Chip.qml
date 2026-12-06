import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A compact pill: model names, capability flags, presets.
Rectangle {
    id: chip
    property alias text: label.text
    property color tint: Ui.muted
    property bool filled: false
    property color ink: filled ? Qt.lighter(tint, 1.15) : tint // the text's and icon's colour
    property bool clickable: false
    property string tip: ""
    signal clicked()
    property string icon: "" // optional, before the text (a name from src/icons)
    implicitWidth: content.implicitWidth + 14
    implicitHeight: 20
    radius: Math.min(10, Math.max(Ui.smallRadius, 4))
    color: filled ? Qt.rgba(tint.r, tint.g, tint.b, hover.hovered && clickable ? 0.28 : 0.18) : "transparent"
    border.color: Qt.rgba(tint.r, tint.g, tint.b, filled ? 0 : 0.55)
    border.width: 1
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Row {
        id: content
        anchors.centerIn: parent
        spacing: 4
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            visible: chip.icon !== ""
            name: chip.icon
            size: 12
            color: label.color
        }
        Text {
            textFormat: Text.PlainText
            id: label
            anchors.verticalCenter: parent.verticalCenter
            color: chip.ink
            font.pixelSize: Ui.fontSmall
        }
    }
    HoverHandler { id: hover; cursorShape: chip.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor }
    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; enabled: chip.clickable; onTapped: chip.clicked() }
    // the tip shows as plain text, whatever it holds (file names from repositories)
    ToolTip {
        id: tt
        visible: hover.hovered && chip.tip !== ""
        delay: 300
        text: chip.tip
        width: Math.min(implicitWidth, 440) // long tips wrap
        contentItem: Text { text: tt.text; textFormat: Text.PlainText; font: tt.font; wrapMode: Text.Wrap; color: tt.Material.foreground }
    }
}
