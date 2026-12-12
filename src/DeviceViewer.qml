import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Switchboard

// A chat's Android device's screen, live, in a window of its own (switchboard-core:
// docs/site/reference/client-contract.md, "The live screen"; docs/site/how-to/android-devices.md,
// "Watch it"; RES-014). View only: nothing typed, clicked or scrolled here reaches the device. The
// head says whose device it is, its version and shape, and how many watch it; the picture is
// fitted (never more than 2x); the foot says what the stream does. The stream runs only while
// the window is shown and not minimised, and ends when it closes (DeviceScreen).
//   backend.watchDevice(threadId) opens one (Main.qml keeps one window per chat).
Window {
    id: viewer
    objectName: "deviceViewer"
    property string threadId: ""
    // the device's resource, live from the store (its detail: version, shape, viewers)
    readonly property var res: (backend.resources, backend.chatResources(threadId, false).find(r => r.kind === "android") || null)
    readonly property var detail: res && res.detail ? res.detail : ({})
    readonly property string chatTitle: (backend.threads, backend.chatTitle(threadId)) || qsTr("A chat")
    readonly property bool running: !!res && res.state === "running"
    readonly property int viewers: dev.state === "live" ? dev.viewers : Number(detail.viewers || 0)
    property bool sized: false // fitted to the device's shape once, at its first size
    property bool stopping: false // Stop device is on its way: never sent twice
    function stopDevice() {
        if (stopping) return
        stopping = true
        backend.request("POST", "/threads/" + threadId + "/resources/android/stop", null, (e) => {
            viewer.stopping = false
            if (e) backend.toast(e)
        })
    }
    signal openChat(string threadId)

    width: 440
    height: 860
    minimumWidth: 300
    minimumHeight: 360
    title: qsTr("Android device · %1").arg(chatTitle)
    color: Ui.bg
    Material.theme: Material.Dark // (as Main.qml: the palette's colours over it)
    Material.accent: theme.accent
    Material.background: Ui.raised
    Material.foreground: Ui.strong

    // a device that wasn't running when the view opened (or ended) is watched once it runs
    onRunningChanged: if (running && (dev.state === "error" || dev.state === "ended") && dev.active) dev.restart()

    function stateWords() {
        switch (dev.state) {
        case "connecting": return qsTr("Connecting…")
        case "reconnecting": return qsTr("Reconnecting…")
        case "live": return dev.hasFrame ? qsTr("Live · view only") : qsTr("Live · waiting for the first picture")
        case "ended": return Res.screenEndWords(dev.message, dev.endedBy)
        case "error": return dev.message
        }
        return qsTr("Paused while the window is hidden")
    }
    // the foot's words: the state's, and once it's over a short word (the notice above says why); Android's too
    function footWords() {
        if (dev.state === "ended") return qsTr("Ended")
        if (dev.state === "error") return dev.status === 0 ? qsTr("Disconnected") : qsTr("Not watching")
        return stateWords()
    }

    Shortcut { sequences: [StandardKey.Close, "Esc"]; onActivated: viewer.close() }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        // ---- the head: whose device, which, and who watches ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            IconTile { Layout.alignment: Qt.AlignTop; icon: "smartphone"; size: 32; tint: Ui.accent }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    objectName: "deviceViewerTitle"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: viewer.chatTitle
                    color: titleHover.hovered ? Ui.accent : Ui.strong
                    font.pixelSize: Ui.fontBody + 1
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    HoverHandler { id: titleHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: viewer.openChat(viewer.threadId) }
                    ToolTip.visible: titleHover.hovered
                    ToolTip.delay: 500
                    ToolTip.text: qsTr("Open the chat")
                }
                Text {
                    objectName: "deviceViewerWhat"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: [Res.deviceTitle(viewer.detail) || Res.kindName("android"), viewer.res && viewer.res.machine ? qsTr("on %1").arg(viewer.res.machine) : ""].filter(s => s).join(" · ")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                    elide: Text.ElideRight
                }
            }
            Row {
                objectName: "deviceViewerViewers"
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 3
                visible: viewer.viewers > 0
                spacing: 5
                Icon { anchors.verticalCenter: parent.verticalCenter; name: "eye"; size: 14; color: Ui.muted }
                Text {
                    objectName: "deviceViewerViewersText"
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: Res.watchingWord(viewer.viewers)
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                }
                Accessible.role: Accessible.StaticText
                Accessible.name: Res.watchingWord(viewer.viewers)
            }
        }

        // ---- the screen ----
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            DeviceScreen {
                id: dev
                objectName: "deviceScreen"
                anchors.fill: parent
                server: backend
                threadId: viewer.threadId
                radius: 12
                // only while it can be seen: a minimised or hidden window watches nothing
                active: viewer.visible && viewer.visibility !== Window.Minimized && viewer.visibility !== Window.Hidden && viewer.threadId !== ""
                opacity: state === "live" || state === "connecting" ? 1 : 0.45
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("The Android device's screen, live, view only")
                onMetaChanged: { // the window takes the device's shape once, at its first size
                    if (viewer.sized || !meta.width || !meta.height) return
                    viewer.sized = true
                    const chrome = viewer.height - parent.height
                    const want = Math.round(parent.width * meta.height / meta.width) + chrome
                    viewer.height = Math.max(viewer.minimumHeight, Math.min(want, (viewer.screen ? viewer.screen.desktopAvailableHeight : 1000) - 60))
                }
            }
            Rectangle { // the picture's edge
                visible: dev.picture.width > 0
                x: dev.picture.x - 1
                y: dev.picture.y - 1
                width: dev.picture.width + 2
                height: dev.picture.height + 2
                radius: dev.radius + 1
                color: "transparent"
                border.color: Ui.line
            }
            Spinner {
                anchors.centerIn: parent
                size: 22
                visible: !dev.hasFrame && (dev.state === "connecting" || dev.state === "reconnecting" || dev.state === "live")
                running: visible
            }
            // nothing to show: why, and what can be done
            ColumnLayout {
                objectName: "deviceViewerNotice"
                anchors.centerIn: parent
                width: Math.min(parent.width - 40, 320)
                visible: dev.state === "error" || dev.state === "ended"
                spacing: 12
                Icon {
                    Layout.alignment: Qt.AlignHCenter
                    name: dev.state === "ended" ? "square" : dev.status === 429 ? "eye" : "triangle-alert"
                    size: 22
                    color: dev.state === "ended" ? Ui.muted : Ui.warn
                }
                Text {
                    objectName: "deviceViewerNoticeText"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: viewer.stateWords()
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                }
                PrimaryButton {
                    objectName: "deviceViewerAgain"
                    Layout.alignment: Qt.AlignHCenter
                    // (a device that doesn't run: watched by itself once it does)
                    visible: !(dev.status === 409 || dev.status === 404) && (dev.state === "error" || viewer.running)
                    quiet: true
                    implicitHeight: 30
                    icon: "refresh-cw"
                    text: qsTr("Watch again")
                    onClicked: dev.restart()
                }
            }
        }

        // ---- the foot: what the stream does; the chat; Stop ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            StatusLamp {
                Layout.alignment: Qt.AlignVCenter
                status: dev.state === "live" ? "running" : dev.state === "error" ? "error" : dev.state === "ended" ? "stopped" : "idle"
            }
            Text {
                objectName: "deviceViewerState"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: viewer.footWords()
                color: dev.state === "error" ? Ui.bad : Ui.muted
                font.pixelSize: Ui.fontSmall + 1
                elide: Text.ElideRight
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            PrimaryButton {
                objectName: "deviceViewerOpenChat"
                quiet: true
                flat: true
                implicitHeight: 28
                text: qsTr("Open chat")
                onClicked: viewer.openChat(viewer.threadId)
            }
            ConfirmButton {
                objectName: "deviceViewerStop"
                visible: viewer.running
                implicitHeight: 28
                text: qsTr("Stop device")
                icon: armed ? "" : "square"
                confirmText: qsTr("Stop? The app's state stays")
                busy: viewer.stopping
                enabled: !viewer.stopping
                onConfirmed: viewer.stopDevice()
            }
        }
    }
}
