import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

// The composer's paperclip: picks files to attach, several at once.
Item {
    id: ab
    signal picked(var urls)
    implicitWidth: 28
    implicitHeight: 28
    Rectangle {
        anchors.fill: parent
        radius: Ui.smallRadius
        color: hover.hovered ? Ui.selection : "transparent"
        Behavior on color { ColorAnimation { duration: Ui.fast } }
    }
    ClipIcon {
        anchors.centerIn: parent
        size: 16
        tint: hover.hovered ? Ui.strong : Ui.muted
        rotation: hover.hovered ? -12 : 0
        Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: dialog.open() }
    ToolTip.visible: hover.hovered
    ToolTip.text: qsTr("Attach files — or drop them here, or paste an image")
    ToolTip.delay: 500
    FileDialog {
        id: dialog
        title: qsTr("Attach files")
        fileMode: FileDialog.OpenFiles
        onAccepted: ab.picked(selectedFiles)
    }
}
