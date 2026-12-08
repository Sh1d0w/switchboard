import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Projects and their agents. Each project collapses; its row shows how many agents are
// working and how many need you. Helpers that finished move to the project's archive,
// which is collapsed by default and searchable.
Rectangle {
    id: side
    color: Ui.sidebar
    signal newProject()
    signal openSettings()
    signal openServer() // the server's version and connection
    signal openBackups()
    signal openInbox()
    signal openAutomations()
    signal openDashboard()
    signal hide() // out of the way, for a wider chat (Ctrl+Shift+B)
    property bool dashboardOpen: false // the Dashboard page shows: its entry stays selected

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
            Rectangle {
                width: 26; height: 26; radius: Math.max(Ui.smallRadius, 7)
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.lighter(Ui.accent, 1.15) }
                    GradientStop { position: 1; color: Ui.accent }
                }
                Icon { anchors.centerIn: parent; name: "arrow-left-right"; size: 16; color: Ui.accentText }
            }
            Text { textFormat: Text.PlainText; text: "Switchboard"; color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold; Layout.fillWidth: true }
            Rectangle {
                width: 8; height: 8; radius: 4
                color: backend.connected ? Ui.ok : Ui.bad
                Behavior on color { ColorAnimation { duration: Ui.normal } }
                HoverHandler { id: connHover }
                ToolTip.visible: connHover.hovered
                ToolTip.text: backend.connected ? qsTr("Connected to Switchboard") : backend.error || qsTr("Connecting…")
            }
            IconButton {
                objectName: "hideSidebar"
                Layout.leftMargin: -4
                icon: "panel-left"
                tip: qsTr("Hide the sidebar (Ctrl+Shift+B)")
                onClicked: side.hide()
            }
        }

        DashboardEntry { Layout.fillWidth: true; on: side.dashboardOpen; onOpen: side.openDashboard() }
        AutomationsEntry { Layout.fillWidth: true; Layout.bottomMargin: 8; onOpen: side.openAutomations() }

        Text {
            textFormat: Text.PlainText
            text: qsTr("Projects")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
            font.weight: Font.Medium
            Layout.leftMargin: 8
            Layout.bottomMargin: 4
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

        // Footer
        Rectangle { // the server and this app are different versions, and something can be done
            visible: ["update", "restart", "app-older"].indexOf(backend.serverUpdate) >= 0
            Layout.fillWidth: true
            Layout.topMargin: 6
            implicitHeight: 30
            radius: Math.max(Ui.smallRadius, 6)
            color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, updHover.hovered ? 0.24 : 0.14)
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            Text {
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
                x: 10; width: parent.width - 20
                elide: Text.ElideRight
                text: backend.serverUpdate === "app-older" ? qsTr("This app is older than the server") : backend.serverUpdate === "restart" ? qsTr("Restart the server to update it") : qsTr("Update the server to this version")
                color: Ui.accent
                font.pixelSize: Ui.fontSmall + 1
                font.weight: Font.DemiBold
            }
            HoverHandler { id: updHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: side.openServer() }
        }
        Rectangle { // backups are on but failing, stale or paused
            id: backupWarn
            readonly property string warning: (backend.backup.warning || "")
            visible: opacity > 0
            opacity: warning !== "" ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Ui.normal } }
            Layout.fillWidth: true
            Layout.topMargin: 6
            implicitHeight: 30
            radius: Math.max(Ui.smallRadius, 6)
            color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, bwHover.hovered ? 0.24 : 0.13)
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            Row {
                anchors.verticalCenter: parent.verticalCenter
                x: 10; width: parent.width - 20
                spacing: 7
                Icon { name: "triangle-alert"; size: 13; color: Ui.warn; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width - 20
                    elide: Text.ElideRight
                    text: backend.backup.settings && backend.backup.settings.paused ? qsTr("Backups are paused") : qsTr("Backups need attention")
                    color: Ui.warn
                    font.pixelSize: Ui.fontSmall + 1
                    font.weight: Font.DemiBold
                }
            }
            HoverHandler { id: bwHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: side.openBackups() }
            ToolTip.visible: bwHover.hovered
            ToolTip.text: warning
            ToolTip.delay: 400
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line; Layout.topMargin: 6 }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 2
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 32
                radius: Math.max(Ui.smallRadius, 6)
                color: npHover.hovered ? Ui.selection : "transparent"
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Icon { id: npIcon; x: 10; anchors.verticalCenter: parent.verticalCenter; name: "plus"; size: 16; color: Ui.text }
                Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; x: npIcon.x + npIcon.width + 8; width: parent.width - x - 4; elide: Text.ElideRight; text: qsTr("New project"); color: Ui.text; font.pixelSize: Ui.fontBody }
                HoverHandler { id: npHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: side.newProject() }
            }
            Rectangle { // what's waiting for the user (questions, approvals), only when there is some
                id: needs
                visible: backend.inbox.length > 0
                implicitWidth: needsText.implicitWidth + 20
                implicitHeight: 24
                radius: 12
                color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, needsHover.hovered ? 0.26 : 0.16)
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Text {
                    id: needsText
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                    text: backend.inbox.length === 1 ? qsTr("1 needs you") : qsTr("%1 need you").arg(backend.inbox.length)
                    color: Ui.warn
                    font.pixelSize: Ui.fontSmall + 1
                    font.weight: Font.DemiBold
                }
                HoverHandler { id: needsHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: side.openInbox() }
                ToolTip.visible: needsHover.hovered
                ToolTip.text: qsTr("Questions and approvals waiting for you (Ctrl+I)")
                ToolTip.delay: 500
            }
            IconButton { icon: "settings"; tip: qsTr("Settings: models and Git (Ctrl+Shift+S)"); onClicked: side.openSettings() }
        }
    }

    // ---- a project (its row is also its main chat) ----
    Component {
        id: projectRow
        Rectangle {
            readonly property var r: parent
            readonly property bool current: r.projectId === backend.projectId
            // (the Dashboard is a page of its own: while it shows, no chat is the selected one)
            readonly property bool onMain: !side.dashboardOpen && current && r.threadId === backend.threadId
            implicitHeight: 40
            radius: Math.max(Ui.smallRadius, 6)
            color: onMain ? Ui.selection : pHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            Rectangle {
                width: 3; radius: 1.5; x: 1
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
                    radius: Math.max(Ui.smallRadius, 6)
                    color: current ? Ui.accentSoft : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.18)
                    Behavior on color { ColorAnimation { duration: Ui.normal } }
                    Text {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        text: (r.title || "?").charAt(0).toUpperCase()
                        color: current ? Ui.accent : Ui.text
                        font.pixelSize: 11; font.weight: Font.Bold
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
                        width: 7; height: 7; radius: 3.5
                        color: Ui.accent
                        Accessible.name: qsTr("Unread")
                    }
                }
                Rectangle { // needs you
                    visible: r.attention > 0
                    implicitWidth: na.implicitWidth + 12; implicitHeight: 18; radius: 9
                    color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.18)
                    Row {
                        id: na
                        anchors.centerIn: parent
                        spacing: 3
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "circle-alert"; size: 12; color: Ui.bad }
                        Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: r.attention; color: Ui.bad; font.pixelSize: Ui.fontSmall - 1; font.bold: true }
                    }
                }
                Rectangle { // working
                    visible: r.working > 0
                    implicitWidth: wk.implicitWidth + 22; implicitHeight: 18; radius: 9
                    color: Ui.accentSoft
                    StatusLamp { x: 6; anchors.verticalCenter: parent.verticalCenter; status: "running" }
                    Text { textFormat: Text.PlainText; id: wk; x: 18; anchors.verticalCenter: parent.verticalCenter; text: r.working; color: Ui.accent; font.pixelSize: Ui.fontSmall - 1; font.bold: true }
                }
                AgentState { visible: r.working === 0 && r.attention === 0; agentState: r.agentState; compact: true }
            }
            HoverHandler { id: pHover; cursorShape: Qt.PointingHandCursor }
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
            readonly property bool selected: !side.dashboardOpen && r.threadId === backend.threadId
            readonly property bool isArchived: r.rowType === "archived"
            readonly property bool busy: r.agentState === "working" || r.agentState === "needs"
            property bool armed: false
            property double armedAt: 0 // (a double click on the trash doesn't delete)
            readonly property bool showActions: aHover.hovered || armed
            implicitHeight: 34
            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 22
                radius: Math.max(Ui.smallRadius, 6)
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
                    Layout.fillWidth: true
                    text: r.title
                    // (muted too: another top-level chat, outside the main chat's team)
                    color: isArchived ? Ui.muted : selected ? Ui.strong : r.kind !== "sub" ? Ui.muted : Ui.text
                    font.pixelSize: Ui.fontSmall + 1
                    font.weight: r.unread ? Font.DemiBold : Font.Normal
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
                AgentState {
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
                radius: 13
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
                        radius: 11
                        color: pillHover.hovered ? Qt.lighter(Ui.bad, 1.08) : Ui.bad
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
                        ToolTip.visible: pillHover.hovered
                        ToolTip.delay: 300
                        ToolTip.text: (r.helpers === 1 ? qsTr("Deletes this chat and its agent") : r.helpers > 1 ? qsTr("Deletes this chat and its %1 agents").arg(r.helpers) : qsTr("Deletes this chat"))
                                      + qsTr(": transcripts, branches, workspaces and the attachments only they used.")
                                      + (r.unsaved ? " " + qsTr("A workspace may hold work that wasn't committed and published.") : "")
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
            ToolTip.visible: aHover.hovered && !row.armed && r.title.length > 28
            ToolTip.text: r.title.replace(/[<>&]/g, "") // titles are plain text
            ToolTip.delay: 600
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
                radius: Math.max(Ui.smallRadius, 6)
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
                        font.pixelSize: Ui.fontSmall + 1
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }
                    Text {
                        id: waitedWord
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: prow.waited < 60000 ? qsTr("waiting") : qsTr("waiting · %1").arg(schedule.ago(prow.r.since, prow.now))
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall - 1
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
                radius: 13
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
                        radius: 11
                        color: dropHover.hovered ? Qt.lighter(Ui.bad, 1.08) : Ui.bad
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
                        ToolTip.visible: dropHover.hovered
                        ToolTip.delay: 300
                        ToolTip.text: qsTr("The coordinator no longer sees it and won't start it.")
                        TapHandler {
                            gesturePolicy: TapHandler.ReleaseWithinBounds
                            onTapped: if (Date.now() - prow.armedAt >= 500) { prow.armed = false; backend.dropPendingSpawn(prow.r.pendingId) }
                        }
                    }
                }
            }
            Timer { id: pdisarm; interval: 3000; onTriggered: prow.armed = false }
            HoverHandler { id: pwHover }
            ToolTip { // how long and why, then the task's first line (wrapped)
                id: pwTip
                objectName: "pendingTip"
                visible: pwHover.hovered && !prow.armed
                delay: 600
                text: qsTr("Waiting for a free slot for %1: the agent limit refused it. The coordinator starts it when an agent finishes, or drops it.")
                          .arg(schedule.duration(prow.waited)) + (prow.r.detail !== "" ? "\n\n" + prow.r.detail : "")
                width: Math.min(implicitWidth, 360)
                contentItem: Text { text: pwTip.text; textFormat: Text.PlainText; font: pwTip.font; wrapMode: Text.Wrap; color: pwTip.Material.foreground }
            }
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
    Popup {
        id: archiveDelete
        property string projectId: ""
        property int count: 0
        readonly property var ages: [0, 7, 30, 90]
        // (the least it can take first: archived more than 90 days ago)
        function ask(pid, n) { projectId = pid; count = n; age.currentIndex = ages.length - 1; confirm.armed = false; open() }
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay
        width: 400
        modal: true
        padding: 20
        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45); Behavior on opacity { NumberAnimation { duration: Ui.normal } } }
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
            NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
        }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
        background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 8); border.color: Ui.line }
        contentItem: ColumnLayout {
            spacing: 12
            RowLayout {
                spacing: 10
                Rectangle {
                    implicitWidth: 30; implicitHeight: 30; radius: 15
                    color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.16)
                    Icon { anchors.centerIn: parent; name: "archive"; size: 16; color: Ui.bad }
                }
                Text { textFormat: Text.PlainText; text: qsTr("Delete archived chats"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold; Layout.fillWidth: true }
            }
            Select {
                id: age
                Layout.fillWidth: true
                model: [qsTr("All archived chats (%1)").arg(archiveDelete.count), qsTr("Archived more than 7 days ago"),
                        qsTr("Archived more than 30 days ago"), qsTr("Archived more than 90 days ago")]
                onCurrentIndexChanged: confirm.armed = false
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("They go with their agents, branches, transcripts, workspaces and the attachments only they used. What was pushed or opened as a pull request stays, and so does project memory. Chats that are working are left alone.")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
            RowLayout {
                Layout.topMargin: 4
                spacing: 8
                Item { Layout.fillWidth: true }
                PrimaryButton { text: qsTr("Cancel"); quiet: true; onClicked: archiveDelete.close() }
                ConfirmButton {
                    id: confirm
                    icon: "trash-2"
                    text: qsTr("Delete")
                    confirmText: qsTr("Click again to delete")
                    onConfirmed: {
                        backend.deleteArchived(archiveDelete.projectId, archiveDelete.ages[age.currentIndex])
                        archiveDelete.close()
                    }
                }
            }
        }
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
                radius: Math.max(Ui.smallRadius, 6)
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
                    font.pixelSize: Ui.fontSmall + 1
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
