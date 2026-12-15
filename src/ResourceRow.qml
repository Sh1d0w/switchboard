import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Switchboard

// One chat resource (switchboard-core: docs/site/reference/client-contract.md, "Chat resources"),
// as every list draws it — the chat's, the coordinator's, the project's and the machine's: its
// kind and name (or its chat's title), the state with its uptime, what it holds, its disk, when it
// stops or why it stopped, and its actions (Stop and Free disk ask once more; Set up again when
// the machine is the cause; Watch on a running Android device or browser, with how many watch it;
// Start on a browser stopped in a live chat). A preparing one shows its step and a bar instead. A
// machine that stopped reporting leaves it dimmed, with no actions.
Item {
    id: row
    property var r: ({})
    property double now: Date.now()    // this clock; the list ticks it every second
    property string title: r.kind === "android" ? Res.deviceRowTitle(r) : Res.kindName(r.kind)
    // the name's quiet second half: a browser's Chrome ("Chrome 159")
    property string titleDetail: r.kind === "browser" ? Res.chromeWord(r.detail ? r.detail.chrome : "") : ""
    property bool titleLink: false     // the title opens its chat
    property bool keptInState: false   // "Stopped · 1.2 GB kept" (the project's and the machine's lists)
    signal openChat(string threadId)
    readonly property double serverNow: now + backend.resourceOffset
    readonly property bool preparing: r.state === "preparing"
    property bool acting: false        // a request of this row is on its way, or taken and its new state not here yet
    property bool starting: false      // (that request is Start: only its button turns)
    readonly property string rstate: r.state || ""
    // (a Stop or Free disk the server took: the buttons wait for the row's next state, or for it to
    // go, so it isn't asked a second time in between; 10 s at most)
    onRstateChanged: if (sentWait.running) { sentWait.stop(); acting = false }
    Timer { id: sentWait; interval: 10000; onTriggered: row.acting = false }
    // its actions (a child's `visible` reads false while its row is hidden: named here, once)
    readonly property bool canStop: Res.live(r)
    readonly property bool canFree: r.state === "stopped" || r.state === "failed" || r.state === "stopping"
    readonly property bool canSetup: (backend.resourceShared, backend.machines, Res.machineCause(r)) // (what it reads, named: a singleton's reads aren't tracked)
    readonly property bool canWatch: Res.watchable(r.kind) && r.state === "running" // (its live screen, view only)
    // Start: a browser stopped in a chat that runs (its project's options; ends the hold of the user's own Stop)
    readonly property bool canStart: r.kind === "browser" && r.state === "stopped" && ["running", "idle", "starting"].indexOf((backend.threads, backend.chatStatus(r.thread_id || ""))) >= 0
    readonly property int viewers: Res.viewersOf(r)
    objectName: "resourceRow"
    implicitHeight: col.implicitHeight + 16
    opacity: r.stale ? 0.55 : 1

    function act(method, path, body, wait) {
        acting = true
        starting = path.endsWith("/start")
        const was = rstate
        backend.request(method, path, body, (e) => {
            if (e) backend.toast(e)
            if (!e && wait && row.rstate === was) sentWait.restart()
            else row.acting = false
        })
    }
    readonly property string base: "/threads/" + (r.thread_id || "") + "/resources/" + (r.kind || "")

    RowLayout {
        id: col
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: Res.kindIcon(row.r.kind); size: 14; color: row.r.state === "failed" ? Ui.warn : Ui.accent }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout { // 1: the name (or its chat), and the state with its uptime
                Layout.fillWidth: true
                spacing: 8
                Text {
                    id: titleText
                    objectName: "resourceTitle"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: row.title
                    color: row.titleLink && titleHover.hovered ? Ui.accent : Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                    HoverHandler { id: titleHover; enabled: row.titleLink; cursorShape: Qt.PointingHandCursor }
                    TapHandler { enabled: row.titleLink; onTapped: row.openChat(row.r.thread_id) }
                }
                Text {
                    objectName: "resourceTitleDetail"
                    visible: text !== ""
                    textFormat: Text.PlainText
                    text: row.titleDetail
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
                Text {
                    objectName: "resourceState"
                    textFormat: Text.PlainText
                    text: Res.stateWords(row.r, row.serverNow, row.keptInState)
                    color: row.r.state === "failed" ? Ui.warn : row.r.state === "running" ? Ui.text : Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.family: Ui.mono
                }
            }
            // ---- preparing: its step and a bar, in place of the rest ----
            Text {
                objectName: "resourcePrep"
                visible: row.preparing
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: row.preparing ? Res.prepLine(row.r, row.now) : ""
                color: Ui.text
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
            }
            ProgressLine {
                visible: row.preparing
                Layout.fillWidth: true
                Layout.topMargin: 2
                share: row.preparing ? Res.prepShare(row.r) : 0
            }
            // ---- 2: what it is and holds ----
            Text {
                objectName: "resourceHolds"
                readonly property var parts: Res.holdParts(row.r)
                visible: !row.preparing && parts.length > 0
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: parts.map(p => p.text).join(" · ")
                color: parts.some(p => p.warn) ? Ui.warn : Ui.muted
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
            }
            // ---- 3: its disk ----
            Text {
                id: diskText
                objectName: "resourceDisk"
                // (stopped with nothing shared: the reason's line says what's kept)
                visible: !row.preparing && text !== "" && !(row.r.state === "stopped" && !(row.r.disk && Number(row.r.disk.shared || 0) > 0))
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: Res.diskLine(row.r)
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
                HoverHandler { id: diskHover }
                ToolTip.visible: diskHover.hovered
                ToolTip.delay: 400
                ToolTip.text: Res.diskTip(row.r)
            }
            // ---- 5 (a device): who watches its screen now ----
            RowLayout {
                objectName: "resourceViewers"
                visible: row.viewers > 0 && Res.live(row.r) && !row.preparing
                Layout.fillWidth: true
                spacing: 5
                Icon { name: "eye"; size: 12; color: Ui.muted }
                Text {
                    objectName: "resourceViewersText"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: Res.watchingWord(row.viewers)
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
            // ---- 4: when it stops, or why; and the actions ----
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: stopText.text !== "" || (!row.r.stale && (row.canStop || row.canFree || row.canSetup || row.canWatch || row.canStart))
                Text {
                    id: stopText
                    objectName: "resourceStops"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: row.preparing ? "" : Res.stopLine(row.r, row.serverNow)
                    color: row.r.state === "failed" ? Ui.bad : Ui.muted
                    font.pixelSize: Ui.fontSmall
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
                Row {
                    id: actions
                    Layout.alignment: Qt.AlignBottom | Qt.AlignRight
                    spacing: 6
                    visible: !row.r.stale && (row.canStop || row.canFree || row.canSetup || row.canWatch || row.canStart)
                    PrimaryButton {
                        objectName: "resourceWatch"
                        visible: row.canWatch
                        implicitHeight: 28
                        quiet: true
                        text: qsTr("Watch")
                        icon: "eye"
                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        ToolTip.text: row.r.kind === "browser" ? qsTr("Its page, live (view only)") : qsTr("Its screen, live (view only)")
                        onClicked: backend.watchScreen(row.r.thread_id, row.r.kind)
                    }
                    PrimaryButton {
                        objectName: "resourceStart"
                        visible: row.canStart
                        implicitHeight: 28
                        quiet: true
                        text: qsTr("Start")
                        icon: "play"
                        busy: row.acting && row.starting
                        enabled: !row.acting
                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        ToolTip.text: qsTr("Starts it with the project's options.")
                        onClicked: row.act("POST", row.base + "/start", null, true)
                    }
                    ConfirmButton {
                        id: stopBtn
                        objectName: "resourceStop"
                        visible: row.canStop
                        implicitHeight: 28
                        text: qsTr("Stop")
                        icon: armed ? "" : "square"
                        confirmText: Res.stopConfirm(row.r)
                        busy: row.acting
                        enabled: !row.acting
                        ToolTip.visible: hovered && !armed && Res.stopTip(row.r) !== ""
                        ToolTip.delay: 500
                        ToolTip.text: Res.stopTip(row.r)
                        onConfirmed: row.act("POST", row.base + "/stop", null, true)
                    }
                    ConfirmButton {
                        id: freeBtn
                        objectName: "resourceFree"
                        visible: row.canFree
                        implicitHeight: 28
                        text: qsTr("Free disk")
                        icon: armed ? "" : "trash-2"
                        confirmText: Res.freeConfirm(row.r)
                        busy: row.acting && !row.starting && row.r.state !== "failed"
                        enabled: !row.acting && row.r.state !== "stopping"
                        ToolTip.visible: hovered && row.r.state === "stopping"
                        ToolTip.delay: 300
                        ToolTip.text: qsTr("Stop it first.")
                        onConfirmed: row.act("DELETE", row.base + "/disk", null, true)
                    }
                    PrimaryButton {
                        id: setupBtn
                        objectName: "resourceSetup"
                        visible: row.canSetup
                        implicitHeight: 28
                        quiet: true
                        text: qsTr("Set up again")
                        icon: "refresh-cw"
                        enabled: !row.acting
                        onClicked: row.act("POST", "/machines/" + encodeURIComponent(row.r.machine_id) + "/resources/setup", { kind: row.r.kind })
                    }
                }
            }
        }
    }
}
