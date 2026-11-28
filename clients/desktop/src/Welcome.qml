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
    property bool manual: false // "On a server": connect to one already running, not set one up
    property string sshTarget: ""
    readonly property bool settingUp: hostSetup.state !== "idle"
    property bool restoring: false // "Restore from a backup" (WelcomeRestore.qml)

    function setUp(target) {
        err = ""
        sshTarget = target.trim()
        hostSetup.setupServer(sshTarget)
    }
    Connections {
        target: hostSetup
        // set up: connect to it (the app restarts on it)
        function onFinished(result) {
            if (!welcome.visible || !result.url) return
            finishTimer.result = result
            finishTimer.start()
        }
    }
    Timer { // a moment to see it's done
        id: finishTimer
        property var result: ({})
        interval: 1400
        onTriggered: backend.connectTo(result.url, (e) => { welcome.err = e || ""; hostSetup.cancel() })
    }

    function startHere() {
        busy = true; err = ""
        backend.runHere((e) => { welcome.busy = false; welcome.err = e || "" })
    }
    function connect() {
        busy = true; err = ""
        // on success the app restarts on that server
        backend.connectTo(url.text, (e) => { welcome.busy = false; welcome.err = e || "" })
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
            visible: opacity > 0
            opacity: welcome.settingUp || welcome.restoring ? 0 : 1
            Behavior on opacity { NumberAnimation { duration: Ui.slow; easing.type: Easing.InOutCubic } }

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

                        // ---- set one up over SSH ----
                        ColumnLayout {
                            visible: opt.chosen && opt.modelData.key === "server" && !welcome.manual
                            Layout.fillWidth: true
                            Layout.leftMargin: 28
                            spacing: 8
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: qsTr("Switchboard sets it up for you over SSH, with your keys: it installs what's missing, starts it, puts it on your tailnet and connects this app.")
                                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Field { id: ssh; Layout.fillWidth: true; placeholderText: qsTr("SSH address, like user@host"); onAccepted: if (text.trim()) welcome.setUp(text) }
                                PrimaryButton { text: qsTr("Set it up"); enabled: ssh.text.trim() !== ""; onClicked: welcome.setUp(ssh.text) }
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: qsTr("I already have one running")
                                color: mHover.hovered ? Ui.strong : Ui.link
                                font.pixelSize: Ui.fontSmall + 1
                                HoverHandler { id: mHover; cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: welcome.manual = true }
                            }
                        }

                        // ---- connect to one already running ----
                        ColumnLayout {
                            visible: opt.chosen && opt.modelData.key === "server" && welcome.manual
                            Layout.fillWidth: true
                            Layout.leftMargin: 28
                            spacing: 8
                            Field { id: url; Layout.fillWidth: true; placeholderText: qsTr("Server address, e.g. box.your-tailnet.ts.net"); onAccepted: if (text.trim()) welcome.connect() }
                            RowLayout {
                                Layout.topMargin: 2
                                spacing: 14
                                PrimaryButton {
                                    text: qsTr("Connect")
                                    busy: welcome.busy
                                    enabled: url.text.trim() !== ""
                                    onClicked: welcome.connect()
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    text: qsTr("Set one up instead")
                                    color: sHover.hovered ? Ui.strong : Ui.link
                                    font.pixelSize: Ui.fontSmall + 1
                                    HoverHandler { id: sHover; cursorShape: Qt.PointingHandCursor }
                                    TapHandler { onTapped: welcome.manual = false }
                                }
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
                text: qsTr("You can change this later in Settings → Server.")
                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
            }
            Row { // lost a server? a new one picks up from its backup
                Layout.topMargin: 10
                spacing: 7
                Icon { name: "archive-restore"; size: 14; color: rsHover.hovered ? Ui.strong : Ui.link; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Restore from a backup")
                    color: rsHover.hovered ? Ui.strong : Ui.link
                    font.pixelSize: Ui.fontSmall + 1
                }
                HoverHandler { id: rsHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: if (!welcome.busy) { welcome.restoring = true; welcome.err = "" } }
            }
        }
    }

    WelcomeRestore {
        anchors.fill: parent
        shown: welcome.restoring
        onBack: welcome.restoring = false
    }

    // ---- setting a server up: the whole screen follows it ----
    Flickable {
        anchors.fill: parent
        visible: opacity > 0
        opacity: welcome.settingUp ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Ui.slow; easing.type: Easing.InOutCubic } }
        contentHeight: Math.max(height, prog.implicitHeight + 120)
        boundsBehavior: Flickable.StopAtBounds
        SetupProgress {
            id: prog
            width: Math.min(560, parent.width - 64)
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.max(60, (parent.height - implicitHeight) / 2 - 20)
            title: qsTr("Setting up Switchboard")
            target: welcome.sshTarget
            onBack: hostSetup.cancel()
            transform: Translate { y: welcome.settingUp ? 0 : 16; Behavior on y { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } } }
        }
    }
}
