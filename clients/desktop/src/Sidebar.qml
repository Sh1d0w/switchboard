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
    signal openInbox()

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
                Text { anchors.centerIn: parent; text: "⇄"; color: Ui.accentText; font.pixelSize: 14; font.bold: true }
            }
            Text { text: "Switchboard"; color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold; Layout.fillWidth: true }
            Rectangle {
                width: 8; height: 8; radius: 4
                color: backend.connected ? Ui.ok : Ui.bad
                Behavior on color { ColorAnimation { duration: Ui.normal } }
                HoverHandler { id: connHover }
                ToolTip.visible: connHover.hovered
                ToolTip.text: backend.connected ? qsTr("Connected to Switchboard") : backend.error || qsTr("Connecting…")
            }
        }

        Text {
            text: qsTr("PROJECTS")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall - 1
            font.letterSpacing: 1.4
            font.weight: Font.DemiBold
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
            displaced: Transition { NumberAnimation { properties: "y"; duration: Ui.normal; easing.type: Easing.OutCubic } }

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
                width: list.width
                sourceComponent: ({ project: projectRow, agent: agentRow, archived: agentRow, archive: archiveRow, search: searchRow })[rowType]
            }
        }

        // Footer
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
                Text { anchors.verticalCenter: parent.verticalCenter; x: 10; text: qsTr("＋  New project"); color: Ui.text; font.pixelSize: Ui.fontBody }
                HoverHandler { id: npHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: side.newProject() }
            }
            IconButton {
                glyph: "✉"; tip: qsTr("Inbox (Ctrl+I)"); onClicked: side.openInbox()
                Rectangle {
                    visible: backend.inbox.length > 0
                    anchors.right: parent.right; anchors.top: parent.top
                    anchors.rightMargin: 2; anchors.topMargin: 2
                    width: 14; height: 14; radius: 7
                    color: Ui.bad
                    Text { anchors.centerIn: parent; text: backend.inbox.length; color: "white"; font.pixelSize: 9; font.bold: true }
                }
            }
            IconButton { glyph: "⚙"; tip: qsTr("Settings: models and Git (Ctrl+Shift+S)"); onClicked: side.openSettings() }
        }
    }

    // ---- a project (its row is also its main chat) ----
    Component {
        id: projectRow
        Rectangle {
            readonly property var r: parent
            readonly property bool current: r.projectId === backend.projectId
            readonly property bool onMain: current && r.threadId === backend.threadId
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
                    Text {
                        anchors.centerIn: parent
                        text: "›"
                        color: chevHover.hovered ? Ui.strong : Ui.muted
                        font.pixelSize: 16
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
                        anchors.centerIn: parent
                        text: (r.title || "?").charAt(0).toUpperCase()
                        color: current ? Ui.accent : Ui.text
                        font.pixelSize: 11; font.weight: Font.Bold
                    }
                }
                Text {
                    Layout.fillWidth: true
                    text: r.title
                    textFormat: Text.PlainText
                    color: current ? Ui.strong : Ui.text
                    font.pixelSize: Ui.fontBody
                    font.weight: current || r.unread ? Font.DemiBold : Font.Normal
                    elide: Text.ElideRight
                }
                Rectangle { // needs you
                    visible: r.attention > 0
                    implicitWidth: na.implicitWidth + 12; implicitHeight: 18; radius: 9
                    color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.18)
                    Text { id: na; anchors.centerIn: parent; text: "◆ " + r.attention; color: Ui.bad; font.pixelSize: Ui.fontSmall - 1; font.bold: true }
                }
                Rectangle { // working
                    visible: r.working > 0
                    implicitWidth: wk.implicitWidth + 22; implicitHeight: 18; radius: 9
                    color: Ui.accentSoft
                    StatusLamp { x: 6; anchors.verticalCenter: parent.verticalCenter; status: "running" }
                    Text { id: wk; x: 18; anchors.verticalCenter: parent.verticalCenter; text: r.working; color: Ui.accent; font.pixelSize: Ui.fontSmall - 1; font.bold: true }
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
    Component {
        id: agentRow
        Item {
            readonly property var r: parent
            readonly property bool selected: r.threadId === backend.threadId
            readonly property bool isArchived: r.rowType === "archived"
            implicitHeight: 34
            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 22
                radius: Math.max(Ui.smallRadius, 6)
                color: selected ? Ui.selection : aHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                Behavior on color { ColorAnimation { duration: Ui.fast } }
            }
            Rectangle { x: 24; width: 1; height: parent.height; color: Ui.line }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 22 + 12 + Math.max(0, r.depth - 1) * 14
                anchors.rightMargin: 8
                spacing: 8
                AgentState { agentState: r.agentState; compact: true }
                Text {
                    Layout.fillWidth: true
                    text: r.title
                    color: isArchived ? Ui.muted : selected ? Ui.strong : Ui.text
                    font.pixelSize: Ui.fontSmall + 1
                    font.weight: r.unread ? Font.DemiBold : Font.Normal
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
                AgentState { visible: !aHover.hovered || r.agentState === "working" || r.agentState === "needs"; wordOnly: true; agentState: r.agentState; opacity: isArchived ? 0.7 : 1 }
                IconButton {
                    visible: aHover.hovered && r.agentState !== "working" && r.agentState !== "needs"
                    implicitWidth: 22; implicitHeight: 22
                    glyph: isArchived ? "↺" : "⌄"
                    tip: isArchived ? qsTr("Restore from archive") : qsTr("Archive")
                    onClicked: backend.archiveThread(r.threadId, !isArchived)
                }
            }
            HoverHandler { id: aHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: backend.selectThread(r.threadId) }
            ToolTip.visible: aHover.hovered && r.title.length > 28
            ToolTip.text: r.title.replace(/[<>&]/g, "") // titles are plain text
            ToolTip.delay: 600
        }
    }

    // ---- "Archived · N" (collapsed by default) ----
    Component {
        id: archiveRow
        Item {
            readonly property var r: parent
            implicitHeight: 30
            Row {
                x: 34
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Text {
                    text: "›"
                    color: Ui.muted
                    font.pixelSize: 13
                    rotation: r.expanded ? 90 : 0
                    Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                }
                Text { text: qsTr("Archived · %1").arg(r.count); color: arHover.hovered ? Ui.text : Ui.muted; font.pixelSize: Ui.fontSmall }
            }
            HoverHandler { id: arHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: backend.toggleArchive(r.projectId) }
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
                Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: "⌕"; color: Ui.muted; font.pixelSize: 13 }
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
