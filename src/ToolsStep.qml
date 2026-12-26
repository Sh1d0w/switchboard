import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts

// "Getting Switchboard's tools": the one-time download of the swbctl this app pins (swbctl),
// while it runs, and what to do when it can't: the reason, Try again, and a file to choose
// instead (a swbctl downloaded by hand; it must be the very file the app pins).
ColumnLayout {
    id: ts
    readonly property string st: swbctl.state
    // shown while it downloads, and after it failed (until it works)
    readonly property bool active: st === "downloading" || st === "failed"
    visible: active
    spacing: 8

    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Rectangle {
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: 28; Layout.preferredHeight: 28; radius: height / 2
            color: ts.st === "failed" ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.14) : Ui.accentSoft
            Icon {
                anchors.centerIn: parent
                name: ts.st === "failed" ? "triangle-alert" : "download"
                size: 15
                color: ts.st === "failed" ? Ui.bad : Ui.accentInk
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            Text {
                textFormat: Text.PlainText
                text: qsTr("Getting Switchboard's tools")
                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
            }
            Text {
                objectName: "toolsDetail"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: ts.st === "failed" ? Ui.strong : Ui.muted
                font.pixelSize: Ui.fontBody
                text: ts.st === "failed" ? swbctl.error
                    : swbctl.total > 0 ? qsTr("swbctl %1, once: %2 of %3 MB").arg(swbctl.version).arg((swbctl.received / 1048576).toFixed(1)).arg((swbctl.total / 1048576).toFixed(1))
                    : qsTr("swbctl %1, once").arg(swbctl.version)
            }
            RowLayout {
                visible: ts.st === "downloading"
                Layout.fillWidth: true
                Layout.topMargin: 2
                spacing: 10
                Rectangle { // how far the download is
                    Layout.fillWidth: true
                    Layout.preferredHeight: 4; radius: height / 2
                    color: Ui.line
                    Rectangle {
                        height: parent.height; radius: height / 2
                        color: Ui.accent
                        width: swbctl.total > 0 ? parent.width * Math.min(1, swbctl.received / swbctl.total) : 0
                        Behavior on width { NumberAnimation { duration: Ui.normal } }
                    }
                }
                PrimaryButton { objectName: "toolsCancel"; quiet: true; icon: "x"; text: qsTr("Cancel"); onClicked: swbctl.cancel() }
            }
            RowLayout {
                visible: ts.st === "failed"
                Layout.topMargin: 2
                spacing: 8
                PrimaryButton { objectName: "toolsRetry"; quiet: true; icon: "refresh-cw"; text: qsTr("Try again"); onClicked: swbctl.retry() }
                PrimaryButton {
                    objectName: "toolsChoose"
                    visible: swbctl.canChoose
                    quiet: true
                    icon: "file"
                    text: qsTr("Choose a file…")
                    onClicked: picker.open()
                }
            }
        }
    }
    FileDialog {
        id: picker
        title: qsTr("The swbctl file for this computer (swbctl-linux-…)")
        fileMode: FileDialog.OpenFile
        onAccepted: swbctl.chooseFile(selectedFile)
    }
}
