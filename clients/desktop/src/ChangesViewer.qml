import QtQuick
import QtQuick.Controls

// The open chat's changes, large over the window (the Changes tab's "Open large"): the files
// in a column beside the diff, with room to read and review. It starts where the side panel
// was (repository, file, scroll position: Review keeps that) and hands the choice back when it
// closes on Esc, a click outside or its own button. A comment being written stays in Review.
Popup {
    id: viewer
    property Item source: null // the side panel's ChangesView
    readonly property alias view: big
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(1600, (parent ? parent.width : 1200) - 80)
    height: (parent ? parent.height : 800) - 80
    modal: true
    focus: true // (Esc reaches it at once)
    padding: 0
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.55) }
    background: Rectangle { color: Ui.sidebar; radius: Ui.radius; border.color: Ui.line }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Ui.fast } }
    onAboutToShow: if (source) big.takeFrom(source)
    onClosed: if (source) source.takeFrom(big)
    contentItem: ChangesView {
        id: big
        objectName: "bigChanges"
        large: true
        visible: viewer.visible
        onDismissRequested: viewer.close()
    }
}
