import QtQuick
import QtQuick.Dialogs

// The composer's paperclip: picks files to attach, several at once.
IconButton {
    id: ab
    signal picked(var urls)
    icon: "paperclip"
    tint: Ui.muted
    tip: qsTr("Attach files (or drop them here, or paste an image)")
    onClicked: dialog.open()
    FileDialog {
        id: dialog
        title: qsTr("Attach files")
        fileMode: FileDialog.OpenFiles
        onAccepted: ab.picked(selectedFiles)
    }
}
