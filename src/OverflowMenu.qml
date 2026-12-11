import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// The chat header's ••• menu: what the compact bar leaves out (the approved redesign). Groups:
//   VIEWS         the shared views — the dock's pills, which leave the dock when it's narrow
//   THIS CHAT     the routes to the model and the project settings, the timers (when their chip
//                 has left the bar), and Stop / Mark done / End while they apply
//   WHERE IT RUNS the branch and the machine — the context line's home, at every width
// Rows are the app's popup rows (32 px, as the effort menu's); the groups are labelled. Every
// row keeps its view's shortcut; the view rows open the same views the dock's pills do.
//   OverflowMenu { toolsServers: dock.toolsServers; timersInBar: …; onInspectView: (tab) => … }
Item {
    id: btn
    objectName: "chatOverflow"
    implicitWidth: 28
    implicitHeight: 28
    property var toolsServers: []    // the project's connected tools (the dock's Tools pill)
    property bool toolsOffline: false
    property bool timersInBar: false // the timers chip is in the bar: no Timers row here
    signal inspectView(string tab)
    signal pickModel()
    signal editProject()
    signal stopChat()
    signal markChatDone()
    signal endChatConsult()

    readonly property var t: backend.thread
    readonly property bool helper: (t.parent_id || "") !== ""
    readonly property bool lean: !helper && t.kind === "orchestrator"
    readonly property bool consult: (t.consult || "") !== ""
    readonly property bool consultEnded: t.consult === "ended"
    readonly property bool working: t.status === "running" || t.status === "starting"
    readonly property bool canMarkDone: helper && !consult && !working && !(t.done_by || "")
    // the THIS CHAT group has a row when any of its rows applies
    readonly property bool chatShown: !consult || !helper || backend.timers.length > 0
                                      || (working && !consultEnded) || canMarkDone || (consult && !consultEnded)

    // this chat's tree's requests and the project's trouble with them (as the dock's pill)
    readonly property string root: backend.threadId
    readonly property string roots: (backend.threads, backend.pulls.map(pr => backend.isUnder(pr.thread_id, root) ? "1" : "0").join(""))
    readonly property var opens: (roots, backend.pulls.filter(pr => root !== "" && backend.isUnder(pr.thread_id, root) && pr.state === "open"))
    readonly property bool trouble: opens.some(pr => Ui.prTrouble(pr))
    readonly property var troubledElsewhere: (roots, backend.pulls.filter(pr => pr.state === "open" && Ui.prTrouble(pr) && !backend.isUnder(pr.thread_id, root)))
    readonly property bool pullTrouble: trouble || troubledElsewhere.length > 0
    // the artifacts the Artifacts row counts (as the dock's pill: the chat's own, or the project's)
    readonly property int artifactCount: backend.artifactScope === "" ? backend.artifactsTotal : backend.chatArtifactsTotal
    readonly property bool toolTrouble: !toolsOffline && toolsServers.some(s => s.status !== "connected")
    // where it runs (as the header's old context line)
    readonly property string machine: (backend.machines, backend.machineName(t.machine_id || ""))
    readonly property var placement: t.placement || ({})
    readonly property bool placedHere: placement.machine !== undefined && placement.machine === (t.machine_id || "local")
    readonly property bool machineShown: machine !== "" || (placedHere && backend.machines.length > 1)
    readonly property string branch: t.branch || ""
    readonly property bool branchShown: lean || branch !== ""
    readonly property bool runsShown: machineShown || branchShown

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
        width: 264
        padding: 6
        margins: 8 // (kept inside the window)
        focus: true // (Esc reaches it at once)
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
            NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
        }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
        background: Rectangle { radius: Math.max(Ui.radius, 8); color: Ui.raised; border.color: Ui.line }

        // a row: icon, label, then its count, a trouble glyph, and the shortcut at the end.
        // passive: a line of information (WHERE IT RUNS) — no hover, no click.
        component Row32: Rectangle {
            id: row
            property string icon: ""
            property string label: ""
            property string detail: "" // the count, right of the label
            property string shortcut: ""
            property bool trouble: false
            property bool danger: false
            property bool passive: false
            property string tip: ""
            signal activated()
            width: menu.availableWidth
            height: 32
            radius: Math.max(Ui.smallRadius, 5)
            color: !row.passive && rh.hovered ? Ui.selection : "transparent"
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            HoverHandler { id: rh; cursorShape: row.passive ? Qt.ArrowCursor : Qt.PointingHandCursor }
            TapHandler { enabled: !row.passive; onTapped: row.activated() }
            ToolTip.visible: row.tip !== "" && rh.hovered
            ToolTip.text: row.tip
            ToolTip.delay: 400
            Accessible.role: row.passive ? Accessible.StaticText : Accessible.MenuItem
            Accessible.name: row.label + (row.detail !== "" ? ", " + row.detail : "")
            Accessible.onPressAction: if (!row.passive) row.activated()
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
                    font.pixelSize: Ui.fontBody
                    elide: Text.ElideRight
                }
                Text {
                    visible: row.detail !== ""
                    Layout.alignment: Qt.AlignVCenter
                    textFormat: Text.PlainText
                    text: row.detail
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.family: Ui.mono
                }
                Icon {
                    visible: row.trouble
                    Layout.alignment: Qt.AlignVCenter
                    name: "triangle-alert"
                    size: 13
                    color: Ui.bad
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
            spacing: 2

            // ---- VIEWS: the shared views (the dock's pills, which leave it when it's narrow) ----
            Group { title: qsTr("Views") }
            Row32 {
                objectName: "ovPulls"
                icon: "git-pull-request"
                label: qsTr("Pull requests")
                detail: btn.opens.length > 0 ? String(btn.opens.length) : ""
                trouble: btn.pullTrouble
                shortcut: "Ctrl+Shift+P"
                onActivated: { menu.close(); btn.inspectView("pulls") }
            }
            Row32 {
                objectName: "ovArtifacts"
                icon: "layers"
                label: qsTr("Artifacts")
                detail: btn.artifactCount > 0 ? String(btn.artifactCount) : ""
                shortcut: "Ctrl+Shift+A"
                onActivated: { menu.close(); btn.inspectView("artifacts") }
            }
            Row32 {
                objectName: "ovMemory"
                icon: "book-open"
                label: qsTr("Memory")
                shortcut: "Ctrl+Shift+M"
                onActivated: { menu.close(); btn.inspectView("memory") }
            }
            Row32 {
                objectName: "ovSkills"
                icon: "wand-sparkles"
                label: qsTr("Skills")
                shortcut: "Ctrl+Shift+K"
                onActivated: { menu.close(); btn.inspectView("skills") }
            }
            Row32 {
                objectName: "ovTools"
                icon: btn.toolsOffline ? "unplug" : "plug"
                label: qsTr("Connected tools")
                detail: btn.toolsServers.length > 0 ? String(btn.toolsServers.length) : ""
                trouble: btn.toolTrouble
                onActivated: { menu.close(); backend.openProjectSettings(backend.projectId, "network") }
            }

            Sep {}

            // ---- THIS CHAT: the routes, the timers, and what applies now ----
            Group { visible: btn.chatShown; title: qsTr("This chat") }
            Row32 {
                objectName: "ovModel"
                icon: "gauge"
                label: qsTr("Model & effort…")
                shortcut: "Ctrl+K"
                visible: !btn.consult // (a consult agent keeps the model it was asked of)
                onActivated: { menu.close(); btn.pickModel() }
            }
            Row32 {
                objectName: "ovProject"
                icon: "settings"
                label: qsTr("Project settings…")
                shortcut: "Ctrl+,"
                visible: !btn.helper
                onActivated: { menu.close(); btn.editProject() }
            }
            Row32 {
                objectName: "ovTimers"
                icon: "alarm-clock"
                label: qsTr("Timers")
                detail: String(backend.timers.length)
                visible: backend.timers.length > 0 && !btn.timersInBar
                onActivated: { menu.close(); timersList.open() }
            }
            Row32 {
                objectName: "ovStop"
                icon: "square"
                label: qsTr("Stop")
                shortcut: "Ctrl+."
                danger: true
                visible: btn.working && !btn.consultEnded
                onActivated: { menu.close(); btn.stopChat() }
            }
            Row32 {
                objectName: "ovMarkDone"
                icon: "check"
                label: qsTr("Mark done")
                visible: btn.canMarkDone
                onActivated: { menu.close(); btn.markChatDone() }
            }
            Row32 {
                objectName: "ovEnd"
                icon: "square"
                label: qsTr("End")
                visible: btn.consult && !btn.consultEnded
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
                passive: true
                visible: btn.machineShown
                tip: {
                    const p = btn.placement
                    const why = qsTr("Started here: %1").arg(p.reason || "")
                    return p.warning ? why + "\n" + p.warning : why
                }
            }
            Row32 {
                objectName: "ovBranch"
                icon: "git-branch"
                label: btn.lean ? qsTr("plans and delegates · base sb/main") : qsTr("base %1").arg(btn.branch)
                passive: true
                visible: btn.branchShown
            }
        }
    }

    // the timers, when their chip has left the bar: the same list TimersChip opens
    TimersList {
        id: timersList
        x: btn.width - width
        y: btn.height + 6
    }
    Connections { target: backend; function onThreadSelected() { menu.close() } }
}