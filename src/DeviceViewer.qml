import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Switchboard

// A chat's live screen in a window of its own, by its resource's kind (switchboard-core:
// docs/site/reference/client-contract.md, "The live screen", "The browser's live view";
// docs/site/how-to/android-devices.md, "Watch it"; RES-014, RES-018): an Android device's
// screen ("android"), or its browser's page ("browser"). View only, until the user takes
// control of a browser's page (client-contract.md, "Take control"; the machine's
// capability.browser.control): then the picture takes the pointer, wheel, keys and text
// (DeviceScreen, BrowserControl), a bar says who reads what is typed, the address line is the
// user's to edit, and Hand back (or Ctrl+Alt+Esc) returns it to the agent. Nothing typed,
// clicked or scrolled here is sent otherwise. The head says whose it is, which, and how many
// watch it; a browser's address line (its address, title and tabs) comes from the server's M
// record, never from the page's pixels, so a page can't fake it; the picture is fitted (never
// more than 2x), a browser's last click ringed on it; beside a browser's page its action log
// (the agent's navigations, clicks, typing…: the page's own words, as plain text only); the foot
// says what the stream does, with Stop. The stream runs only while the window is shown and not
// minimised, and ends when it closes (DeviceScreen).
//   backend.watchScreen(threadId, kind) opens one (Main.qml keeps one window per chat and kind).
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
    // take control (a browser's): offered where its machine can hand the page over
    readonly property var ctl: dev.control
    readonly property bool inControl: browser && ctl.on
    readonly property bool canControl: browser && machineCap(backend.machines).control === true
    function machineCap(machines) {
        const id = res ? res.machine_id : ""
        const m = (machines || []).find(x => x.id === id)
        return m && m.capability && m.capability.browser ? m.capability.browser : ({})
    }
    property string addressError: "" // (the address line's: an address it can't send)
    // "https://accounts.example.com" and the rest: in control the host is shown whole (a page can't paint it)
    function urlParts(u) {
        const m = String(u || "").match(/^([a-z][a-z0-9+.-]*:\/\/[^\/?#]*)(.*)$/i)
        return m ? [m[1], m[2]] : [String(u || ""), ""]
    }
    function controlHint() {
        const left = ctl.idleLeft
        if (left > 0 && left <= 30)
            return qsTr("hands back in 0:%1 without input · Ctrl+Alt+Esc").arg(String(left).padStart(2, "0"))
        return qsTr("hands back after 5 min without input · Ctrl+Alt+Esc")
    }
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
        if (viewer.inControl) return qsTr("In control")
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

    Shortcut { sequences: [StandardKey.Close, "Esc"]; enabled: !viewer.inControl; onActivated: viewer.close() }
    Shortcut { sequences: [StandardKey.Close]; enabled: viewer.inControl; onActivated: viewer.close() }
    // the app's own hand back: never sent to the page
    Shortcut { sequence: "Ctrl+Alt+Esc"; enabled: viewer.inControl; onActivated: viewer.ctl.handBack() }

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

        // ---- in control: who reads what is typed, Paste, Hand back ----
        Rectangle {
            objectName: "browserControlBar"
            visible: viewer.inControl
            Layout.fillWidth: true
            implicitHeight: 40
            radius: Math.max(Ui.radius, 8)
            color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.12)
            border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.55)
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 6
                spacing: 10
                Icon { name: "mouse-pointer-click"; size: 14; color: Ui.warn }
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("You're in control")
                    color: Ui.strong
                    font.pixelSize: Ui.fontSmall + 1
                    font.weight: Font.DemiBold
                }
                Text {
                    objectName: "browserControlNote"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: viewer.ctl.error !== "" ? viewer.ctl.error : qsTr("What you type goes to this page and to this chat's agent.")
                    color: viewer.ctl.error !== "" ? Ui.warn : Ui.text
                    font.pixelSize: Ui.fontSmall + 1
                    elide: Text.ElideRight
                }
                PrimaryButton {
                    objectName: "browserPaste"
                    quiet: true
                    flat: true
                    implicitHeight: 28
                    icon: "clipboard-paste"
                    text: qsTr("Paste")
                    ToolTip.visible: hovered
                    ToolTip.delay: 500
                    ToolTip.text: qsTr("Sends your clipboard's text to the page (16 KB at most). Ctrl+V does too.")
                    onClicked: { viewer.ctl.pasteClipboard(); dev.forceActiveFocus() }
                }
                PrimaryButton {
                    objectName: "browserHandBack"
                    implicitHeight: 28
                    tone: Ui.warn
                    icon: "undo-2"
                    text: qsTr("Hand back")
                    onClicked: viewer.ctl.handBack()
                }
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
            readonly property string url: String(viewer.meta.url || "")
            readonly property string pageTitle: String(viewer.meta.title || "")
            readonly property int tabs: Number(viewer.meta.tabs || 0)
            border.color: viewer.inControl ? Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.55) : Ui.line
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: viewer.inControl ? 4 : 12
                anchors.rightMargin: 10
                spacing: 8
                // in control: back, forward, reload, and an address of the user's own (empty: the page's has its query values hidden)
                IconButton { objectName: "browserBack"; visible: viewer.inControl; icon: "arrow-left"; iconSize: 14; tip: qsTr("Back"); onClicked: viewer.ctl.nav("back") }
                IconButton { objectName: "browserForward"; visible: viewer.inControl; icon: "arrow-right"; iconSize: 14; tip: qsTr("Forward"); onClicked: viewer.ctl.nav("forward") }
                IconButton { objectName: "browserReload"; visible: viewer.inControl; icon: "refresh-cw"; iconSize: 14; tip: qsTr("Reload"); onClicked: viewer.ctl.nav("reload") }
                Field {
                    id: goField
                    objectName: "browserGo"
                    visible: viewer.inControl
                    Layout.preferredWidth: Math.min(360, address.width * 0.38)
                    implicitHeight: 26
                    font.pixelSize: Ui.fontSmall + 1
                    placeholderText: qsTr("Go to an address")
                    onTextEdited: viewer.addressError = ""
                    onAccepted: {
                        const why = viewer.ctl.go(text)
                        viewer.addressError = why
                        if (why === "") { text = ""; dev.forceActiveFocus() }
                    }
                    Keys.onEscapePressed: { text = ""; viewer.addressError = ""; dev.forceActiveFocus() }
                }
                Icon {
                    name: address.url.startsWith("https://") ? "lock" : "globe"
                    size: 13
                    color: Ui.muted
                }
                Text { // in control: the host whole (a page can't paint it; it says where a sign-in goes)
                    objectName: "browserUrlHost"
                    visible: viewer.inControl && text !== ""
                    textFormat: Text.PlainText
                    text: viewer.urlParts(address.url)[0]
                    color: Ui.strong
                    font.pixelSize: Ui.fontSmall + 1
                    font.family: Ui.mono
                    font.weight: Font.DemiBold
                }
                Text { // (elided on the right: the scheme and host, first, stay in sight)
                    objectName: "browserUrl"
                    Layout.leftMargin: viewer.inControl ? -8 : 0 // (the path right after its host)
                    Layout.fillWidth: true
                    Layout.maximumWidth: Math.max(120, parent.width * (viewer.inControl ? 0.4 : 0.62))
                    textFormat: Text.PlainText
                    text: viewer.inControl ? viewer.urlParts(address.url)[1] : address.url !== "" ? address.url : dev.state === "live" ? qsTr("No page yet") : ""
                    color: address.url === "" ? Ui.muted : viewer.inControl ? Ui.text : Ui.strong
                    font.pixelSize: Ui.fontSmall + 1
                    font.family: Ui.mono
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }
                Rectangle { visible: browserTitle.visible; implicitWidth: 1; implicitHeight: 16; color: Ui.line }
                Text {
                    id: browserTitle
                    objectName: "browserTitle"
                    visible: text !== "" && !viewer.inControl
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

        // why an address wasn't sent; why this app's control ended ("5 minutes without input")
        Text {
            objectName: "browserControlLine"
            readonly property string ended: viewer.ctl.ended
            visible: viewer.browser && text !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 4
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: viewer.inControl ? viewer.addressError
                : viewer.ctl.error !== "" ? viewer.ctl.error
                : ended !== "" && ended !== qsTr("you handed it back") ? qsTr("You're no longer in control: %1.").arg(ended) : ""
            color: Ui.warn
            font.pixelSize: Ui.fontSmall + 1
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
                    Accessible.name: viewer.inControl ? qsTr("The browser's page, live: you're in control") : viewer.browser ? qsTr("The browser's page, live, view only") : qsTr("The Android device's screen, live, view only")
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
                Rectangle { // in control: the picture takes the pointer and the keys
                    objectName: "browserControlOutline"
                    visible: viewer.inControl && dev.picture.width > 0
                    x: dev.picture.x - 2
                    y: dev.picture.y - 2
                    width: dev.picture.width + 4
                    height: dev.picture.height + 4
                    radius: dev.radius + 2
                    color: "transparent"
                    border.color: Ui.warn
                    border.width: 2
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
                    // (the user's own clicks in a second colour)
                    readonly property color tone: c.by === "you" || c.by === "user" ? Ui.link : Ui.accent
                    color: Qt.rgba(tone.r, tone.g, tone.b, 0.18)
                    border.color: tone
                    border.width: 2
                    Rectangle { anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: ring.tone }
                }
                // a JavaScript dialog on the page (M.dialog): its words as plain text; answered while in control
                Rectangle {
                    id: pageDialog
                    objectName: "browserDialog"
                    readonly property var d: viewer.browser && viewer.meta.dialog ? viewer.meta.dialog : null
                    visible: !!d && dev.state === "live"
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 40, 380)
                    height: dlgCol.implicitHeight + 28
                    radius: Math.max(Ui.radius, 10)
                    color: Ui.raised
                    border.color: Ui.line
                    onDChanged: dlgAnswer.text = ""
                    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons } // (a click on it never reaches the page under it)
                    ColumnLayout {
                        id: dlgCol
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 10
                        Text {
                            textFormat: Text.PlainText
                            text: qsTr("The page asks")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                        }
                        Text {
                            objectName: "browserDialogText"
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            text: pageDialog.d ? String(pageDialog.d.text || "") : ""
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                        }
                        Field {
                            id: dlgAnswer
                            objectName: "browserDialogAnswer"
                            visible: viewer.inControl && !!pageDialog.d && pageDialog.d.type === "prompt"
                            Layout.fillWidth: true
                            onAccepted: { viewer.ctl.answerDialog(true, text); dev.forceActiveFocus() }
                        }
                        Text {
                            visible: !viewer.inControl
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            text: qsTr("The page waits for an answer: the agent gives it, or you once you take control.")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                        }
                        RowLayout {
                            visible: viewer.inControl
                            Layout.alignment: Qt.AlignRight
                            spacing: 8
                            PrimaryButton {
                                objectName: "browserDialogCancel"
                                visible: !!pageDialog.d && pageDialog.d.type !== "alert"
                                quiet: true
                                implicitHeight: 28
                                text: qsTr("Cancel")
                                onClicked: { viewer.ctl.answerDialog(false, ""); dev.forceActiveFocus() }
                            }
                            PrimaryButton {
                                objectName: "browserDialogOk"
                                implicitHeight: 28
                                text: pageDialog.d && pageDialog.d.type === "beforeunload" ? qsTr("Leave") : qsTr("OK")
                                onClicked: { viewer.ctl.answerDialog(true, dlgAnswer.visible ? dlgAnswer.text : ""); dev.forceActiveFocus() } // (the keys are the page's again)
                            }
                        }
                    }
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
                        Text { // who has the browser: the agent, you, or another viewer
                            objectName: "browserActionsMode"
                            textFormat: Text.PlainText
                            text: dev.state !== "live" ? "" : viewer.inControl ? qsTr("you're in control") : viewer.ctl.other ? qsTr("a viewer is in control") : qsTr("watching")
                            color: viewer.inControl ? Ui.warn : Ui.muted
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
                            readonly property bool mine: by === "you" || by === "user" // (the user's own: a second colour)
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
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere // (words whole; an address too long for a line breaks anywhere)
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
            Text { // in control: when it hands back by itself, and the keys that hand back now
                objectName: "browserControlHint"
                visible: viewer.inControl
                textFormat: Text.PlainText
                text: viewer.controlHint()
                color: viewer.ctl.idleLeft > 0 && viewer.ctl.idleLeft <= 30 ? Ui.warn : Ui.muted
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
                Layout.maximumWidth: 360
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
            PrimaryButton { // (one viewer at a time: another's hold disables it, no stealing)
                objectName: "browserTakeControl"
                visible: viewer.canControl && !viewer.inControl && viewer.running
                quiet: true
                implicitHeight: 28
                icon: "mouse-pointer-click"
                text: viewer.ctl.other ? qsTr("Another viewer is in control") : qsTr("Take control")
                busy: viewer.ctl.state === "taking" || viewer.ctl.state === "releasing"
                enabled: !viewer.ctl.other && viewer.ctl.state === "off" && dev.state === "live"
                ToolTip.visible: hovered && enabled
                ToolTip.delay: 500
                ToolTip.text: qsTr("Click, scroll and type in the page yourself (a sign-in, a code). The agent waits until you hand it back.")
                onClicked: viewer.ctl.take()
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
