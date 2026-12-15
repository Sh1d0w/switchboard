import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Switchboard

// A chat's live screen in a window of its own, by its resource's kind (switchboard-core:
// docs/site/reference/client-contract.md, "The live screen", "The browser's live view";
// docs/site/how-to/android-devices.md, "Watch it"; RES-014, RES-018): an Android device's
// screen ("android"), or its browser's page ("browser"). View only: nothing typed, clicked or
// scrolled here reaches the device or the page. The head says whose it is, which, and how many
// watch it; a browser's address line (its address, title and tabs) comes from the server's M
// record, never from the page's pixels, so a page can't fake it; the picture is fitted (never
// more than 2x), a browser's last click ringed on it; beside a browser's page its action log
// (the agent's navigations, clicks, typing…: the page's own words, as plain text only); the foot
// says what the stream does, with Stop. The stream runs only while the window is shown and not
// minimised, and ends when it closes (DeviceScreen).
//   backend.watchScreen(threadId, kind) opens one (Main.qml keeps one window per chat and kind).
//   (Take control, later: its button goes in the foot's `controlSlot`, its bar above the picture.)
Window {
    id: viewer
    objectName: browser ? "browserViewer" : "deviceViewer"
    property string threadId: ""
    property string kind: "android"
    readonly property bool browser: kind === "browser"
    // the resource, live from the store (its detail: version, shape, viewers)
    readonly property var res: (backend.resources, backend.chatResources(threadId, false).find(r => r.kind === viewer.kind) || null)
    readonly property var detail: res && res.detail ? res.detail : ({})
    readonly property string chatTitle: (backend.threads, backend.chatTitle(threadId)) || qsTr("A chat")
    readonly property bool running: !!res && res.state === "running"
    readonly property int viewers: dev.state === "live" ? dev.viewers : Number(detail.viewers || 0)
    readonly property var meta: dev.meta
    property bool sized: false // fitted to the device's shape once, at its first size
    property bool stopping: false // Stop is on its way: never sent twice
    function stopDevice() {
        if (stopping) return
        stopping = true
        backend.request("POST", "/threads/" + threadId + "/resources/" + kind + "/stop", null, (e) => {
            viewer.stopping = false
            if (e) backend.toast(e)
        })
    }
    signal openChat(string threadId)

    width: browser ? 1180 : 440
    height: browser ? 780 : 860
    minimumWidth: browser ? 640 : 300
    minimumHeight: 360
    title: (browser ? qsTr("Browser · %1") : qsTr("Android device · %1")).arg(chatTitle)
    color: Ui.bg
    Material.theme: Material.Dark // (as Main.qml: the palette's colours over it)
    Material.accent: theme.accent
    Material.background: Ui.raised
    Material.foreground: Ui.strong

    // one that wasn't running when the view opened (or ended) is watched once it runs
    onRunningChanged: if (running && (dev.state === "error" || dev.state === "ended") && dev.active) dev.restart()

    function stateWords() {
        switch (dev.state) {
        case "connecting": return qsTr("Connecting…")
        case "reconnecting": return qsTr("Reconnecting…")
        case "live": return dev.hasFrame ? qsTr("Live · view only") : qsTr("Live · waiting for the first picture")
        case "ended": return Res.screenEndWords(dev.message, dev.endedBy, viewer.kind)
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
    // the head's second line: "Android 15 · Phone · on gmktec", "Chrome 159 · Desktop · 1280×800 · on atlas"
    function whatLine() {
        const which = browser ? [Res.chromeWord(meta.chrome || detail.chrome), Res.browserWhat(detail)].filter(s => s).join(" · ")
                              : (Res.deviceTitle(detail) || Res.kindName("android"))
        return [which, res && res.machine ? qsTr("on %1").arg(res.machine) : ""].filter(s => s).join(" · ")
    }
    // the foot's figures for a browser: its memory now and its cap
    function memoryLine() {
        if (!res || !res.memory || !running) return ""
        const lim = Number(res.memory.limit || 0)
        return lim > 0 ? Res.bytesOf(res.memory.used || 0, lim) : (Number(res.memory.used || 0) > 0 ? Res.bytes(res.memory.used) : "")
    }

    Shortcut { sequences: [StandardKey.Close, "Esc"]; onActivated: viewer.close() }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        // ---- the head: whose, which, and who watches ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            IconTile { Layout.alignment: Qt.AlignTop; icon: Res.kindIcon(viewer.kind); size: 32; tint: Ui.accent }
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
                    text: viewer.whatLine()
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

        // ---- a browser's address line: the server's M record (its address, without query values; its title; its tabs) ----
        Rectangle {
            id: address
            objectName: "browserAddress"
            visible: viewer.browser
            Layout.fillWidth: true
            implicitHeight: 34
            radius: Math.max(Ui.radius, 8)
            color: Ui.surface
            border.color: Ui.line
            readonly property string url: String(viewer.meta.url || "")
            readonly property string pageTitle: String(viewer.meta.title || "")
            readonly property int tabs: Number(viewer.meta.tabs || 0)
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 10
                spacing: 8
                Icon {
                    name: address.url.startsWith("https://") ? "lock" : "globe"
                    size: 13
                    color: Ui.muted
                }
                Text { // (elided on the right: the scheme and host, first, stay in sight)
                    objectName: "browserUrl"
                    Layout.fillWidth: true
                    Layout.maximumWidth: Math.max(120, parent.width * 0.62)
                    textFormat: Text.PlainText
                    text: address.url !== "" ? address.url : dev.state === "live" ? qsTr("No page yet") : ""
                    color: address.url !== "" ? Ui.strong : Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                    font.family: Ui.mono
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }
                Rectangle { visible: browserTitle.text !== ""; implicitWidth: 1; implicitHeight: 16; color: Ui.line }
                Text {
                    id: browserTitle
                    objectName: "browserTitle"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: address.pageTitle
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }
                Row {
                    objectName: "browserTabs"
                    visible: address.tabs > 1
                    spacing: 4
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "app-window"; size: 12; color: Ui.muted }
                    Text {
                        objectName: "browserTabsText"
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: qsTr("%1 tabs").arg(address.tabs)
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            // ---- the screen (or the page) ----
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                DeviceScreen {
                    id: dev
                    objectName: "deviceScreen"
                    anchors.fill: parent
                    server: backend
                    kind: viewer.kind
                    threadId: viewer.threadId
                    radius: viewer.browser ? 8 : 12
                    // only while it can be seen: a minimised or hidden window watches nothing
                    active: viewer.visible && viewer.visibility !== Window.Minimized && viewer.visibility !== Window.Hidden && viewer.threadId !== ""
                    opacity: state === "live" || state === "connecting" ? 1 : 0.45
                    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                    Accessible.role: Accessible.Graphic
                    Accessible.name: viewer.browser ? qsTr("The browser's page, live, view only") : qsTr("The Android device's screen, live, view only")
                    onMetaChanged: { // a device's window takes its shape once, at its first size
                        if (viewer.browser || viewer.sized || !meta.width || !meta.height) return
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
                // the agent's last click on this page, in the frame's pixels (A's x, y), mapped onto the picture
                Rectangle {
                    id: ring
                    objectName: "browserClickRing"
                    readonly property var c: dev.lastClick
                    readonly property real fw: Number(viewer.meta.width || dev.frameSize.width || 0)
                    readonly property real fh: Number(viewer.meta.height || dev.frameSize.height || 0)
                    visible: viewer.browser && c.x !== undefined && fw > 0 && fh > 0 && dev.picture.width > 0 && dev.state === "live"
                    width: 26; height: 26; radius: 13
                    x: visible ? dev.picture.x + c.x * dev.picture.width / fw - width / 2 : 0
                    y: visible ? dev.picture.y + c.y * dev.picture.height / fh - height / 2 : 0
                    color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.18)
                    border.color: Ui.accent
                    border.width: 2
                    Rectangle { anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: Ui.accent }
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
                    width: Math.min(parent.width - 40, 340)
                    visible: dev.state === "error" || dev.state === "ended"
                    spacing: 12
                    Icon {
                        Layout.alignment: Qt.AlignHCenter
                        name: dev.state === "ended" && dev.endedBy !== "error" ? "square" : dev.status === 429 ? "eye" : "triangle-alert"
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
                        // (one that doesn't run: watched by itself once it does)
                        visible: !(dev.status === 409 || dev.status === 404) && (dev.state === "error" || viewer.running)
                        quiet: true
                        implicitHeight: 30
                        icon: "refresh-cw"
                        text: qsTr("Watch again")
                        onClicked: dev.restart()
                    }
                }
            }

            // ---- a browser's action log: what the agent did, newest last ----
            Rectangle {
                objectName: "browserActions"
                visible: viewer.browser
                Layout.preferredWidth: Math.min(320, Math.max(240, viewer.width * 0.27))
                Layout.fillHeight: true
                radius: Math.max(Ui.radius, 10)
                color: Ui.surface
                border.color: Ui.line
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 4
                        spacing: 8
                        Icon { name: "list"; size: 13; color: Ui.muted }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: qsTr("Actions")
                            color: Ui.strong
                            font.pixelSize: Ui.fontSmall + 1
                            font.weight: Font.DemiBold
                        }
                        Text { // (who has the browser: the agent; "you're in control" once take control ships)
                            objectName: "browserActionsMode"
                            textFormat: Text.PlainText
                            text: dev.state === "live" ? qsTr("watching") : ""
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                        }
                    }
                    Text {
                        objectName: "browserActionsEmpty"
                        visible: log.count === 0
                        Layout.fillWidth: true
                        Layout.leftMargin: 4
                        Layout.topMargin: 4
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: qsTr("The agent's navigations, clicks and typing show here. Typed text never does.")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                    ListView {
                        id: log
                        objectName: "browserActionList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 2
                        model: dev.actions
                        boundsBehavior: Flickable.StopAtBounds
                        // follows the newest while it's at the end; a reader scrolled up stays where they are
                        property bool pinned: true
                        onMovementEnded: pinned = atYEnd
                        onCountChanged: if (pinned) Qt.callLater(positionViewAtEnd)
                        ScrollBar.vertical: ScrollBar { policy: log.contentHeight > log.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff; width: 6 }
                        delegate: RowLayout {
                            id: act
                            objectName: "browserAction"
                            required property double t
                            required property string kind
                            required property string by
                            required property string text
                            required property string url
                            readonly property bool mine: by === "user"
                            width: log.width - 6
                            spacing: 7
                            Icon {
                                Layout.alignment: Qt.AlignTop
                                Layout.topMargin: 2
                                Layout.leftMargin: 4
                                name: Res.actionIcon(act.kind)
                                size: 13
                                color: act.kind === "blocked" ? Ui.warn : act.mine ? Ui.link : Ui.muted
                            }
                            Text {
                                objectName: "browserActionTime"
                                Layout.alignment: Qt.AlignTop
                                textFormat: Text.PlainText
                                text: act.t > 0 ? Qt.formatTime(new Date(act.t), "hh:mm:ss") : ""
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                                font.family: Ui.mono
                            }
                            Text {
                                objectName: "browserActionText"
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.WrapAnywhere
                                maximumLineCount: 4
                                elide: Text.ElideRight
                                text: Res.actionWords(act.kind, act.by, act.text, act.url)
                                color: act.kind === "blocked" ? Ui.warn : act.mine ? Ui.link : act.kind === "more" ? Ui.muted : Ui.text
                                font.pixelSize: Ui.fontSmall
                            }
                        }
                    }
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
                Layout.fillWidth: !memText.visible
                textFormat: Text.PlainText
                text: viewer.footWords()
                color: dev.state === "error" ? Ui.bad : Ui.muted
                font.pixelSize: Ui.fontSmall + 1
                elide: Text.ElideRight
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            Text { // a browser's memory: "412 MB of 2.0 GB"
                id: memText
                objectName: "deviceViewerMemory"
                visible: viewer.browser && text !== ""
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: viewer.browser ? viewer.memoryLine() : ""
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
                font.family: Ui.mono
                elide: Text.ElideRight
            }
            PrimaryButton {
                objectName: "deviceViewerOpenChat"
                quiet: true
                flat: true
                implicitHeight: 28
                text: qsTr("Open chat")
                onClicked: viewer.openChat(viewer.threadId)
            }
            Row { // (take control's button goes here once the server offers it: capability.browser.control)
                id: controlSlot
                objectName: "deviceViewerControlSlot"
                spacing: 8
            }
            ConfirmButton {
                objectName: "deviceViewerStop"
                visible: viewer.running
                implicitHeight: 28
                text: viewer.browser ? qsTr("Stop browser") : qsTr("Stop device")
                icon: armed ? "" : "square"
                confirmText: viewer.browser ? qsTr("Stop? Its profile stays") : qsTr("Stop? The app's state stays")
                busy: viewer.stopping
                enabled: !viewer.stopping
                onConfirmed: viewer.stopDevice()
            }
        }
    }
}
