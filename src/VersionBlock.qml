import QtQuick
import QtQuick.Layouts

// The server and this app can't work together (their API levels: versions.md): this app is too
// old for the server (it answers 426), or the server is too old for this app. Nothing else can
// be done here until one of them is updated, so this covers the window and says which.
Rectangle {
    id: vb
    signal openServerSettings()
    readonly property string kind: backend.serverUpdate // "app-too-old" | "server-too-old"
    readonly property bool canUpdate: kind === "server-too-old" && backend.canUpdateServer
    property string err: ""
    property bool yielded: false // (Settings shows over the block: the server's address is there)
    readonly property bool active: kind === "app-too-old" || kind === "server-too-old"
    visible: active && !yielded
    color: Ui.bg
    MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.AllButtons } // (nothing under it)

    ColumnLayout {
        width: Math.min(520, parent.width - 64)
        anchors.centerIn: parent
        spacing: 14
        Rectangle {
            Layout.preferredWidth: 48; Layout.preferredHeight: 48; radius: height / 2
            color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.14)
            Icon { anchors.centerIn: parent; name: "triangle-alert"; size: 24; color: Ui.warn }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: vb.kind === "app-too-old" ? qsTr("This app is too old for this server") : qsTr("This server is too old for this app")
            color: Ui.strong; font.pixelSize: Ui.fontHead; font.weight: Font.DemiBold
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            lineHeight: 1.2
            color: Ui.muted; font.pixelSize: Ui.fontLarge
            text: vb.kind === "app-too-old"
                  ? qsTr("The server (%1) no longer works with this version of the app. Update the app — after it updates, you'll be walked through pairing this app with the server. Your work on the server is untouched.").arg(backend.server.version || "")
                  : vb.canUpdate ? qsTr("The server (%1) is older than this app works with. Update it to Switchboard %2: chats keep running, and machines follow on their own.").arg(backend.server.version || "").arg(swbctl.version)
                                 : qsTr("The server (%1) is older than this app works with, and it can't update itself: update it on its computer.").arg(backend.server.version || "")
        }
        ToolsStep { Layout.fillWidth: true; visible: active && vb.canUpdate }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: backend.updating !== "" || vb.err !== ""
            wrapMode: Text.Wrap
            text: vb.err !== "" ? vb.err : backend.updating
            color: vb.err !== "" ? Ui.bad : Ui.strong; font.pixelSize: Ui.fontBody
        }
        RowLayout {
            spacing: 10
            PrimaryButton {
                visible: vb.canUpdate
                icon: "download"
                text: qsTr("Update server")
                busy: backend.updating !== ""
                enabled: backend.updating === ""
                onClicked: { vb.err = ""; backend.updateServer((e) => vb.err = e || "") }
            }
            PrimaryButton { visible: backend.canStopWork && vb.canUpdate && swbctl.state !== "downloading"; quiet: true; icon: "x"; text: qsTr("Stop"); onClicked: backend.stopWork() }
            PrimaryButton { objectName: "versionSettings"; quiet: true; icon: "settings"; text: qsTr("Server settings"); onClicked: vb.openServerSettings() }
        }
    }
}
