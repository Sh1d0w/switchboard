import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Switchboard

// The chat header's ••• menu: the groups the compact bar leaves out (VIEWS, THIS CHAT,
// WHERE IT RUNS — the context line's home). The view rows open the dock's views; Connected
// tools opens the project's network settings, not the dock chip's list. What the chat is
// comes from ChatPane and the views' state from ChatDock (its pills'): the menu derives
// neither again. Up and Down move over the rows that do something, Enter runs one, Esc closes.
Item {
    id: btn
    objectName: "chatOverflow"
    implicitWidth: 28
    implicitHeight: 28
    // what the chat is (ChatPane's)
    property bool helper: false       // an agent (a chat with a parent)
    property bool lean: false         // the coordinator: no checkout, no branch of its own
    property bool consult: false      // a consult agent (@model in a chat)
    property bool consultEnded: false
    property bool working: false
    property bool canMarkDone: false
    property bool hasEffort: false    // its model has effort levels
    property string effortText: ""    // the effort in effect, in words
    // the views' state (ChatDock's: the same counts and trouble as its pills)
    property int pullCount: 0
    property bool pullTrouble: false
    property color pullTroubleTint: Ui.bad
    property int artifactCount: 0
    property var toolsServers: []     // the project's connected tools (the dock's Tools pill)
    property bool toolsOffline: false
    property bool toolTrouble: false
    property color toolTroubleTint: Ui.bad
    property bool timersInBar: false  // the timers chip is in the bar: no Timers row here
    property bool resourcesTree: false // a coordinator: its agents' resources
    signal inspectView(string tab)
    signal pickModel()
    signal editProject()
    signal stopChat()
    signal markChatDone()
    signal endChatConsult()
    signal askOperator() // a conversation with Operator about this chat (its project's scope)

    readonly property var t: backend.thread
    // each THIS CHAT row's visibility, named once: the rows, the group's label and its
    // separator all read these
    readonly property bool modelShown: !consult // (a consult agent keeps the model it was asked of)
    readonly property bool projectShown: !helper
    readonly property bool timersShown: backend.timers.length > 0 && !timersInBar
    readonly property bool stopShown: working && !consultEnded
    readonly property bool markDoneShown: canMarkDone
    readonly property bool endShown: consult && !consultEnded
    readonly property bool operatorShown: backend.operatorSupported && (t.id || "") !== ""
    // what runs beside the chat (switchboard-core: client-contract.md, "Chat resources"): the row
    // stays, dimmed, with nothing (a project with Docker off: only while something is kept)
    readonly property var resources: (backend.resources, backend.threads, backend.chatResources(t.id || "", resourcesTree))
    // the browser (a server that has it: a machine says whether it can run one; client-contract.md, "Agents' browser")
    readonly property bool browserOn: backend.project.browser === "on" && (backend.machines, backend.machines.some(m => !!(m.capability && m.capability.browser)))
    readonly property bool resourcesShown: backend.resourcesSupported && (backend.project.docker !== "off" || backend.project.android === "on" || browserOn || resources.length > 0)
    // the dimmed row's words: what starts beside the chat, and when
    function nothingRunsTip() {
        const docker = backend.project.docker !== "off", android = backend.project.android === "on"
        if (!android && !browserOn) return qsTr("Nothing runs beside this chat. Docker starts when an agent first uses it.")
        if (!browserOn) return docker ? qsTr("Nothing runs beside this chat. Docker starts when an agent first uses it, its Android device when the agent asks for it.")
                                      : qsTr("Nothing runs beside this chat. Its Android device starts when the agent asks for it.")
        const parts = []
        if (docker) parts.push(qsTr("Docker starts when an agent first uses it"))
        if (android) parts.push(qsTr("its Android device when the agent asks for it"))
        parts.push(parts.length > 0 ? qsTr("its browser when the agent first opens a page") : qsTr("Its browser starts when the agent first opens a page"))
        return qsTr("Nothing runs beside this chat. %1.").arg(parts.join(", "))
    }
    readonly property bool resourcesDetail: resources.length > 0
    readonly property bool chatShown: modelShown || projectShown || timersShown || resourcesShown || stopShown || markDoneShown || endShown || operatorShown
    // where it runs (as the header's old context line)
    readonly property string machine: (backend.machines, backend.machineName(t.machine_id || ""))
    readonly property var placement: t.placement || ({})
    readonly property bool placedHere: placement.machine !== undefined && placement.machine === (t.machine_id || "local")
    readonly property bool machineShown: machine !== "" || (placedHere && backend.machines.length > 1)
    readonly property string branch: t.branch || ""
    readonly property bool branchShown: lean || branch !== ""
    readonly property bool runsShown: machineShown || branchShown

    // The keyboard's row (and the pointer's: one row lit at a time), by its objectName.
    property string currentName: ""
    function navRows() { // the rows that do something, in the menu's order
        return [pullsRow, artifactsRow, memoryRow, skillsRow, toolsRow, modelRow, projectRow, operatorRow, timersRow, resourcesRow, stopRow, markDoneRow, endRow].filter(r => r.shown && !r.dimmed)
    }
    function step(by) {
        const rows = navRows()
        if (rows.length === 0) return
        const i = rows.findIndex(r => r.objectName === currentName)
        const next = i < 0 ? (by > 0 ? 0 : rows.length - 1) : Math.max(0, Math.min(rows.length - 1, i + by))
        currentName = rows[next].objectName
    }
    function activateCurrent() {
        const r = navRows().find(r => r.objectName === currentName)
        if (r) r.activated()
    }

    IconButton {
        anchors.fill: parent
        icon: "ellipsis"
        tip: qsTr("More: views, this chat, where it runs")
        active: menu.visible
        onClicked: menu.visible ? menu.close() : menu.open()
    }

    Popup {
        id: menu
        objectName: "overflowMenu"
        y: btn.height + 6
        x: btn.width - width
        width: 288
        padding: 6
        margins: 8 // (kept inside the window)
        focus: true // (Esc and the arrows reach it at once)
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        onAboutToShow: btn.currentName = "" // (no row lit until the keys or the pointer pick one)
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
            NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
        }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
        background: Rectangle { radius: Math.max(Ui.radius, 8); color: Ui.raised; border.color: Ui.line }

        // a row: icon, label, then its detail (a count, the effort), a trouble glyph, and the
        // shortcut at the end. passive: a line of information (WHERE IT RUNS) — no hover, no click.
        component Row32: Rectangle {
            id: row
            property bool shown: true
            property string icon: ""
            property string label: ""
            property bool mono: false        // the label in the mono font (a branch)
            property string detail: ""       // right of the label
            property bool detailMono: true   // (a count: mono; words: the body font)
            property string shortcut: ""
            property bool trouble: false
            property color troubleTint: Ui.bad
            property bool danger: false
            property bool passive: false
            property bool dimmed: false      // nothing to open now: shown, inert
            property string tip: ""
            readonly property bool current: !passive && !dimmed && btn.currentName !== "" && btn.currentName === objectName
            signal activated()
            visible: shown
            opacity: dimmed ? 0.45 : 1
            width: menu.availableWidth
            height: 32
            radius: Math.max(Ui.smallRadius, 5)
            color: row.current ? Ui.selection : "transparent"
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            HoverHandler {
                id: rh
                cursorShape: row.passive || row.dimmed ? Qt.ArrowCursor : Qt.PointingHandCursor
                onHoveredChanged: if (hovered && !row.passive && !row.dimmed) btn.currentName = row.objectName
            }
            TapHandler { enabled: !row.passive && !row.dimmed; onTapped: row.activated() }
            ToolTip { // (its own: a long reason wraps instead of running off the window)
                id: rowTip
                visible: row.tip !== "" && rh.hovered
                delay: 400
                text: row.tip
                width: Math.min(implicitWidth, 440)
                contentItem: Text { text: rowTip.text; textFormat: Text.PlainText; font: rowTip.font; wrapMode: Text.Wrap; color: rowTip.Material.foreground }
            }
            Accessible.role: row.passive ? Accessible.StaticText : Accessible.MenuItem
            Accessible.name: row.label + (row.detail !== "" ? ", " + row.detail : "")
            Accessible.description: row.tip
            Accessible.onPressAction: if (!row.passive && !row.dimmed) row.activated()
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 8
                Icon {
                    visible: row.icon !== ""
                    Layout.alignment: Qt.AlignVCenter
                    name: row.icon
                    size: 14
                    color: row.danger ? Ui.bad : Ui.muted
                }
                Text {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    textFormat: Text.PlainText
                    text: row.label
                    color: row.danger ? Ui.bad : row.passive ? Ui.text : Ui.strong
                    font.pixelSize: row.mono ? Ui.fontSmall + 1 : Ui.fontBody
                    font.family: row.mono ? Ui.mono : Qt.application.font.family
                    elide: Text.ElideRight
                }
                Text {
                    visible: row.detail !== ""
                    Layout.alignment: Qt.AlignVCenter
                    textFormat: Text.PlainText
                    text: row.detail
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.family: row.detailMono ? Ui.mono : Qt.application.font.family
                }
                Icon {
                    visible: row.trouble
                    Layout.alignment: Qt.AlignVCenter
                    name: "triangle-alert"
                    size: 13
                    color: row.troubleTint
                }
                Text {
                    visible: row.shortcut !== ""
                    Layout.alignment: Qt.AlignVCenter
                    textFormat: Text.PlainText
                    text: row.shortcut
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall - 1
                }
            }
        }
        component Group: Text {
            property string title: ""
            x: 10
            width: parent.width - 20
            topPadding: 6
            bottomPadding: 2
            textFormat: Text.PlainText
            text: title
            font.capitalization: Font.AllUppercase
            font.pixelSize: Ui.fontSmall - 1
            font.bold: true
            color: Ui.muted
        }
        component Sep: Item {
            width: menu.availableWidth
            height: 9
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                x: 10
                width: parent.width - 20
                height: 1
                color: Ui.line
            }
        }

        contentItem: Column {
            focus: true // (the arrows and Enter: Esc is the popup's own)
            spacing: 2
            Keys.onUpPressed: btn.step(-1)
            Keys.onDownPressed: btn.step(1)
            Keys.onReturnPressed: btn.activateCurrent()
            Keys.onEnterPressed: btn.activateCurrent()

            // ---- VIEWS: the shared views (the dock's pills, which leave it when it's narrow) ----
            Group { title: qsTr("Views") }
            Row32 {
                id: pullsRow
                objectName: "ovPulls"
                icon: "git-pull-request"
                label: qsTr("Pull requests")
                detail: btn.pullCount > 0 ? String(btn.pullCount) : ""
                trouble: btn.pullTrouble
                troubleTint: btn.pullTroubleTint
                shortcut: Ui.keys.pulls
                onActivated: { menu.close(); btn.inspectView("pulls") }
            }
            Row32 {
                id: artifactsRow
                objectName: "ovArtifacts"
                icon: "layers"
                label: qsTr("Artifacts")
                detail: btn.artifactCount > 0 ? String(btn.artifactCount) : ""
                shortcut: Ui.keys.artifacts
                onActivated: { menu.close(); btn.inspectView("artifacts") }
            }
            Row32 {
                id: memoryRow
                objectName: "ovMemory"
                icon: "book-open"
                label: qsTr("Memory")
                shortcut: Ui.keys.memory
                onActivated: { menu.close(); btn.inspectView("memory") }
            }
            Row32 {
                id: skillsRow
                objectName: "ovSkills"
                icon: "wand-sparkles"
                label: qsTr("Skills")
                shortcut: Ui.keys.skills
                onActivated: { menu.close(); btn.inspectView("skills") }
            }
            Row32 {
                id: toolsRow
                objectName: "ovTools"
                icon: btn.toolsOffline ? "unplug" : "plug"
                label: qsTr("Connected tools")
                detail: btn.toolsServers.length > 0 ? String(btn.toolsServers.length) : ""
                trouble: btn.toolTrouble
                troubleTint: btn.toolTroubleTint
                onActivated: { menu.close(); backend.openProjectSettings(backend.projectId, "network") }
            }

            Sep { visible: btn.chatShown }

            // ---- THIS CHAT: the routes, the timers, and what applies now ----
            Group { visible: btn.chatShown; title: qsTr("This chat") }
            Row32 {
                id: modelRow
                objectName: "ovModel"
                icon: "gauge"
                // the effort in effect beside it (at the tight form the bar's chip has no room for it)
                label: btn.hasEffort ? qsTr("Model & effort…") : qsTr("Model…")
                detail: btn.hasEffort ? btn.effortText : ""
                detailMono: false
                shortcut: Ui.keys.pickModel
                shown: btn.modelShown
                onActivated: { menu.close(); btn.pickModel() }
            }
            Row32 {
                id: projectRow
                objectName: "ovProject"
                icon: "settings"
                label: qsTr("Project settings…")
                shortcut: Ui.keys.projectSettings
                shown: btn.projectShown
                onActivated: { menu.close(); btn.editProject() }
            }
            Row32 {
                id: operatorRow
                objectName: "ovOperator"
                icon: "headset"
                label: qsTr("Ask Operator about this chat")
                tip: qsTr("A new conversation with Operator about this chat, in its project")
                shown: btn.operatorShown
                onActivated: { menu.close(); btn.askOperator() }
            }
            Row32 {
                id: timersRow
                objectName: "ovTimers"
                icon: "alarm-clock"
                label: qsTr("Timers")
                detail: String(backend.timers.length)
                shown: btn.timersShown
                onActivated: { menu.close(); timersList.open() }
            }
            Row32 {
                id: resourcesRow
                objectName: "ovResources"
                icon: "container"
                label: btn.resourcesTree ? qsTr("Agents' resources") : qsTr("Resources")
                // "2 running", or what the stopped ones keep on disk ("1.4 GB kept")
                detail: {
                    const on = btn.resources.filter(r => r.state !== "stopped").length
                    if (on > 0) return qsTr("%1 running").arg(on)
                    let kept = 0
                    for (const r of btn.resources) kept += r.disk ? Number(r.disk.own || 0) : 0
                    return kept > 0 ? qsTr("%1 kept").arg(Res.bytes(kept)) : ""
                }
                detailMono: false
                trouble: btn.resources.some(r => r.state === "failed")
                troubleTint: Ui.warn
                shown: btn.resourcesShown
                dimmed: !btn.resourcesDetail
                tip: !dimmed ? "" : btn.nothingRunsTip()
                onActivated: { menu.close(); resourcesList.open() }
            }
            Row32 {
                id: stopRow
                objectName: "ovStop"
                icon: "square"
                // as the bar's Stop: an agent stops alone (Ctrl+.); another chat with its agents
                // (Ctrl+Shift+>: ChatPane's backend.stop(!isHelper))
                label: btn.helper ? qsTr("Stop") : qsTr("Stop chat and its agents")
                shortcut: btn.helper ? Ui.keys.stop : Ui.keys.stopTree
                tip: btn.consult ? qsTr("Stop: ends this consult agent") : btn.helper ? qsTr("Stop this agent") : qsTr("Stop this chat and its agents")
                danger: true
                shown: btn.stopShown
                onActivated: { menu.close(); btn.stopChat() }
            }
            Row32 {
                id: markDoneRow
                objectName: "ovMarkDone"
                icon: "check"
                label: qsTr("Mark done")
                tip: qsTr("Archive this agent and free its container and files. Its transcript, artifacts and committed branch stay.")
                shown: btn.markDoneShown
                onActivated: { menu.close(); btn.markChatDone() }
            }
            Row32 {
                id: endRow
                objectName: "ovEnd"
                icon: "square"
                label: qsTr("End")
                tip: qsTr("End this consult agent now: its runner, processes and files are freed, and the chat that asked it hears what it changed. Its chat stays as a read-only record.")
                shown: btn.endShown
                onActivated: { menu.close(); btn.endChatConsult() }
            }

            Sep { visible: btn.runsShown }

            // ---- WHERE IT RUNS: the branch and the machine (the context line's home) ----
            Group { visible: btn.runsShown; title: qsTr("Where it runs") }
            Row32 {
                objectName: "ovMachine"
                icon: "laptop"
                label: btn.machine !== "" ? qsTr("on %1").arg(btn.machine) : qsTr("on the server")
                trouble: btn.placedHere && !!btn.placement.warning
                troubleTint: Ui.warn
                passive: true
                shown: btn.machineShown
                // why it started there: only when the server chose the place (as the old header)
                tip: {
                    if (!btn.placedHere) return ""
                    const p = btn.placement
                    const why = qsTr("Started here: %1").arg(p.reason || "")
                    return p.warning ? why + "\n" + p.warning : why
                }
            }
            Row32 {
                objectName: "ovBranch"
                icon: "git-branch"
                // the agent's own branch, as it is (mono); a coordinator has no checkout: its old
                // branch (kept for the server's hand-over) isn't where any work happens
                label: btn.lean ? qsTr("plans and delegates · base sb/main") : btn.branch
                mono: !btn.lean
                passive: true
                shown: btn.branchShown
            }
        }
    }

    // the timers, when their chip has left the bar: the same list TimersChip opens
    TimersList {
        id: timersList
        x: btn.width - width
        y: btn.height + 6
    }
    function openResources() { resourcesList.open() }
    // what runs beside the chat, from the Resources row: the list the header's chip opens
    ResourcesList {
        id: resourcesList
        tree: btn.resourcesTree
        x: btn.width - width
        y: btn.height + 6
    }
    Connections { target: backend; function onThreadSelected() { menu.close() } }
}
