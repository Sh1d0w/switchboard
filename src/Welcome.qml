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
    property string hereWarn: "" // started here, with something to add (Docker): said once, Continue goes on
    property bool manual: false // "On a server": connect to one already running, not set one up
    property string sshTarget: ""
    readonly property bool settingUp: hostSetup.state !== "idle"
    property bool restoring: false // "Restore from a backup" (WelcomeRestore.qml)
    // how other devices reach the server it sets up: tailscale | headscale | mesh | local (an
    // SSH tunnel). Whoever reaches it controls it, so only meshes: never the LAN or internet.
    property string network: "tailscale"
    property bool otherNetwork: false // the other networks' tabs, behind "Other network"
    property string warn: ""   // plain http to a name: shown once, Connect again goes on
    property string warned: "" // the address it was shown for
    property string tunnel: "" // set up for an SSH tunnel: the command to run here
    // what's typed in the option's fields (they live in the Repeater's delegate, out of reach
    // of the functions here)
    property string loginText: ""
    property string ifaceText: ""
    property string addrText: ""
    property string toolsErr: "" // the last time the tools couldn't be had

    function setUp(target) {
        err = ""
        sshTarget = target.trim()
        hostSetup.setupServer(sshTarget, network, network === "headscale" ? loginText : network === "mesh" ? ifaceText : "")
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
    Connections {
        target: swbctl
        // the tools came after all (Try again, Choose a file…): their old error no longer holds
        function onChanged() {
            if (swbctl.state === "failed") welcome.toolsErr = swbctl.error
            else if (swbctl.state === "ready" && welcome.err !== "" && welcome.err === welcome.toolsErr) welcome.err = ""
        }
    }
    Timer { // a moment to see it's done
        id: finishTimer
        property var result: ({})
        interval: 1400
        onTriggered: {
            if (result.network === "local") { // reached through a tunnel: the user starts it
                hostSetup.cancel()
                welcome.tunnel = "ssh -N -L 7778:127.0.0.1:7777 " + welcome.sshTarget
                welcome.manual = true
                welcome.addrText = "http://127.0.0.1:7778" // (the field follows: onAddrPreset)
                welcome.addrPreset()
                return
            }
            // (the setup chose this address: no need to confirm plain http to it)
            backend.connectTo(result.url, (e) => { welcome.err = e || ""; hostSetup.cancel() }, true)
        }
    }

    signal addrPreset() // addrText was set for the address field to show

    function startHere() {
        busy = true; err = ""
        backend.runHere((e, w) => { welcome.busy = false; welcome.err = e || ""; welcome.hereWarn = w || "" })
    }
    function connect() {
        busy = true; err = ""
        const typed = addrText.trim()
        const again = warn !== "" && warned === typed
        warn = ""
        // on success the app restarts on that server
        backend.connectTo(typed, (e, w) => {
            welcome.busy = false; welcome.err = e || ""
            if (w) { welcome.warn = w; welcome.warned = typed }
        }, again)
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

            AppIcon { size: 44 }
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
                    { key: "server", title: qsTr("On a server"), body: qsTr("Connect to a Switchboard on another machine on your mesh (Tailscale, Headscale, WireGuard…). Nothing runs here but this app.") },
                    { key: "here", title: qsTr("On this computer"), body: qsTr("Run it here in the background. Your work lives on this computer; other devices can connect to it later.") }
                ]
                Rectangle {
                    id: opt
                    objectName: "welcomeOption"
                    required property var modelData
                    readonly property bool chosen: welcome.choice === modelData.key
                    Layout.fillWidth: true
                    Layout.topMargin: index === 0 ? 10 : 0
                    required property int index
                    readonly property real settledHeight: optCol.implicitHeight + 28 // (what implicitHeight animates to)
                    implicitHeight: settledHeight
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
                            RowLayout {
                                Layout.topMargin: 4
                                spacing: 6
                                FieldLabel { text: qsTr("Network") }
                                InfoTip { text: qsTr("Switchboard sets it up for you over SSH, with your keys: it installs what's missing, starts it, makes it reachable on your network and connects this app.") }
                            }
                            RowLayout { // Tailscale unless the user asks for another
                                objectName: "welcomeTailscale"
                                visible: !netPick.visible
                                spacing: 10
                                Chip { icon: "shield-check"; text: qsTr("Tailscale"); tint: Ui.accent }
                                Text {
                                    objectName: "welcomeOtherNetwork"
                                    textFormat: Text.PlainText
                                    text: qsTr("Other network")
                                    color: onHover.hovered ? Ui.strong : Ui.link
                                    font.pixelSize: Ui.fontSmall + 1
                                    HoverHandler { id: onHover; cursorShape: Qt.PointingHandCursor }
                                    TapHandler { onTapped: welcome.otherNetwork = true }
                                }
                            }
                            Segmented {
                                id: netPick
                                visible: welcome.otherNetwork || welcome.network !== "tailscale"
                                Layout.fillWidth: true
                                options: [{ key: "tailscale", label: qsTr("Tailscale") }, { key: "headscale", label: qsTr("Headscale") },
                                          { key: "mesh", label: qsTr("Other mesh") }, { key: "local", label: qsTr("SSH tunnel") }]
                                current: welcome.network
                                onPicked: (k) => { welcome.network = k; welcome.err = "" }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Icon {
                                    Layout.alignment: Qt.AlignTop
                                    Layout.topMargin: 1
                                    name: welcome.network === "local" ? "terminal" : welcome.network === "mesh" ? "network" : "shield-check"
                                    size: 14
                                    color: Ui.muted
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: ({
                                        "tailscale": qsTr("Installs Tailscale if needed, signs the server in and publishes it with tailscale serve (HTTPS, your tailnet only)."),
                                        "headscale": qsTr("Like Tailscale, signed in to your own Headscale server. HTTPS when it gives certificates; otherwise it listens on the server's tailscale0 only."),
                                        "mesh": qsTr("A mesh you set up already (WireGuard, NetBird, ZeroTier, Nebula): it listens on that interface only, open to every device on the mesh. Never a LAN or internet interface."),
                                        "local": qsTr("No network: it listens on the server's 127.0.0.1 only, and this app reaches it through an SSH tunnel you start.")
                                    })[welcome.network]
                                    color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                                }
                            }
                            Field {
                                id: login
                                visible: welcome.network === "headscale"
                                Layout.fillWidth: true
                                placeholderText: qsTr("Headscale server, like https://headscale.example.com")
                                onTextChanged: welcome.loginText = text
                            }
                            Field {
                                id: iface
                                visible: welcome.network === "mesh"
                                Layout.fillWidth: true
                                placeholderText: qsTr("Its interface on the server, like wg0, wt0, zt… or nebula1")
                                onTextChanged: welcome.ifaceText = text
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                spacing: 8
                                readonly property bool ready: ssh.text.trim() !== "" && (welcome.network !== "headscale" || welcome.loginText.trim() !== "") && (welcome.network !== "mesh" || welcome.ifaceText.trim() !== "")
                                Field { id: ssh; Layout.fillWidth: true; placeholderText: qsTr("SSH address, like user@host"); onAccepted: if (parent.ready) welcome.setUp(text) }
                                PrimaryButton { text: qsTr("Set it up"); enabled: parent.ready; onClicked: welcome.setUp(ssh.text) }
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
                            ColumnLayout { // set up for an SSH tunnel: start it, then connect
                                visible: welcome.tunnel !== ""
                                Layout.fillWidth: true
                                spacing: 6
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: qsTr("It's running on the server, reachable from there only. Start this tunnel in a terminal here and keep it open, then connect:")
                                    color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: welcome.tunnel; color: Ui.text; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1; elide: Text.ElideMiddle }
                                    CopyButton { text: welcome.tunnel; tip: qsTr("Copy the command") }
                                }
                            }
                            Field {
                                id: url
                                Layout.fillWidth: true
                                placeholderText: qsTr("Server address, e.g. box.your-tailnet.ts.net or http://10.8.0.1:7777")
                                onTextChanged: welcome.addrText = text
                                onAccepted: if (text.trim()) welcome.connect()
                                Connections { target: welcome; function onAddrPreset() { url.text = welcome.addrText } }
                            }
                            RowLayout { // plain http to a name: once
                                visible: welcome.warn !== ""
                                Layout.fillWidth: true
                                spacing: 8
                                Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "triangle-alert"; size: 14; color: Ui.warn }
                                Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: welcome.warn; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
                            }
                            RowLayout {
                                Layout.topMargin: 2
                                spacing: 14
                                PrimaryButton {
                                    text: welcome.warn !== "" ? qsTr("Connect anyway") : qsTr("Connect")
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
                                    TapHandler { onTapped: { welcome.manual = false; welcome.tunnel = ""; welcome.warn = "" } }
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
                                text: qsTr("It starts now and with every login (switchboard.service, a user service). It needs Docker.")
                                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                            }
                            ToolsStep { Layout.fillWidth: true; Layout.topMargin: 4 }
                            RowLayout { // started, with something still to add (Docker, git): said before going on
                                objectName: "hereWarning"
                                visible: welcome.hereWarn !== ""
                                Layout.fillWidth: true
                                spacing: 8
                                Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "triangle-alert"; size: 14; color: Ui.warn }
                                Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: welcome.hereWarn; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
                            }
                            RowLayout {
                                spacing: 10
                                PrimaryButton {
                                    text: welcome.hereWarn !== "" ? qsTr("Continue") : qsTr("Start it here")
                                    busy: welcome.busy
                                    enabled: !welcome.busy
                                    onClicked: welcome.startHere()
                                }
                                PrimaryButton { objectName: "hereStop"; visible: welcome.busy && backend.canStopWork && swbctl.state !== "downloading"; quiet: true; icon: "x"; text: qsTr("Stop"); onClicked: backend.stopWork() }
                            }
                        }

                        Text {
                            textFormat: Text.PlainText
                            // (Switchboard's tools couldn't be had: the tools step above says so)
                            visible: opt.chosen && welcome.err !== "" && !(swbctl.state === "failed" && welcome.err === swbctl.error)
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
