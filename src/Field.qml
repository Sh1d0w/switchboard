import QtQuick
import QtQuick.Controls.Basic as B

// A one-line input, the height of the buttons beside it: quiet until hovered, the accent
// when it has focus. The label goes above it (FieldLabel) or in the placeholder, never both.
B.TextField {
    id: f
    implicitHeight: 34
    leftPadding: 11
    rightPadding: 11
    topPadding: 0
    bottomPadding: 0
    verticalAlignment: TextInput.AlignVCenter
    font.pixelSize: Ui.fontBody
    color: Ui.strong
    placeholderTextColor: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.75)
    selectionColor: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
    selectedTextColor: Ui.strong
    selectByMouse: true
    opacity: enabled ? 1 : 0.5
    background: Rectangle {
        radius: Math.max(Ui.smallRadius, 3)
        color: f.readOnly ? "transparent" : Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
        border.width: 1
        border.color: f.activeFocus ? Ui.accent : hover.hovered ? Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.95) : Ui.line
        Behavior on border.color { ColorAnimation { duration: Ui.fast } }
        HoverHandler { id: hover; cursorShape: Qt.IBeamCursor }
    }
}
