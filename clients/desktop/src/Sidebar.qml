import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Projects, the live tree of chats and helpers, and the way to settings.
Rectangle {
    id: side
    color: Ui.sidebar
    signal newProject()
    signal editProject()
    signal openProviders()
    signal openInbox()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        // Brand + connection
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Rectangle {
                width: 22; height: 22; radius: Math.max(Ui.smallRadius, 5)
                color: Ui.accent
                Text { anchors.centerIn: parent; text: "⇄"; color: Ui.accentText; font.pixelSize: 13; font.bold: true }
            }
            Text { text: "Switchboard"; color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold; Layout.fillWidth: true }
            Rectangle {
                width: 7; height: 7; radius: 3.5
                color: backend.connected ? Ui.ok : Ui.bad
                Behavior on color { ColorAnimation { duration: Ui.normal } }
                HoverHandler { id: connHover }
                ToolTip.visible: connHover.hovered
                ToolTip.text: backend.connected ? qsTr("Connected") : backend.error || qsTr("Connecting…")
            }
        }

        // Project switcher
        Rectangle {
            id: projBtn
            Layout.fillWidth: true
            implicitHeight: 38
            radius: Ui.radius
            color: projHover.hovered || projMenu.visible ? Ui.selection : Ui.surface
            border.color: Ui.line
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 8
                Text {
                    Layout.fillWidth: true
                    text: backend.project.name || qsTr("Choose a project")
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    elide: Text.ElideRight
                }
                Text { text: "⌄"; color: Ui.muted; font.pixelSize: 14 }
            }
            HoverHandler { id: projHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: projMenu.open() }

            Popup {
                id: projMenu
                y: projBtn.height + 4
                width: projBtn.width
                padding: 6
                Material.roundedScale: theme.radius
                enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic } }
                exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
                background: Rectangle { color: Ui.raised; radius: Ui.radius; border.color: Ui.line }
                contentItem: ColumnLayout {
                    spacing: 2
                    Repeater {
                        model: backend.projects
                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: 32
                            radius: Ui.smallRadius
                            color: rowHover.hovered ? Ui.selection : "transparent"
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                x: 10
                                text: modelData.name
                                color: modelData.id === backend.projectId ? Ui.accent : Ui.text
                                font.pixelSize: Ui.fontBody
                            }
                            HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: { backend.selectProject(modelData.id); projMenu.close() } }
                        }
                    }
                    Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line; visible: backend.projects.length > 0 }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 32
                        radius: Ui.smallRadius
                        color: newHover.hovered ? Ui.selection : "transparent"
                        Text { anchors.verticalCenter: parent.verticalCenter; x: 10; text: qsTr("+ New project…"); color: Ui.accent; font.pixelSize: Ui.fontBody }
                        HoverHandler { id: newHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: { projMenu.close(); side.newProject() } }
                    }
                }
            }
        }

        // New chat actions
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: backend.projectId !== ""
            PrimaryButton { Layout.fillWidth: true; text: qsTr("New chat"); quiet: true; onClicked: backend.newChat("chat", "") }
            PrimaryButton { Layout.fillWidth: true; text: qsTr("Orchestrator"); quiet: true; onClicked: backend.newChat("orchestrator", "") }
        }

        Text {
            text: qsTr("CHATS")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            font.letterSpacing: 1.2
            visible: tree.count > 0
            Layout.topMargin: 4
        }

        // Thread tree
        ListView {
            id: tree
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 1
            model: backend.threadModel
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            add: Transition {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.normal }
                NumberAnimation { property: "x"; from: -12; duration: Ui.normal; easing.type: Easing.OutCubic }
            }
            displaced: Transition { NumberAnimation { properties: "y"; duration: Ui.normal; easing.type: Easing.OutCubic } }

            delegate: Item {
                id: row
                required property string threadId
                required property string title
                required property string role
                required property string kind
                required property string status
                required property string modelId
                required property int depth
                required property bool unread
                readonly property bool selected: threadId === backend.threadId
                width: tree.width
                height: 34
                Rectangle {
                    anchors.fill: parent
                    radius: Ui.smallRadius
                    color: row.selected ? Ui.selection : rowHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.55) : "transparent"
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                }
                Rectangle { // selection bar
                    width: 2
                    height: row.selected ? 18 : 0
                    anchors.verticalCenter: parent.verticalCenter
                    color: Ui.accent
                    radius: 1
                    Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                }
                // tree guide for helpers
                Rectangle {
                    visible: row.depth > 0
                    x: 6 + (row.depth - 1) * 16 + 4
                    width: 1
                    anchors.top: parent.top
                    anchors.bottom: parent.verticalCenter
                    color: Ui.line
                }
                Rectangle {
                    visible: row.depth > 0
                    x: 6 + (row.depth - 1) * 16 + 4
                    width: 8; height: 1
                    anchors.verticalCenter: parent.verticalCenter
                    color: Ui.line
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10 + row.depth * 16
                    anchors.rightMargin: 8
                    spacing: 8
                    StatusLamp { status: row.status; unread: row.unread }
                    Text {
                        Layout.fillWidth: true
                        text: row.kind === "sub" ? row.role : row.title
                        color: row.selected ? Ui.strong : Ui.text
                        font.pixelSize: Ui.fontBody
                        font.weight: row.kind === "orchestrator" ? Font.DemiBold : Font.Normal
                        elide: Text.ElideRight
                    }
                    Text {
                        text: (backend.models, backend.modelInfo(row.modelId).name || "")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        elide: Text.ElideLeft
                        Layout.maximumWidth: 90
                        visible: rowHover.hovered || row.selected
                    }
                }
                HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: backend.selectThread(row.threadId) }
            }
        }

        // Footer
        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line }
        RowLayout {
            Layout.fillWidth: true
            spacing: 2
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
            IconButton { glyph: "◎"; tip: qsTr("Model providers"); onClicked: side.openProviders() }
            IconButton { glyph: "⚙"; tip: qsTr("Project settings"); visible: backend.projectId !== ""; onClicked: side.editProject() }
            Item { Layout.fillWidth: true }
            Text { text: "?"; color: Ui.muted; font.pixelSize: Ui.fontSmall; rightPadding: 4 }
        }
    }
}
