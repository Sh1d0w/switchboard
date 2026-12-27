import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Switchboard

// The projects; the arrow on one opens its agents. A project's row shows how many of them are
// working and how many need you. Helpers that finished move to the project's archive,
// which is collapsed by default and searchable. What's wrong with the server or a machine is a
// line above Settings, only while it lasts.
Rectangle {
    id: side
    color: Ui.sidebarGlass
    signal newProject()
    signal openSettings()
    signal openServer() // the server's version and connection
    signal openBackups()
    signal openMachines()
    signal openAutomations()
    signal openDashboard()
    signal openOperator()
    signal hide() // out of the way, for a wider chat
    property string view: "chat" // what shows beside it (Main's view): a page's entry stays selected

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        anchors.topMargin: 16
        spacing: 4

        // Brand + connection
        RowLayout {
            Layout.fillWidth: true
            Layout.bottomMargin: 12
            Layout.leftMargin: 4
            spacing: 10
            AppIcon { size: 26 }
            Text { textFormat: Text.PlainText; text: "Switchboard"; color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold; Layout.fillWidth: true }
            IconButton {
                objectName: "hideSidebar"
                Layout.leftMargin: -4
                icon: "panel-left"
                tip: qsTr("Hide the sidebar")
                onClicked: side.hide()
            }
        }

        DashboardEntry { Layout.fillWidth: true; on: side.view === "dashboard"; onOpen: side.openDashboard() }
        OperatorEntry { Layout.fillWidth: true; visible: backend.operatorSupported; on: side.view === "operator"; onOpen: side.openOperator() }
        AutomationsEntry { Layout.fillWidth: true; Layout.bottomMargin: 8; onOpen: side.openAutomations() }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.bottomMargin: 4
            Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: qsTr("Projects"); color: Ui.muted; font.pixelSize: Ui.fontBody; font.weight: Font.Medium }
            IconButton { objectName: "newProject"; icon: "plus"; tip: qsTr("New project"); onClicked: side.newProject() }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: backend.threadModel
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            add: Transition {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
            }
            remove: Transition {
                NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast }
            }
            // A row moved while it still fades in (add) loses its fade: Qt stops that transition
            // where it was, leaving the row faded or invisible. Moving finishes the fade too.
            displaced: Transition {
                NumberAnimation { properties: "y"; duration: Ui.normal; easing.type: Easing.OutCubic }
                NumberAnimation { property: "opacity"; to: 1; duration: Ui.normal }
            }

            delegate: Loader {
                id: rowLoader
                required property string rowType
                required property string projectId
                required property string threadId
                required property string title
                required property string agentState
                required property int depth
                required property bool unread
                required property int attention
                required property int count
                required property int working
                required property bool expanded
                required property int helpers
                required property bool unsaved
                required property string kind
                required property string pendingId
                required property string detail
                required property double since
                width: list.width
                sourceComponent: ({ project: projectRow, agent: agentRow, archived: agentRow, archive: archiveRow, search: searchRow, pending: pendingRow })[rowType]
            }
        }

        // ---- what's wrong or due ----
        SidebarLine {
            objectName: "lineConnection"
            Layout.fillWidth: true
            shown: !backend.connected
            icon: "unplug"
            tint: Ui.bad
            text: qsTr("Not connected, trying again")
            tip: backend.error
            onClicked: side.openServer()
        }
        Repeater {
            model: KeyedModel { key: "id"; rows: backend.connected ? side.machineLines : [] }
            delegate: SidebarLine {
                required property var modelData
                objectName: "lineMachine"
                Layout.fillWidth: true
                shown: true
                icon: "server"
                tint: modelData.bad ? Ui.bad : Ui.warn
                text: modelData.text
                tip: modelData.tip || ""
                onClicked: side.openMachines()
            }
        }
        SidebarLine {
            objectName: "lineBackup"
            Layout.fillWidth: true
            shown: tip !== ""
            icon: "triangle-alert"
            text: backend.backup.settings && backend.backup.settings.paused ? qsTr("Backups are paused") : qsTr("Backups need attention")
            tip: backend.backup.warning || ""
            onClicked: side.openBackups()
        }
        SidebarLine {
            objectName: "lineUpdate"
            Layout.fillWidth: true
            shown: backend.serverUpdate === "update"
            icon: "download"
            tint: Ui.accentInk
            text: qsTr("Update the server to %1").arg(swbctl.version)
            onClicked: side.openServer()
        }
        Rectangle {
            id: settingsRow
            objectName: "settingsEntry"
            Layout.fillWidth: true
            implicitHeight: 36
            radius: Ui.rowCorner
            color: setHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            Icon { id: setIcon; anchors.left: parent.left; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter; name: "settings"; size: 16; color: setHover.hovered ? Ui.strong : Ui.text }
            Text { anchors.left: setIcon.right; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: qsTr("Settings"); color: Ui.text; font.pixelSize: Ui.fontBody }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Settings")
            Accessible.onPressAction: side.openSettings()
            HoverHandler { id: setHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: side.openSettings() }
            Tip.shown: setHover.hovered
            Tip.keys: "Ctrl+,"
        }
    }

    // ---- machines in trouble: offline, low on disk or full as the server lists them; overloaded
    // is this app's reading, twice in a row, once a minute
    property var loads: ({}) // machine id -> how many readings in a row were too high
    readonly property var machineLines: backend.machines.map(m => {
        const name = m.id === "local" ? qsTr("The server") : m.name || m.id
        if (!m.online) return { id: m.id, bad: true, text: qsTr("%1 is offline").arg(name), tip: m.last_seen ? qsTr("Last seen %1 ago").arg(schedule.ago(m.last_seen, Date.now())) : "" }
        if (m.disk && m.disk.low) return { id: m.id, text: qsTr("%1 is low on disk").arg(name), tip: qsTr("%1 free; new chats start on other machines").arg(Ui.fileSize(m.disk.free || 0)) }
        if ((loads[m.id] || 0) >= 2) return { id: m.id, text: qsTr("%1 is overloaded").arg(name), tip: qsTr("Its processor or memory is over 90% used") }
        if (m.capacity > 0 && m.running >= m.capacity) return { id: m.id, text: qsTr("%1 is full").arg(name), tip: qsTr("%1 of %2 chats; new ones prefer other machines").arg(m.running).arg(m.capacity) }
        return null
    }).filter(x => x)
    function tooMuch(u) { return !!u && ((u.cpu && u.cpu.percent >= 90) || (u.memory && u.memory.total > 0 && u.memory.used / u.memory.total >= 0.9)) }
    function readLoads() {
        backend.loadMachines()
        backend.machines.filter(m => m.online).forEach(m => backend.request("GET", "/machines/" + encodeURIComponent(m.id) + "/usage", null, (e, u) => {
            if (e) return
            const next = Object.assign({}, side.loads)
            next[m.id] = side.tooMuch(u) ? (next[m.id] || 0) + 1 : 0
            side.loads = next
        }))
    }
    Timer { interval: 60000; repeat: true; running: backend.connected && backend.ownerSurface && side.Window.visibility !== Window.Minimized; onTriggered: side.readLoads() }

    // ---- a project (its row is also its main chat) ----
    Component {
        id: projectRow
        Rectangle {
            readonly property var r: parent
            readonly property bool current: r.projectId === backend.projectId
            // (a page of its own, such as the Dashboard: while it shows, no chat is the selected one)
            readonly property bool onMain: side.view === "chat" && current && r.threadId === backend.threadId
            implicitHeight: 40
            radius: Ui.rowCorner
            color: onMain ? Ui.selection : pHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            Rectangle {
                width: 3; radius: width / 2; x: 1
                height: onMain ? 20 : 0
                anchors.verticalCenter: parent.verticalCenter
                color: Ui.accent
                Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 4
                anchors.rightMargin: 10
                spacing: 6
                Item { // chevron: collapse / expand
                    implicitWidth: 20; implicitHeight: 28
                    Icon {
                        anchors.centerIn: parent
                        name: "chevron-right"
                        size: 16
                        color: chevHover.hovered ? Ui.strong : Ui.muted
                        rotation: r.expanded ? 90 : 0
                        Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                    }
                    HoverHandler { id: chevHover; cursorShape: Qt.PointingHandCursor }
                    // takes the tap, so the row's own handler doesn't also open the project
                    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: backend.toggleProject(r.projectId) }
                }
                Rectangle { // monogram
                    implicitWidth: 22; implicitHeight: 22
                    radius: Ui.thumbCorner
                    color: current ? Ui.accentSoft : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.18)
                    Behavior on color { ColorAnimation { duration: Ui.normal } }
                    Text {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        text: (r.title || "?").charAt(0).toUpperCase()
                        color: current ? Ui.accentInk : Ui.text
                        font.pixelSize: Ui.fontSmall; font.weight: Font.Bold
                    }
                }
                Item { // the name, and an unread one's dot just after it
                    Layout.fillWidth: true
                    implicitHeight: pName.implicitHeight
                    Text {
                        id: pName
                        objectName: "projectName"
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width - (pDot.visible ? pDot.width + 6 : 0))
                        text: r.title
                        textFormat: Text.PlainText
                        // every project's name alike, at full strength: the open one stands out
                        // by its row and its monogram, an unread one by its dot
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    Rectangle { // unread: its main chat has news
                        id: pDot
                        objectName: "unreadDot"
                        visible: !!r.unread
                        x: pName.width + 6
                        anchors.verticalCenter: parent.verticalCenter
                        width: 7; height: 7; radius: height / 2
                        color: Ui.accent
                        Accessible.name: qsTr("Unread")
                    }
                }
                Rectangle { // needs you
                    visible: r.attention > 0
                    implicitWidth: na.implicitWidth + 12; implicitHeight: 18; radius: height / 2
                    color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.18)
                    Row {
                        id: na
                        anchors.centerIn: parent
                        spacing: 3
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "circle-alert"; size: 12; color: Ui.bad }
                        Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: r.attention; color: Ui.bad; font.pixelSize: Ui.fontSmall; font.bold: true }
                    }
                }
                Rectangle { // working
                    visible: r.working > 0
                    implicitWidth: wk.implicitWidth + 22; implicitHeight: 18; radius: height / 2
                    color: Ui.accentSoft
                    StatusLamp { x: 6; anchors.verticalCenter: parent.verticalCenter; status: "running" }
                    Text { textFormat: Text.PlainText; id: wk; x: 18; anchors.verticalCenter: parent.verticalCenter; text: r.working; color: Ui.accentInk; font.pixelSize: Ui.fontSmall; font.bold: true }
                }
                AgentState { visible: r.working === 0 && r.attention === 0 && !["idle", "stopped", "done"].includes(r.agentState); agentState: r.agentState; compact: true }
            }
            HoverHandler { id: pHover; cursorShape: Qt.PointingHandCursor }
            Tip.shown: pHover.hovered && pName.truncated
            Tip.text: r.title
            TapHandler {
                onTapped: {
                    if (current) backend.openMain()
                    else backend.selectProject(r.projectId)
                }
            }
        }
    }

    // ---- an agent (active or archived) ----
    // Its actions show over the row's right end on hover, so nothing moves. Delete asks once
    // more in place: the first click arms it (the row tints, the trash becomes a pill saying
    // what goes with it), a second click within a few seconds deletes.
    Component {
        id: agentRow
        Item {
            id: row
            readonly property var r: parent
            readonly property bool selected: side.view === "chat" && r.threadId === backend.threadId
            readonly property bool isArchived: r.rowType === "archived"
            readonly property bool busy: r.agentState === "working" || r.agentState === "needs"
            property bool armed: false
            property double armedAt: 0 // (a double click on the trash doesn't delete)
            readonly property bool showActions: aHover.hovered || armed
            implicitHeight: 34
            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 22
                radius: Ui.rowCorner
                color: row.armed ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.14)
                     : selected ? Ui.selection : aHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                Behavior on color { ColorAnimation { duration: Ui.fast } }
            }
            Rectangle { x: 24; width: 1; height: parent.height; color: Ui.line }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 22 + 12 + Math.max(0, r.depth - 1) * 14
                anchors.rightMargin: 8
                spacing: 8
                AgentState { agentState: r.agentState; compact: true }
                Icon { // a consult agent (@model in its parent's chat)
                    visible: (r.consult || "") !== ""
                    name: "messages-square"
                    size: 13
                    color: Ui.muted
                }
                Icon { // a chat an automation started
                    visible: (backend.threads, backend.threadAutomation(r.threadId)) !== ""
                    name: "calendar-clock"
                    size: 13
                    color: Ui.muted
                }
                Text {
                    id: titleText
                    Layout.fillWidth: true
                    text: r.title
                    // (muted too: another top-level chat, outside the main chat's team)
                    color: isArchived ? Ui.muted : selected ? Ui.strong : r.kind !== "sub" ? Ui.muted : Ui.text
                    font.pixelSize: Ui.fontBody
                    font.weight: r.unread ? Font.DemiBold : Font.Normal
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
                AgentState {
                    visible: r.agentState !== "idle" // (the quiet state needs no word)
                    wordOnly: true
                    agentState: r.agentState
                    opacity: row.showActions ? 0 : isArchived ? 0.7 : 1
                    Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                }
            }
            Rectangle { // the actions, floating over the row's end
                anchors.right: parent.right
                anchors.rightMargin: 5
                anchors.verticalCenter: parent.verticalCenter
                width: actionRow.implicitWidth + 6
                height: 26
                radius: height / 2
                color: Ui.raised
                border.color: row.armed ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.45) : Ui.line
                opacity: row.showActions ? 1 : 0
                visible: opacity > 0
                scale: row.showActions ? 1 : 0.92
                Behavior on opacity { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
                Behavior on scale { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
                Behavior on width { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                Row {
                    id: actionRow
                    anchors.centerIn: parent
                    spacing: 0
                    IconButton {
                        visible: !row.busy && !row.armed && !(isArchived && r.consult === "ended") // (an ended consult stays a read-only record)
                        implicitWidth: 24; implicitHeight: 22
                        icon: isArchived ? "archive-restore" : "archive"
                        iconSize: 14
                        tint: Ui.muted
                        tip: isArchived ? qsTr("Restore from archive") : qsTr("Archive")
                        onClicked: backend.archiveThread(r.threadId, !isArchived)
                    }
                    IconButton {
                        visible: !row.armed && r.kind !== "orchestrator" // (a coordinator goes with its project)
                        implicitWidth: 24; implicitHeight: 22
                        icon: "trash-2"
                        iconSize: 14
                        tint: Ui.muted
                        hoverTint: Ui.bad
                        tip: qsTr("Delete chat")
                        onClicked: { row.armed = true; row.armedAt = Date.now(); disarm.restart() }
                    }
                    Rectangle { // armed: says what goes; a second click deletes
                        visible: row.armed
                        height: 22
                        width: pill.implicitWidth + 18
                        radius: height / 2
                        color: pillHover.hovered ? Ui.stepped(Ui.bad, Ui.bg, 1.08) : Ui.bad
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                        Row {
                            id: pill
                            anchors.centerIn: parent
                            spacing: 5
                            Icon { anchors.verticalCenter: parent.verticalCenter; name: "trash-2"; size: 12; color: Ui.bg }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, row.width - 90)
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: r.unsaved ? (r.helpers === 1 ? qsTr("Delete both, unsaved work too?") : r.helpers > 1 ? qsTr("Delete all %1, unsaved work too?").arg(r.helpers + 1) : qsTr("Delete, unsaved work too?"))
                                                : (r.helpers === 1 ? qsTr("Delete with 1 agent?") : r.helpers > 1 ? qsTr("Delete with %1 agents?").arg(r.helpers) : qsTr("Delete?"))
                                color: Ui.bg
                                font.pixelSize: Ui.fontSmall
                                font.weight: Font.DemiBold
                            }
                        }
                        HoverHandler { id: pillHover; cursorShape: Qt.PointingHandCursor }
                        Tip.shown: pillHover.hovered
                        Tip.text: qsTr("Deletes its transcript, branch and files")
                        TapHandler {
                            gesturePolicy: TapHandler.ReleaseWithinBounds
                            onTapped: if (Date.now() - row.armedAt >= 500) { row.armed = false; backend.deleteThread(r.threadId) }
                        }
                    }
                }
            }
            Timer { id: disarm; interval: 3000; onTriggered: row.armed = false }
            HoverHandler { id: aHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: backend.selectThread(r.threadId) }
            Tip.shown: aHover.hovered && !row.armed && titleText.truncated
            Tip.text: r.title
        }
    }

    // ---- a spawn the agent limit refused, still pending (not an agent yet) ----
    // Muted, after the project's agents: a dashed circle where an agent's state sits, the role,
    // how long it has waited, and its task's first line below. Hover tells the rest. Drop
    // asks once more in place, like an agent's delete: the first click arms it, a second
    // click within a few seconds drops it (the coordinator no longer sees it).
    Component {
        id: pendingRow
        Item {
            id: prow
            objectName: "pendingRow"
            readonly property var r: parent
            property bool armed: false
            property double armedAt: 0 // (a double click doesn't drop)
            property double now: Date.now()
            readonly property bool showActions: pwHover.hovered || armed
            readonly property double waited: Math.max(0, now - r.since)
            readonly property int indent: 22 + 12 + Math.max(0, r.depth - 1) * 14 // (as an agent's row)
            implicitHeight: 46
            Timer { interval: 30000; repeat: true; running: true; onTriggered: prow.now = Date.now() }
            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 22
                radius: Ui.rowCorner
                color: prow.armed ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.14)
                     : pwHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                Behavior on color { ColorAnimation { duration: Ui.fast } }
            }
            Rectangle { x: 24; width: 1; height: parent.height; color: Ui.line }
            Item { // where an agent's state sits
                x: prow.indent
                y: 6
                width: 14; height: 20
                Icon { anchors.centerIn: parent; name: "circle-dashed"; size: 13; color: Ui.muted }
            }
            Column {
                x: prow.indent + 14 + 8
                y: 6
                width: parent.width - x - 8
                spacing: 1
                Item {
                    width: parent.width
                    height: 20
                    Text {
                        objectName: "pendingRole"
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - waitedWord.implicitWidth - 8
                        text: prow.r.title
                        color: Ui.muted
                        font.pixelSize: Ui.fontBody
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }
                    Text {
                        id: waitedWord
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: prow.waited < 60000 ? qsTr("waiting") : qsTr("waiting · %1").arg(schedule.ago(prow.r.since, prow.now))
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        textFormat: Text.PlainText
                        opacity: prow.showActions ? 0 : 1
                        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                    }
                }
                Text {
                    objectName: "pendingTask"
                    width: parent.width
                    text: prow.r.detail
                    color: Ui.muted
                    opacity: 0.75
                    font.pixelSize: Ui.fontSmall
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
            }
            Rectangle { // the drop action, floating over the row's end (as on an agent's row)
                anchors.right: parent.right
                anchors.rightMargin: 5
                y: 4
                width: dropRow.implicitWidth + 6
                height: 26
                radius: height / 2
                color: Ui.raised
                border.color: prow.armed ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.45) : Ui.line
                opacity: prow.showActions ? 1 : 0
                visible: opacity > 0
                scale: prow.showActions ? 1 : 0.92
                Behavior on opacity { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
                Behavior on scale { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
                Behavior on width { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                Row {
                    id: dropRow
                    anchors.centerIn: parent
                    IconButton {
                        objectName: "dropPending"
                        visible: !prow.armed
                        implicitWidth: 24; implicitHeight: 22
                        icon: "x"
                        iconSize: 14
                        tint: Ui.muted
                        hoverTint: Ui.bad
                        tip: qsTr("Drop: don't start this agent")
                        onClicked: { prow.armed = true; prow.armedAt = Date.now(); pdisarm.restart() }
                    }
                    Rectangle { // armed: a second click drops
                        objectName: "dropPendingConfirm"
                        visible: prow.armed
                        height: 22
                        width: dropPill.implicitWidth + 18
                        radius: height / 2
                        color: dropHover.hovered ? Ui.stepped(Ui.bad, Ui.bg, 1.08) : Ui.bad
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                        Row {
                            id: dropPill
                            anchors.centerIn: parent
                            spacing: 5
                            Icon { anchors.verticalCenter: parent.verticalCenter; name: "x"; size: 12; color: Ui.bg }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: qsTr("Drop?")
                                color: Ui.bg
                                font.pixelSize: Ui.fontSmall
                                font.weight: Font.DemiBold
                            }
                        }
                        HoverHandler { id: dropHover; cursorShape: Qt.PointingHandCursor }
                        Tip.shown: dropHover.hovered
                        Tip.text: qsTr("The coordinator won't start it")
                        TapHandler {
                            gesturePolicy: TapHandler.ReleaseWithinBounds
                            onTapped: if (Date.now() - prow.armedAt >= 500) { prow.armed = false; backend.dropPendingSpawn(prow.r.pendingId) }
                        }
                    }
                }
            }
            Timer { id: pdisarm; interval: 3000; onTriggered: prow.armed = false }
            HoverHandler { id: pwHover }
            Tip.shown: pwHover.hovered && !prow.armed
            Tip.text: qsTr("Can start when another agent finishes")
        }
    }

    // ---- "Archived · N" (collapsed by default), with "Delete archived…" on hover ----
    Component {
        id: archiveRow
        Item {
            readonly property var r: parent
            implicitHeight: 30
            Row {
                x: 34
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "chevron-right"
                    size: 14
                    color: arHover.hovered ? Ui.text : Ui.muted
                    rotation: r.expanded ? 90 : 0
                    Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                }
                Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Archived · %1").arg(r.count); color: arHover.hovered ? Ui.text : Ui.muted; font.pixelSize: Ui.fontSmall }
            }
            HoverHandler { id: arHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: backend.toggleArchive(r.projectId) }
            IconButton {
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                implicitWidth: 24; implicitHeight: 22
                icon: "trash-2"
                iconSize: 14
                tint: Ui.muted
                hoverTint: Ui.bad
                tip: qsTr("Delete archived chats…")
                opacity: arHover.hovered ? 1 : 0
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                onClicked: archiveDelete.ask(r.projectId, r.count)
            }
        }
    }

    // ---- "Delete archived…": all of a project's archive, or what's been there a while ----
    ModalFrame {
        id: archiveDelete
        objectName: "archiveDelete"
        size: "small"
        title: qsTr("Delete archived chats")
        initialFocus: keepArchived
        property string projectId: ""
        property int count: 0
        readonly property var ages: [0, 7, 30, 90]
        // (the least it can take first: archived more than 90 days ago)
        function ask(pid, n) { projectId = pid; count = n; age.currentIndex = ages.length - 1; open() }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 6
            FieldLabel { topPadding: 0; text: qsTr("Which ones") }
            Select {
                id: age
                Layout.fillWidth: true
                Accessible.name: qsTr("Which ones")
                model: [qsTr("All archived chats (%1)").arg(archiveDelete.count), qsTr("Archived more than 7 days ago"),
                        qsTr("Archived more than 30 days ago"), qsTr("Archived more than 90 days ago")]
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.topMargin: 4
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: qsTr("Their agents, branches, transcripts, workspaces and the attachments only they used go too. Pull requests, pushed branches and project memory stay. Chats that are working, or hold work that's nowhere else, stay.")
            color: Ui.muted
            font.pixelSize: Ui.fontBody
        }
        footer: [
            PrimaryButton { id: keepArchived; objectName: "archiveKeep"; text: qsTr("Cancel"); quiet: true; onClicked: archiveDelete.close() },
            PrimaryButton {
                objectName: "archiveDeleteGo"
                text: qsTr("Delete chats")
                tone: Ui.bad
                onClicked: {
                    backend.deleteArchived(archiveDelete.projectId, archiveDelete.ages[age.currentIndex])
                    archiveDelete.close()
                }
            }
        ]
    }

    // ---- search inside the archive ----
    Component {
        id: searchRow
        Item {
            readonly property var r: parent
            implicitHeight: 36
            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 32
                anchors.rightMargin: 6
                anchors.topMargin: 3
                anchors.bottomMargin: 3
                radius: Ui.rowCorner
                color: Ui.surface
                border.color: q.activeFocus ? Ui.accent : Ui.line
                Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                Icon { x: 9; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 14; color: q.activeFocus ? Ui.text : Ui.muted }
                TextInput {
                    id: q
                    anchors.fill: parent
                    anchors.leftMargin: 28
                    anchors.rightMargin: 8
                    verticalAlignment: TextInput.AlignVCenter
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    selectByMouse: true
                    clip: true
                    text: r.title
                    onTextEdited: backend.setArchiveQuery(r.projectId, text)
                    Text {
                        textFormat: Text.PlainText
                        visible: q.text === ""
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Search archived")
                        color: Ui.muted
                        font: q.font
                    }
                }
            }
        }
    }
}
