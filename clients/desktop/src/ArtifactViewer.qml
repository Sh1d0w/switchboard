import QtQuick
import QtQuick.Controls

// The open artifact, large over the window — the one place an artifact shows (Main.qml opens
// it from any click that opens one): the same view, with room to read. Its toggle fills the
// whole window (fullWindow) — the design canvas gets the room of a canvas. It shows only while
// an artifact is open (closing or deleting one closes it) and takes the artifact with it on
// Esc, a click outside or its close button; never while an edit is unsaved.
Popup {
    id: viewer
    readonly property bool artifactOpen: backend.artifact.id !== undefined
    readonly property alias panel: big
    property bool fullWindow: false
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: fullWindow ? (parent ? parent.width : 1200) : Math.min(1400, (parent ? parent.width : 1200) - 80)
    height: fullWindow ? (parent ? parent.height : 800) : (parent ? parent.height : 800) - 80
    modal: true
    focus: true // (Esc reaches it at once)
    padding: 0
    closePolicy: big.editing || big.feedbackDirty ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.55) }
    background: Rectangle { color: Ui.sidebar; radius: viewer.fullWindow ? 0 : Ui.radius; border.color: Ui.line }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Ui.fast } }
    onArtifactOpenChanged: if (!artifactOpen) close()
    onClosed: {
        fullWindow = false // (reopening starts in the large view)
        if (backend.artifact.id !== undefined)
            backend.closeArtifact() // (the large view is where an artifact shows: closing it closes the artifact)
    }
    contentItem: ArtifactPanel {
        id: big
        objectName: "bigArtifact"
        fullWindow: viewer.fullWindow
        visible: viewer.visible
        radius: Ui.radius
        onDismissRequested: viewer.close()
        onFullWindowRequested: viewer.fullWindow = !viewer.fullWindow
    }
}
