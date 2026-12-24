import QtQuick

// Makes a row or a link that is clicked reachable from the keyboard inside a modal: Tab stops on
// it, Up and Down go to the ones beside it, Enter and Space press it.
//   KeyPress { onPressed: mv.openFile(path) }
Item {
    id: kp
    property bool inset: true
    property real corner: Ui.smallRadius
    signal pressed()
    anchors.fill: parent
    activeFocusOnTab: (Ui.modals > 0 || activeFocus)
    function press(e) { if (!e.isAutoRepeat) kp.pressed() }
    // (only between rows: past the last one the focus stays)
    function step(forward) {
        const next = nextItemInFocusChain(forward)
        if (next && next.beside !== undefined) next.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
    }
    readonly property bool beside: true
    Keys.onReturnPressed: (e) => press(e)
    Keys.onEnterPressed: (e) => press(e)
    Keys.onSpacePressed: (e) => press(e)
    Keys.onDownPressed: step(true)
    Keys.onUpPressed: step(false)
    FocusRing { inset: kp.inset; corner: kp.corner }
}
