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
                        Layout.maximumWidth: Math.ceil(implicitWidth)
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
            Text { textFormat: Text.PlainText; text: qsTr("Server version"); color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1 }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: backend.server.version || "—"
                color: backend.server.version ? Ui.text : Ui.secondary
                font.pixelSize: Ui.fontSmall + 1
                font.family: backend.server.version ? Ui.mono : Qt.application.font.family
                elide: Text.ElideRight
            }
            Text { textFormat: Text.PlainText; text: qsTr("This app"); color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1 }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: backend.appVersion; color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono; elide: Text.ElideRight }
            Text { textFormat: Text.PlainText; text: qsTr("Installs"); color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; visible: swbctl.version !== "" }
            Text { // the release Update server puts on the server: the swbctl this app pins
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: swbctl.version !== ""
                text: qsTr("Switchboard %1").arg(swbctl.version)
                color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono; elide: Text.ElideRight
            }
        }
        Text { // the server speaks a newer API level: everything works; a newer app has more
            objectName: "appOlderLine"
            visible: backend.serverUpdate === "app-older"
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: qsTr("The server is newer than this app: everything works, and an app update brings what's new.")
            color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
        }
    }

    // development settings that bypass the pinned release: said plainly while one is set
    SettingsCard {
        objectName: "devNotice"
        visible: swbctl.devNotice !== ""
        tone: Ui.warn
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Icon { name: "wrench"; size: 18; color: Ui.warn; Layout.alignment: Qt.AlignTop }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("Development settings are in use")
                    color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap // (a long path still breaks where it must)
                    text: swbctl.devNotice
                    color: Ui.text; font.pixelSize: Ui.fontSmall + 1
                }
            }
        }
    }

    // the server and this app don't fit: what to do about it
    SettingsCard {
        visible: ["update", "package", "by-hand", "app-too-old", "server-too-old"].indexOf(backend.serverUpdate) >= 0
        tone: ["update", "package", "by-hand"].indexOf(backend.serverUpdate) >= 0 ? Ui.accent : Ui.bad
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Icon {
                readonly property bool offer: ["update", "package", "by-hand"].indexOf(backend.serverUpdate) >= 0
                name: offer ? "download" : "triangle-alert"
                size: 18
                color: offer ? Ui.accent : Ui.bad
                Layout.alignment: Qt.AlignVCenter
            }
            Text {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Ui.strong; font.pixelSize: Ui.fontBody
                text: backend.updating !== "" ? backend.updating : ({
                    "update": qsTr("The server runs an older version. Update it to Switchboard %1: chats keep running, and machines follow on their own.").arg(swbctl.version),
                    "package": qsTr("The server runs an older version, installed there by a package: update the package on the server."),
                    "by-hand": qsTr("The server runs a build from before Switchboard's releases. Update it once on its computer (run swbctl setup server there again); after that, this app updates it."),
                    "app-too-old": qsTr("This app is too old for this server: update the app."),
                    "server-too-old": backend.canUpdateServer ? qsTr("The server is too old for this app. Update it to Switchboard %1: chats keep running.").arg(swbctl.version)
                                                               : qsTr("The server is too old for this app, and it can't update itself: update it on its computer.")
                })[backend.serverUpdate] || ""
            }
            PrimaryButton {
                Layout.alignment: Qt.AlignVCenter
                visible: backend.serverUpdate === "update" || (backend.serverUpdate === "server-too-old" && backend.canUpdateServer)
                text: qsTr("Update server")
                busy: backend.updating !== ""
                enabled: backend.updating === ""
                onClicked: {
                    pane.err = ""
                    backend.updateServer((e) => pane.err = e || "")
                }
            }
            PrimaryButton {
                objectName: "updateStop"
                Layout.alignment: Qt.AlignVCenter
                visible: backend.canStopWork && backend.updating !== "" && swbctl.state !== "downloading" // (the tools step has its own Cancel)
                quiet: true
                icon: "x"
                text: qsTr("Stop")
                onClicked: backend.stopWork()
            }
        }
        ToolsStep { Layout.fillWidth: true; visible: active && (backend.updating !== "" || swbctl.state === "failed") }
    }

    // ---- how the server is reached (read-only: it changes from the server's shell only) ----
    SettingsSection {
        id: netSec
        readonly property var net: backend.server.network || null
        visible: net !== null
        title: qsTr("Network")
        description: qsTr("Every device that reaches the server can use and manage it, so it's reachable on this network only. It changes only on the server: run the setup again, or change the service's flags (see the docs: Networks).")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: Ui.networkName(netSec.net ? netSec.net.kind : "")
                description: netSec.net ? ({
                    local: qsTr("Listens on the server's 127.0.0.1 only: this computer, or an SSH tunnel to it."),
                    tailscale: qsTr("Published on your tailnet with tailscale serve (HTTPS)."),
                    headscale: qsTr("On your Headscale network."),
                    proxy: qsTr("Behind a reverse proxy that is itself bound to your mesh (HTTPS).")
                })[netSec.net.kind] || qsTr("Listens on the mesh's interface, open to every device on that mesh.") : ""
                controlWidth: 160
                Chip {
                    icon: netSec.net && netSec.net.kind === "local" ? "laptop" : "shield-check"
                    text: netSec.net && netSec.net.kind === "local" ? qsTr("No network") : qsTr("Mesh only")
                    tint: Ui.ok
                    implicitHeight: 24
                }
            }
            SettingRow {
                divider: true
                title: qsTr("Addresses")
                description: qsTr("What other devices and machines use; the first one is the main one.")
                controlWidth: 0
                below: ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Repeater {
                        model: netSec.net ? netSec.net.urls : []
                        RowLayout {
                            required property string modelData
                            required property int index
                            Layout.fillWidth: true
                            spacing: 2
                            Icon { name: "globe"; size: 13; color: Ui.muted; Layout.rightMargin: 6 }
                            Text { textFormat: Text.PlainText; Layout.fillWidth: true; Layout.maximumWidth: Math.ceil(implicitWidth); text: modelData; color: Ui.text; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1; elide: Text.ElideMiddle }
                            CopyButton { text: modelData; tip: qsTr("Copy the address") }
                            Item { Layout.fillWidth: true }
                        }
                    }
                }
            }
            SettingRow {
                divider: true
                title: qsTr("Listeners")
                description: qsTr("Where the server takes connections. A mesh listener accepts only its interface's own networks.")
                controlWidth: 0
                below: ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Repeater {
                        model: netSec.net ? netSec.net.listeners : []
                        RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 10
                            Icon {
                                Layout.alignment: Qt.AlignTop
                                Layout.topMargin: 2
                                name: modelData.kind === "loopback" ? "laptop" : "network"
                                size: 14
                                color: modelData.up ? Ui.ok : Ui.bad
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: modelData.kind === "loopback" ? qsTr("Loopback (this computer)") : qsTr("Interface %1").arg(modelData.interface)
                                    color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.Medium
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    visible: (modelData.addresses || []).length > 0
                                    text: (modelData.addresses || []).join("  ")
                                    color: Ui.text; font.family: Ui.mono; font.pixelSize: Ui.fontSmall
                                    elide: Text.ElideRight
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    visible: (modelData.sources || []).length > 0
                                    text: qsTr("From %1 only").arg((modelData.sources || []).join(", "))
                                    color: Ui.secondary; font.pixelSize: Ui.fontSmall
                                    wrapMode: Text.Wrap
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    visible: !!modelData.error
                                    text: modelData.error || ""
                                    color: Ui.bad; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    SettingsSection {
        title: qsTr("Devices")
        description: backend.remoteServer
            ? qsTr("Projects, chats, memory and settings live on the server: every app connected to it shows the same, and you continue where you left off.")
            : qsTr("Projects, chats, memory and settings live on this computer. Change server to move to one on your mesh.")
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
