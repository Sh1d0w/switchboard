import QtQuick

// What dims the window behind a modal: Overlay.modal: ModalBackdrop {}
Rectangle {
    color: Qt.rgba(0, 0, 0, 0.5)
    Behavior on opacity {
        id: fade
        NumberAnimation { duration: fade.targetValue > 0 ? Ui.modalIn : Ui.modalOut }
    }
}
