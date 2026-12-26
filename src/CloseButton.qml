import QtQuick

// The close button of a modal's header (the RepoPicker corner close's pattern, for the inline
// cases): the hover wash and the icon colour are its only feedback — no tooltip, which floats
// above the button and half outside the modal's top edge — and the wash is the accent tint,
// because a plain selection wash on the modal's own background is nearly invisible and the
// button then feels dead under the cursor. The hit area is the visual (32px): in a header row
// nothing overlaps it, so there is no dead ring to cover. Tests find the parts as
// <objectName>Wash and <objectName>Icon — closeButtonWash/closeButtonIcon when the button is
// unnamed — and read closeHovered.
//   CloseButton { objectName: "automationsClose"; onClicked: br.pressEscape() }
Item {
    id: btn
    signal clicked()
    // The part-name prefix: an unnamed button must not degrade its parts to bare "Wash"/"Icon".
    readonly property string partBase: objectName !== "" ? objectName : "closeButton"
    readonly property bool closeHovered: hover.hovered
    implicitWidth: 32
    implicitHeight: 32
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Close")
    Accessible.onPressAction: btn.clicked()
    Rectangle {
        objectName: btn.partBase + "Wash"
        anchors.fill: parent
        radius: height / 2
        color: hover.hovered ? Ui.accentSoft : "transparent"
        Behavior on color { ColorAnimation { duration: Ui.fast } }
    }
    Icon {
        objectName: btn.partBase + "Icon"
        anchors.centerIn: parent
        name: "x"
        size: 18
        color: hover.hovered ? Ui.strong : Ui.text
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
}
