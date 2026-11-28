import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// First launch: where the control plane runs. Everything (projects, chats, keys, memory)
// lives there; this app only connects to it, so nothing else shows until it's connected.
Rectangle {
    id: welcome
    color: Ui.bg
    property string choice: "" // "here" | "server"
    property bool busy: false
    property string err: ""

    function startHere() {
        busy = true; err = ""
        backend.runHere((e) => { welcome.busy = false; welcome.err = e || "" })
    }
    function connect() {
        busy = true; err = ""
        // on success the app restarts on that server
        backend.connectTo(url.text, token.text, (e) => { welcome.busy = false; welcome.err = e || "" })
    }

    Flickable {
        anchors.fill: parent
        contentHeight: Math.max(height, col.implicitHeight + 120)
        boundsBehavior: Flickable.StopAtBounds
        ColumnLayout {
            id: col
            width: Math.min(560, parent.width - 64)
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.max(60, (parent.height - implicitHeight) / 2 - 20)
            spacing: 14

            Rectangle { // the app's mark
                width: 44; height: 44
                radius: Math.max(Ui.radius, 10)
                color: Ui.accent
                Text { textFormat: Text.PlainText; anchors.centerIn: parent; text: "⇄"; color: Ui.accentText; font.pixelSize: 24; font.bold: true }
            }
            Text {
                textFormat: Text.PlainText
                Layout.topMargin: 6
                text: qsTr("Where should Switchboard run?")
                color: Ui.strong
                font.pixelSize: 24
                font.weight: Font.DemiBold
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Its control plane keeps your projects, chats, keys and memory, and runs the agents. This app shows it; phones and other computers can connect to the same one and pick up where you left off.")
                color: Ui.muted
                font.pixelSize: Ui.fontBody + 1
                wrapMode: Text.Wrap
                lineHeight: 1.2
            }

            Repeater {
                model: [
                    { key: "server", title: qsTr("On a server"), body: qsTr("Connect to a Switchboard on another machine on your tailnet. Nothing runs here but this app.") },
                    { key: "here", title: qsTr("On this computer"), body: qsTr("Run it here in the background. Your work lives on this computer; other devices can connect to it later.") }
                ]
                Rectangle {
                    id: opt
                    required property var modelData
                    readonly property bool chosen: welcome.choice === modelData.key
                    Layout.fillWidth: true
                    Layout.topMargin: index === 0 ? 10 : 0
                    required property int index
                    implicitHeight: optCol.implicitHeight + 28
                    radius: Math.max(Ui.radius, 10)
                    color: chosen ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.08) : optHover.hovered ? Ui.surface : "transparent"
                    border.color: chosen ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.6) : optHover.hovered ? Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.95) : Ui.line
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                    Behavior on implicitHeight { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                    HoverHandler { id: optHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: if (!welcome.busy) { welcome.choice = opt.modelData.key; welcome.err = "" } }
                    ColumnLayout {
                        id: optCol
                        x: 16; y: 14
                        width: parent.width - 32
                        spacing: 12
                        RowLayout {
                            spacing: 12
                            Rectangle {
                                Layout.alignment: Qt.AlignTop
                                Layout.topMargin: 2
                                width: 16; height: 16; radius: 8
                                color: opt.chosen ? Ui.accent : "transparent"
                                border.color: opt.chosen ? Ui.accent : Ui.muted
                                border.width: 1.5
                                Rectangle { anchors.centerIn: parent; visible: opt.chosen; width: 6; height: 6; radius: 3; color: Ui.accentText }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3
                                Text { textFormat: Text.PlainText; text: opt.modelData.title; color: Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold }
                                Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: opt.modelData.body; color: Ui.muted; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
                            }
                        }

                        // ---- connect to a server ----
                        ColumnLayout {
                            visible: opt.chosen && opt.modelData.key === "server"
                            Layout.fillWidth: true
                            Layout.leftMargin: 28
                            spacing: 8
                            Field { id: url; Layout.fillWidth: true; placeholderText: qsTr("Server, e.g. https://box.your-tailnet.ts.net"); onAccepted: token.forceActiveFocus() }
                            Field { id: token; Layout.fillWidth: true; placeholderText: qsTr("Device token"); echoMode: TextInput.Password; onAccepted: if (url.text.trim() && text.trim()) welcome.connect() }
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: qsTr("Get a token on the server with: sbctl device add “%1”").arg(qsTr("Laptop"))
                                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                            }
                            PrimaryButton {
                                Layout.topMargin: 2
                                text: qsTr("Connect")
                                busy: welcome.busy
                                enabled: url.text.trim() !== "" && token.text.trim() !== ""
                                onClicked: welcome.connect()
                            }
                        }

                        // ---- run it here ----
                        ColumnLayout {
                            visible: opt.chosen && opt.modelData.key === "here"
                            Layout.fillWidth: true
                            Layout.leftMargin: 28
                            spacing: 8
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: qsTr("It starts now and with every login (switchboardd, a user service). It needs Docker.")
                                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                            }
                            PrimaryButton { text: qsTr("Start it here"); busy: welcome.busy; onClicked: welcome.startHere() }
                        }

                        Text {
                            textFormat: Text.PlainText
                            visible: opt.chosen && welcome.err !== ""
                            Layout.fillWidth: true
                            Layout.leftMargin: 28
                            text: welcome.err
                            color: Ui.bad; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                        }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.topMargin: 4
                text: qsTr("You can change this later in Settings → Devices.")
                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
            }
        }
    }
}
