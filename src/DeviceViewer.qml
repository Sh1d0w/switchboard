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
// more than 2x), a browser's last click marked on it (ClickMarker: the agent's pointer, or the
// user's ring); beside a browser's page its action log (BrowserActions). What the stream does is
// said in a browser's head, with Take control, and in a device's foot; Stop is in the foot. The
// stream runs only while the window is shown and not minimised, and ends when it closes (DeviceScreen).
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
    readonly property bool canTake: canControl && running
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
    readonly property bool narrow: width < 850 // (the foot in control: short words, no memory)
    function controlHint() {
        const left = ctl.idleLeft
        if (left > 0 && left <= 30)
            return (narrow ? qsTr("Hands back in 0:%1") : qsTr("Hands back in 0:%1 without input")).arg(String(left).padStart(2, "0"))
        return narrow ? qsTr("Hands back after 5 min") : qsTr("Hands back after 5 min without input")
    }
    readonly property bool handing: ctl.state === "taking" || ctl.state === "releasing"
    // a page's dialog takes the keyboard while in control; answered or gone, the page has it again
    function dialogFocus() {
        if (!inControl) return
        if (!pageDialog.visible) dev.forceActiveFocus()
        else if (dlgAnswer.visible) dlgAnswer.forceActiveFocus()
        else dlgOk.forceActiveFocus()
    }
    onInControlChanged: {
        if (!inControl) pageDialog.focus = false // (its buttons are gone: Tab goes on from the window)
        else if (pageDialog.visible) Qt.callLater(dialogFocus)
    }
    readonly property string lamp: dev.state === "live" ? "running" : dev.state === "error" ? "error" : dev.state === "ended" ? "stopped" : "idle"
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
        case "live": return !dev.hasFrame ? qsTr("Live · waiting for the first picture") : browser ? qsTr("Live") : qsTr("Live · view only")
        case "ended": return Res.screenEndWords(dev.message, dev.endedBy, viewer.kind)
        case "error": return dev.message
        }
        return qsTr("Paused while the window is hidden")
    }
    // the state's words beside its lamp: the state's, and once it's over a short word (the notice says why); Android's too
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
    readonly property real memoryCap: browser && running && res.memory ? Number(res.memory.limit || 0) : 0
    function memoryLine() {
        if (!res || !res.memory || !running) return ""
        const used = Number(res.memory.used || 0)
        return memoryCap > 0 ? Res.bytesOf(used, memoryCap) : used > 0 ? Res.bytes(used) : ""
    }

    Shortcut { sequences: [StandardKey.Close, "Esc"]; enabled: !viewer.inControl; onActivated: viewer.close() }
    Shortcut { sequences: [StandardKey.Close]; enabled: viewer.inControl; onActivated: viewer.close() }
    // the app's own hand back: never sent to the page
    Shortcut { sequence: "Ctrl+Alt+Esc"; enabled: viewer.inControl; onActivated: viewer.ctl.handBack() }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: viewer.browser ? 0 : 14
        spacing: viewer.browser ? 0 : 10

        // ---- the head: whose, which, and who watches; a browser's state and Take control ----
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: viewer.browser ? viewer.inControl ? 72 : 82 : -1
            Layout.leftMargin: viewer.browser ? 18 : 0
            Layout.rightMargin: viewer.browser ? 18 : 0
            spacing: viewer.browser ? 13 : 10
            IconTile { visible: !viewer.browser; Layout.alignment: Qt.AlignTop; icon: Res.kindIcon(viewer.kind); size: 32 }
            Rectangle {
                visible: viewer.browser
                implicitWidth: 42; implicitHeight: 42
                radius: Ui.cardCorner
                color: Qt.alpha(Ui.accent, 0.08)
                Icon { anchors.centerIn: parent; name: Res.kindIcon(viewer.kind); size: 22; color: Ui.accentInk }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: viewer.browser ? 3 : 2
                Text {
                    objectName: "deviceViewerTitle"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: viewer.chatTitle
                    color: titleHover.hovered ? Ui.accentInk : Ui.strong
                    font.pixelSize: viewer.browser ? Ui.fontTitle : Ui.fontLarge
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    HoverHandler { id: titleHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: viewer.openChat(viewer.threadId) }
                    Tip.shown: titleHover.hovered
                    Tip.text: qsTr("Open the chat")
                }
                Text {
                    objectName: "deviceViewerWhat"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: viewer.whatLine()
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                    elide: Text.ElideRight
                }
            }
            StatusLamp {
                visible: viewer.browser
                status: viewer.lamp
                still: true
                Rectangle { visible: dev.state === "live"; z: -1; anchors.centerIn: parent; width: 14; height: 14; radius: width / 2; color: Qt.alpha(Ui.accentInk, 0.2) }
            }
            Text {
                objectName: "browserViewerState"
                visible: viewer.browser
                Layout.leftMargin: -4
                textFormat: Text.PlainText
                text: viewer.footWords()
                color: dev.state === "error" ? Ui.bad : dev.state === "live" ? Ui.accentInk : Ui.muted
                font.pixelSize: Ui.fontBody
                font.weight: Font.DemiBold
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            Rectangle { visible: viewer.browser && viewer.viewers > 0; implicitWidth: 1; implicitHeight: 16; color: Ui.line }
            Row {
                objectName: "deviceViewerViewers"
                Layout.alignment: viewer.browser ? Qt.AlignVCenter : Qt.AlignTop
                Layout.topMargin: viewer.browser ? 0 : 3
                visible: viewer.viewers > 0
                spacing: 5
                Icon { anchors.verticalCenter: parent.verticalCenter; name: "eye"; size: 14; color: Ui.muted }
                Text {
                    objectName: "deviceViewerViewersText"
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: Res.watchingWord(viewer.viewers)
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
                Accessible.role: Accessible.StaticText
                Accessible.name: Res.watchingWord(viewer.viewers)
            }
            // (one viewer at a time: another's hold disables it, no stealing)
            Item {
                visible: viewer.inControl || viewer.canTake
                Layout.leftMargin: 4
                implicitWidth: viewer.inControl ? backBtn.implicitWidth : takeBtn.implicitWidth
                implicitHeight: 36
                HoverHandler { cursorShape: viewer.handing ? Qt.BusyCursor : Qt.ArrowCursor }
                PrimaryButton {
                    id: takeBtn
                    objectName: "browserTakeControl"
                    visible: !viewer.inControl && viewer.canTake
                    anchors.fill: parent
                    quiet: viewer.ctl.other
                    icon: "mouse-pointer-click"
                    text: viewer.ctl.state === "taking" ? qsTr("Taking control…") : viewer.ctl.state === "releasing" ? qsTr("Handing back…")
                        : viewer.ctl.other ? qsTr("Another viewer is in control") : qsTr("Take control")
                    busy: viewer.handing
                    busyLabel: true
                    enabled: !viewer.ctl.other && viewer.ctl.state === "off" && dev.state === "live"
                    activeFocusOnTab: true
                    Tip.shown: pointed && enabled
                    Tip.text: qsTr("Use the page yourself; the agent waits")
                    onClicked: viewer.ctl.take()
                    HoverRing { objectName: "takeHoverRing"; on: takeBtn.hovered && takeBtn.enabled }
                }
                PrimaryButton {
                    id: backBtn
                    objectName: "browserHandBack"
                    visible: viewer.inControl
                    anchors.fill: parent
                    tone: Ui.warn
                    icon: "undo-2"
                    text: qsTr("Hand back")
                    activeFocusOnTab: true
                    onClicked: viewer.ctl.handBack()
                    HoverRing { on: backBtn.hovered }
                }
            }
        }

        // ---- in control: who reads what is typed ----
        Rectangle {
            objectName: "browserControlBar"
            visible: viewer.inControl
            Layout.fillWidth: true
            Layout.leftMargin: 18
            Layout.rightMargin: 18
            Layout.bottomMargin: 12
            implicitHeight: 36
            radius: Ui.rowCorner
            color: Qt.alpha(Ui.warn, 0.09)
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 10
                Icon { name: "mouse-pointer-click"; size: 16; color: Ui.warn }
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("You're in control")
                    color: Ui.warn
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.DemiBold
                }
                Text {
                    objectName: "browserControlNote"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: viewer.ctl.error !== "" ? viewer.ctl.error : qsTr("What you type goes to this page and to this chat's agent.")
                    color: viewer.ctl.error !== "" ? Ui.warn : Ui.text
                    font.pixelSize: Ui.fontBody
                    elide: Text.ElideRight
                }
            }
        }

        // why an address wasn't sent; why this app's control ended ("5 minutes without input")
        Text {
            objectName: "browserControlLine"
            readonly property string ended: viewer.ctl.ended
            visible: viewer.browser && text !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 18
            Layout.rightMargin: 18
            Layout.bottomMargin: 10
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: viewer.inControl ? viewer.addressError
                : viewer.ctl.error !== "" ? viewer.ctl.error
                : ended !== "" && ended !== qsTr("you handed it back") ? qsTr("You're no longer in control: %1.").arg(ended) : ""
            color: Ui.warn
            font.pixelSize: Ui.fontBody
        }

        RowLayout {
            id: mainRow
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: viewer.browser ? 18 : 0
            Layout.rightMargin: viewer.browser ? 18 : 0
            spacing: 16

            // ---- the screen, or the page under its title and address (the server's M record) ----
            Rectangle {
                id: address
                objectName: "browserAddress"
                readonly property string url: String(viewer.meta.url || "")
                readonly property string pageTitle: String(viewer.meta.title || "")
                readonly property int tabs: Number(viewer.meta.tabs || 0)
                // a browser's page is as large as the window lets it be, its frame round it; the log has the rest
                readonly property size page: Qt.size(Number(viewer.meta.width) || 1280, Number(viewer.meta.height) || 800)
                readonly property real bars: screenArea.y + 1
                readonly property real most: mainRow.width - 16 - Math.min(278, Math.max(210, mainRow.width * 0.243))
                Layout.fillWidth: !viewer.browser
                Layout.fillHeight: !viewer.browser
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: !viewer.browser ? -1 : Math.round(Math.max(most - 160, Math.min(most, (mainRow.height - bars) * page.width / page.height + 2)))
                Layout.preferredHeight: !viewer.browser ? -1 : Math.min(mainRow.height, Math.round(bars + (Layout.preferredWidth - 2) * page.height / page.width))
                radius: Ui.cardCorner
                color: viewer.browser ? Ui.surface : "transparent"

                Rectangle { // the strip of tabs: the page shown, and how many there are (the stream names no others)
                    id: sheet
                    visible: viewer.browser
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: visible ? 42 : 0
                    topLeftRadius: address.radius
                    topRightRadius: address.radius
                    color: Ui.sidebar
                    Rectangle {
                        id: tab
                        visible: browserTitle.text !== ""
                        x: 8
                        anchors.bottom: parent.bottom
                        height: 36
                        width: Math.min(tabRow.implicitWidth + 50, sheet.width - x - tabCount.width - 28)
                        topLeftRadius: 10
                        topRightRadius: 10
                        color: Ui.surface
                        RowLayout {
                            id: tabRow
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 36
                            spacing: 8
                            Icon { name: "globe"; size: 15; color: viewer.inControl ? Ui.warn : Ui.accentInk }
                            Text {
                                id: browserTitle
                                objectName: "browserTitle"
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: address.pageTitle || address.url
                                color: Ui.strong
                                font.pixelSize: Ui.fontBody
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                                maximumLineCount: 1
                            }
                        }
                    }
                    Row {
                        id: tabCount
                        objectName: "browserTabs"
                        visible: address.tabs > 1
                        anchors.right: parent.right
                        anchors.rightMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "app-window"; size: 14; color: Ui.muted }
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

                GridLayout { // (narrow and in control: the address under the user's own, or its host wouldn't fit whole)
                    id: nav
                    visible: viewer.browser
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: sheet.bottom
                    anchors.margins: 10
                    height: visible ? implicitHeight : 0
                    columns: viewer.inControl && width < 660 ? 1 : 2
                    columnSpacing: 8
                    rowSpacing: 8
                    RowLayout { // in control: back, forward, reload, and an address of the user's own (empty: the page's has its query values hidden)
                        visible: viewer.inControl
                        Layout.fillWidth: nav.columns === 1
                        Layout.preferredWidth: nav.columns === 1 ? -1 : 98 + Math.min(235, nav.width * 0.3)
                        spacing: 2
                        IconButton { objectName: "browserBack"; icon: "arrow-left"; tip: qsTr("Back"); activeFocusOnTab: true; onClicked: viewer.ctl.nav("back") }
                        IconButton { objectName: "browserForward"; icon: "arrow-right"; tip: qsTr("Forward"); activeFocusOnTab: true; onClicked: viewer.ctl.nav("forward") }
                        IconButton { objectName: "browserReload"; icon: "refresh-cw"; tip: qsTr("Reload"); activeFocusOnTab: true; onClicked: viewer.ctl.nav("reload") }
                        Field {
                            objectName: "browserGo"
                            Layout.fillWidth: true
                            Layout.leftMargin: 10
                            implicitHeight: 34
                            rightPadding: 30
                            placeholderText: qsTr("Go to an address")
                            onTextEdited: viewer.addressError = ""
                            onAccepted: {
                                const why = viewer.ctl.go(text)
                                viewer.addressError = why
                                if (why === "") { text = ""; dev.forceActiveFocus() }
                            }
                            Keys.onEscapePressed: { text = ""; viewer.addressError = ""; dev.forceActiveFocus() }
                            Icon {
                                anchors.right: parent.right
                                anchors.rightMargin: 9
                                anchors.verticalCenter: parent.verticalCenter
                                name: "corner-down-left"
                                size: 14
                                color: Ui.muted
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Item { // where the page is, never the user's to edit
                            id: location
                            Layout.fillWidth: true
                            implicitHeight: Math.max(34, host.implicitHeight + 8)
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 6
                                anchors.rightMargin: 6
                                spacing: 0
                                Icon { name: address.url.startsWith("https://") ? "lock" : "globe"; size: 14; color: Ui.muted }
                                Text { // the host whole, on two lines if need be (a page can't paint it; it says where a sign-in goes)
                                    id: host
                                    objectName: "browserUrlHost"
                                    visible: text !== ""
                                    Layout.leftMargin: 10
                                    Layout.preferredWidth: Math.min(Math.ceil(hostSize.advanceWidth) + 1, location.width - 36)
                                    textFormat: Text.PlainText
                                    wrapMode: Text.WrapAnywhere
                                    text: viewer.urlParts(address.url)[0]
                                    color: Ui.strong
                                    font.pixelSize: Ui.fontBody
                                    font.family: Ui.mono
                                    font.weight: Font.DemiBold
                                    TextMetrics { id: hostSize; font: host.font; text: host.text }
                                }
                                Text { // (its path gives way first)
                                    objectName: "browserUrl"
                                    Layout.leftMargin: host.visible ? 0 : 10
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    textFormat: Text.PlainText
                                    text: address.url !== "" ? viewer.urlParts(address.url)[1] : dev.state === "live" ? qsTr("No page yet") : ""
                                    color: address.url === "" ? Ui.muted : Ui.text
                                    font.pixelSize: Ui.fontBody
                                    font.family: Ui.mono
                                    elide: Text.ElideRight
                                    maximumLineCount: 1
                                }
                            }
                        }
                        Row {
                            objectName: "browserViewOnly"
                            visible: !viewer.inControl
                            Layout.rightMargin: 6
                            spacing: 5
                            Icon { anchors.verticalCenter: parent.verticalCenter; name: "eye"; size: 14; color: Ui.muted }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: qsTr("View only")
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                            }
                        }
                        PrimaryButton {
                            objectName: "browserPaste"
                            visible: viewer.inControl
                            quiet: true
                            implicitHeight: 34
                            icon: "clipboard-paste"
                            text: qsTr("Paste")
                            activeFocusOnTab: true
                            Tip.shown: pointed
                            Tip.text: qsTr("Paste your clipboard's text"); Tip.keys: "Ctrl+V"
                            onClicked: { viewer.ctl.pasteClipboard(); dev.forceActiveFocus() }
                        }
                    }
                }

                Item {
                    id: screenArea
                    anchors.top: nav.visible ? nav.bottom : parent.top
                    anchors.topMargin: viewer.browser ? 10 : 0
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: viewer.browser ? 1 : 0
                    anchors.rightMargin: anchors.leftMargin
                    anchors.bottomMargin: anchors.leftMargin
                    DeviceScreen {
                        id: dev
                        objectName: "deviceScreen"
                        anchors.fill: parent
                        server: backend
                        kind: viewer.kind
                        threadId: viewer.threadId
                        radius: Ui.cardCorner
                        squareTop: viewer.browser
                        // only while it can be seen: a minimised or hidden window watches nothing
                        active: viewer.visible && viewer.visibility !== Window.Minimized && viewer.visibility !== Window.Hidden && viewer.threadId !== ""
                        opacity: state === "live" || state === "connecting" ? 1 : 0.45
                        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                        Accessible.role: Accessible.Graphic
                        Accessible.name: viewer.inControl ? qsTr("The browser's page, live: you're in control") : viewer.browser ? qsTr("The browser's page, live, view only") : qsTr("The Android device's screen, live, view only")
                        onMetaChanged: { // a device's window takes its shape once, at its first size
                            if (viewer.browser || viewer.sized || !meta.width || !meta.height) return
                            viewer.sized = true
                            const chrome = viewer.height - screenArea.height
                            const want = Math.round(screenArea.width * meta.height / meta.width) + chrome
                            viewer.height = Math.max(viewer.minimumHeight, Math.min(want, (viewer.screen ? viewer.screen.desktopAvailableHeight : 1000) - 60))
                        }
                    }
                    Rectangle { // the picture's edge
                        visible: !viewer.browser && dev.picture.width > 0
                        x: dev.picture.x - 1
                        y: dev.picture.y - 1
                        width: dev.picture.width + 2
                        height: dev.picture.height + 2
                        radius: dev.radius + 1
                        color: "transparent"
                        border.color: Ui.line
                    }
                    Rectangle { // in control: the picture takes the pointer and the keys
                        z: 1
                        objectName: "browserControlOutline"
                        visible: viewer.inControl && dev.picture.width > 0
                        x: dev.picture.x
                        y: dev.picture.y
                        width: dev.picture.width
                        height: dev.picture.height
                        bottomLeftRadius: dev.radius
                        bottomRightRadius: dev.radius
                        color: "transparent"
                        border.color: Ui.warn
                        border.width: 2
                    }
                    // the last click on this page, in the frame's pixels (A's x, y), mapped onto the picture;
                    // while the user holds the page the agent's isn't shown
                    ClickMarker {
                        id: marker
                        objectName: "browserClickRing"
                        readonly property var c: dev.lastClick
                        readonly property real fw: Number(viewer.meta.width || dev.frameSize.width || 0)
                        readonly property real fh: Number(viewer.meta.height || dev.frameSize.height || 0)
                        readonly property real px: fw > 0 ? Number(c.x || 0) * dev.picture.width / fw : 0
                        readonly property real py: fh > 0 ? Number(c.y || 0) * dev.picture.height / fh : 0
                        visible: viewer.browser && c.x !== undefined && fw > 0 && fh > 0 && dev.picture.width > 0 && dev.state === "live" && (mine || !viewer.inControl)
                        seq: Number(c.seq || 0)
                        mine: c.by === "you" || c.by === "user" // (the user's own clicks in a second colour)
                        x: dev.picture.x + px - width / 2
                        y: dev.picture.y + py - height / 2
                        roomRight: dev.picture.width - px
                        roomBelow: dev.picture.height - py
                    }
                    // a JavaScript dialog on the page (M.dialog): its words as plain text; answered while in control
                    Rectangle { // (a blocked page takes nothing)
                        visible: pageDialog.visible
                        x: dev.picture.x; y: dev.picture.y
                        width: dev.picture.width; height: dev.picture.height
                        bottomLeftRadius: dev.radius
                        bottomRightRadius: dev.radius
                        color: Qt.alpha(Ui.sidebar, 0.4)
                        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (e) => e.accepted = true }
                    }
                    FocusScope {
                        id: pageDialog
                        objectName: "browserDialog"
                        readonly property var d: viewer.browser && viewer.meta.dialog ? viewer.meta.dialog : null
                        visible: !!d && dev.state === "live"
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 40, 380)
                        height: dlgCol.implicitHeight + 40
                        // (M comes again for a new count or title: only another dialog starts anew)
                        readonly property string asked: visible ? d.type + "\n" + d.text : ""
                        property bool settling: false
                        // (a key typed as it popped up isn't an answer)
                        property int settleMs: 500
                        Timer { id: settle; interval: pageDialog.settleMs; onTriggered: pageDialog.settling = false }
                        function pressed(e, button) { if (!e.isAutoRepeat && !settling) button.clicked() }
                        onAskedChanged: { dlgAnswer.text = ""; settling = true; settle.restart(); Qt.callLater(viewer.dialogFocus) } // (later: once its parts show)
                        Keys.onEscapePressed: (e) => pressed(e, dlgCancel.visible ? dlgCancel : dlgOk)
                        Rectangle { anchors.fill: parent; radius: Ui.cardCorner; color: Ui.raised; border.color: Ui.line }
                        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons } // (a click on it never reaches the page under it)
                        ColumnLayout {
                            id: dlgCol
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 14
                            RowLayout {
                                spacing: 7
                                Icon { name: "message-square"; size: 14; color: Ui.muted }
                                Text {
                                    textFormat: Text.PlainText
                                    text: qsTr("The page asks")
                                    color: Ui.muted
                                    font.pixelSize: Ui.fontSmall
                                }
                            }
                            Text {
                                objectName: "browserDialogText"
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                text: !pageDialog.d ? "" : String(pageDialog.d.text || "") || (pageDialog.d.type === "beforeunload" ? qsTr("Leave this page? What you entered may be lost.") : "")
                                color: Ui.strong
                                font.pixelSize: Ui.fontLarge
                                font.weight: Font.DemiBold
                            }
                            Field {
                                id: dlgAnswer
                                objectName: "browserDialogAnswer"
                                visible: viewer.inControl && !!pageDialog.d && pageDialog.d.type === "prompt"
                                Layout.fillWidth: true
                                KeyNavigation.tab: dlgCancel
                                KeyNavigation.backtab: dlgOk
                                onAccepted: if (!pageDialog.settling) dlgOk.clicked()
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
                                Layout.topMargin: 4
                                spacing: 12
                                PrimaryButton {
                                    id: dlgCancel
                                    objectName: "browserDialogCancel"
                                    activeFocusOnTab: true
                                    KeyNavigation.tab: dlgOk
                                    KeyNavigation.backtab: dlgAnswer.visible ? dlgAnswer : dlgOk
                                    function pressKey(e) { pageDialog.pressed(e, dlgCancel) }
                                    visible: !!pageDialog.d && pageDialog.d.type !== "alert"
                                    quiet: true
                                    implicitHeight: 28
                                    text: qsTr("Cancel")
                                    onClicked: { viewer.ctl.answerDialog(false, ""); dev.forceActiveFocus() }
                                }
                                PrimaryButton {
                                    id: dlgOk
                                    objectName: "browserDialogOk"
                                    activeFocusOnTab: true
                                    KeyNavigation.tab: dlgAnswer.visible ? dlgAnswer : dlgCancel.visible ? dlgCancel : dlgOk
                                    KeyNavigation.backtab: dlgCancel.visible ? dlgCancel : dlgOk
                                    function pressKey(e) { pageDialog.pressed(e, dlgOk) }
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
                Rectangle { visible: viewer.browser; anchors.fill: parent; radius: parent.radius; color: "transparent"; border.color: Ui.line }
            }

            BrowserActions {
                objectName: "browserActions"
                visible: viewer.browser
                Layout.fillWidth: true
                Layout.fillHeight: true
                actions: dev.actions
                onPage: marker.visible ? marker.seq : 0
                mode: dev.state !== "live" ? "" : viewer.inControl ? qsTr("You're in control") : viewer.ctl.other ? qsTr("A viewer is in control") : qsTr("Watching")
                tone: viewer.inControl ? Ui.warn : Ui.accentInk
            }
        }

        // ---- the foot: what the stream does (a device's), a browser's memory; the chat; Stop ----
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: viewer.browser ? 18 : 0
            Layout.rightMargin: viewer.browser ? 12 : 0
            Layout.preferredHeight: viewer.browser ? 69 : -1
            spacing: viewer.browser ? 12 : 8
            StatusLamp {
                visible: !viewer.browser
                Layout.alignment: Qt.AlignVCenter
                status: viewer.lamp
            }
            Text {
                objectName: "deviceViewerState"
                visible: !viewer.browser
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: viewer.footWords()
                color: dev.state === "error" ? Ui.bad : Ui.muted
                font.pixelSize: Ui.fontBody
                elide: Text.ElideRight
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            Icon { visible: memText.visible; name: "memory-stick"; size: 16; color: Ui.muted }
            Text { // a browser's memory: "412 MB of 2.0 GB"
                id: memText
                objectName: "deviceViewerMemory"
                visible: viewer.browser && text !== "" && !(viewer.inControl && viewer.narrow)
                textFormat: Text.PlainText
                text: viewer.browser ? viewer.memoryLine() : ""
                color: Ui.muted
                font.pixelSize: Ui.fontBody
                font.family: Ui.mono
            }
            Meter {
                visible: memText.visible && viewer.memoryCap > 0 && !viewer.inControl
                implicitWidth: 74
                share: viewer.memoryCap > 0 ? Number(viewer.res.memory.used || 0) / viewer.memoryCap : 0
                fill: Ui.muted
            }
            Text { // in control: when it hands back by itself, and the keys that hand back now
                objectName: "browserControlHint"
                visible: viewer.inControl
                Layout.leftMargin: 6
                Layout.fillWidth: viewer.width < 900 // (elided only where the foot is short of room)
                textFormat: Text.PlainText
                text: viewer.controlHint()
                color: viewer.ctl.idleLeft > 0 && viewer.ctl.idleLeft <= 30 ? Ui.warn : Ui.muted
                font.pixelSize: Ui.fontBody
                elide: Text.ElideRight
            }
            KeyCap { objectName: "browserControlKeys"; visible: viewer.inControl; text: "Ctrl+Alt+Esc" }
            Item { visible: viewer.browser; Layout.fillWidth: true; Layout.preferredWidth: 0 }
            PrimaryButton {
                id: chatBtn
                objectName: "deviceViewerOpenChat"
                quiet: true
                flat: true
                implicitHeight: viewer.browser ? 34 : 28
                icon: viewer.browser ? "message-square" : ""
                text: qsTr("Open chat")
                activeFocusOnTab: true
                onClicked: viewer.openChat(viewer.threadId)
                HoverRing { on: viewer.browser && chatBtn.hovered }
            }
            Rectangle { visible: viewer.browser && stopBtn.visible; implicitWidth: 1; implicitHeight: 16; color: Ui.line }
            ConfirmButton {
                id: stopBtn
                objectName: "deviceViewerStop"
                visible: viewer.running
                implicitHeight: viewer.browser ? 34 : 28
                text: viewer.browser ? qsTr("Stop browser") : qsTr("Stop device")
                icon: armed ? "" : "square"
                confirmText: viewer.browser ? qsTr("Stop? Its profile stays") : qsTr("Stop? The app's state stays")
                busy: viewer.stopping
                enabled: !viewer.stopping
                activeFocusOnTab: true
                onConfirmed: viewer.stopDevice()
                HoverRing { on: viewer.browser && stopBtn.hovered && stopBtn.enabled }
            }
        }
    }
}
