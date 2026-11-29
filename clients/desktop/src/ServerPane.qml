import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Server: the server this app uses, both versions (and what to do when they
// differ), and changing server. Everything lives on the server, so every app connected to
// it shows the same.
ColumnLayout {
    id: pane
    spacing: 28
    property string err: ""

    // ---- where this app is connected ----
    SettingsCard {
        padding: 20
        spacing: 16
        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            IconTile {
                size: 48
                icon: backend.remoteServer ? "server" : "laptop"
                status: backend.connected ? Ui.ok : Ui.bad
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Text {
                    textFormat: Text.PlainText
                    text: backend.remoteServer ? qsTr("Connected to a server") : qsTr("Connected to this computer's server")
                    color: Ui.strong
                    font.pixelSize: Ui.fontLarge
                    font.weight: Font.DemiBold
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        Layout.maximumWidth: implicitWidth
                        text: backend.serverUrl
                        color: Ui.text
                        font.pixelSize: Ui.fontSmall + 1
                        font.family: Ui.mono
                        elide: Text.ElideMiddle
                    }
                    CopyButton { text: backend.serverUrl; tip: qsTr("Copy the address") }
                    Item { Layout.fillWidth: true }
                }
            }
            Chip {
                Layout.alignment: Qt.AlignTop
                icon: backend.connected ? "circle-check" : "wifi-off"
                text: backend.connected ? qsTr("Online") : qsTr("Not reachable")
                tint: backend.connected ? Ui.ok : Ui.bad
                implicitHeight: 24
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
        GridLayout { // the versions
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 24
            rowSpacing: 8
            Text { textFormat: Text.PlainText; text: qsTr("Server version"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: backend.server.version || "—"
                color: backend.server.version ? Ui.text : Ui.muted
                font.pixelSize: Ui.fontSmall + 1
                font.family: backend.server.version ? Ui.mono : Qt.application.font.family
                elide: Text.ElideRight
            }
            Text { textFormat: Text.PlainText; text: qsTr("This app"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: backend.appVersion; color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono; elide: Text.ElideRight }
        }
    }

    // the server and this app are different versions: what to do about it
    SettingsCard {
        visible: backend.serverUpdate !== ""
        tone: Ui.accent
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Icon { name: backend.serverUpdate === "app-older" ? "triangle-alert" : "download"; size: 18; color: Ui.accent; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Ui.strong; font.pixelSize: Ui.fontBody
                text: backend.updating !== "" ? backend.updating : ({
                    "update": qsTr("The server runs an older version. Update it to this app's: chats keep running, and machines follow on their own."),
                    "restart": qsTr("A newer version is installed on this computer. Restart the server to use it: chats keep running."),
                    "package": qsTr("The server runs an older version, installed there by a package: update the package on the server."),
                    "app-older": qsTr("This app is older than the server. Update it: make install in the Switchboard checkout.")
                })[backend.serverUpdate] || ""
            }
            PrimaryButton {
                visible: backend.serverUpdate === "update" || backend.serverUpdate === "restart"
                text: backend.serverUpdate === "update" ? qsTr("Update server") : qsTr("Restart server")
                busy: backend.updating !== ""
                enabled: backend.updating === ""
                onClicked: {
                    pane.err = ""
                    const done = (e) => pane.err = e || ""
                    if (backend.serverUpdate === "update") backend.updateServer(done)
                    else backend.restartServer(done)
                }
            }
        }
    }

    SettingsSection {
        title: qsTr("Devices")
        description: backend.remoteServer
            ? qsTr("Projects, chats, memory and settings live on the server: every app connected to it shows the same, and you continue where you left off.")
            : qsTr("Projects, chats, memory and settings live on this computer. Change server to move to one on your network.")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                visible: backend.remoteServer
                title: qsTr("Add another device")
                description: qsTr("Enter this server's address in Switchboard on another computer or a phone.")
                controlWidth: 160
                PrimaryButton {
                    quiet: true
                    text: copied.running ? qsTr("Copied") : qsTr("Copy address")
                    icon: copied.running ? "check" : "copy"
                    onClicked: { clipboard.copy(backend.serverUrl); copied.restart() }
                    Timer { id: copied; interval: 1500 }
                }
            }
            SettingRow {
                divider: backend.remoteServer
                title: qsTr("Change server")
                description: qsTr("Connect this app to a different Switchboard server.")
                controlWidth: 160
                ConfirmButton {
                    flat: false
                    text: qsTr("Change server")
                    icon: "arrow-left-right"
                    confirmText: qsTr("Change server?")
                    onConfirmed: backend.chooseServer()
                }
            }
        }
    }

    ErrorBanner { text: pane.err; onDismissed: pane.err = "" }
}
