import QtQuick
import QtQuick.Controls
import Switchboard

// A quiet icon button with a hover wash and tooltip.
//   IconButton { icon: "settings"; tip: qsTr("Settings") }
Item {
    id: btn
    property string icon: ""   // a name from the bundled set (see Icon.qml)
    property int iconSize: 16
    property string tip: ""
    property string keys: ""   // its shortcut, as key caps after the tip ("Ctrl+,")
    property color tint: Ui.text
    property color hoverTint: Ui.strong // (Ui.bad for a destructive action)
    property bool active: false
    signal clicked()
    implicitWidth: 28
    implicitHeight: 28
    Accessible.role: Accessible.Button
    Accessible.name: tip
    Accessible.onPressAction: btn.clicked()
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: btn.active ? Ui.accentSoft : hover.hovered ? Ui.lit : "transparent"
        Behavior on color { ColorAnimation { duration: Ui.fast } }
    }
    Icon {
        anchors.centerIn: parent
        name: btn.icon
        size: btn.iconSize
        color: btn.active ? Ui.accentInk : hover.hovered ? btn.hoverTint : btn.tint
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    function press(e) { if (!e.isAutoRepeat) btn.clicked() }
    activeFocusOnTab: Ui.modals > 0 || activeFocus
    Keys.onReturnPressed: (e) => press(e)
    Keys.onEnterPressed: (e) => press(e)
    Keys.onSpacePressed: (e) => press(e)
    FocusRing { inset: true; corner: height / 2 }
    // ReleaseWithinBounds takes the tap, so a handler on a row around the button doesn't fire too
    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: btn.clicked() }
    Tip.shown: btn.visible && (hover.hovered || btn.activeFocus && Ui.showsFocus) && btn.tip !== ""
    Tip.text: btn.tip
    Tip.keys: btn.keys
}
