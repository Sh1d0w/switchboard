import QtQuick
import QtQuick.Controls

// A quiet text-glyph button with a hover wash and tooltip.
Item {
    id: btn
    property string glyph: ""
    property string tip: ""
    property color tint: Ui.text
    property bool active: false
    signal clicked()
    implicitWidth: 28
    implicitHeight: 28
    Rectangle {
        anchors.fill: parent
        radius: Ui.smallRadius
        color: btn.active ? Ui.accentSoft : hover.hovered ? Ui.selection : "transparent"
        Behavior on color { ColorAnimation { duration: Ui.fast } }
    }
    Text {
        anchors.centerIn: parent
        text: btn.glyph
        color: btn.active ? Ui.accent : hover.hovered ? Ui.strong : btn.tint
        font.pixelSize: 15
        Behavior on color { ColorAnimation { duration: Ui.fast } }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    // ReleaseWithinBounds takes the tap, so a handler on a row around the button doesn't fire too
    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: btn.clicked() }
    ToolTip.visible: hover.hovered && btn.tip !== ""
    ToolTip.text: btn.tip
    ToolTip.delay: 500
}
