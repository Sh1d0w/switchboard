import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Projects. Each project is one chat with its agent; while it works, the helpers it starts
// appear underneath, each with its own chat.
Rectangle {
    id: side
    color: Ui.sidebar
    signal newProject()
    signal openSettings()
    signal openInbox()

    readonly property bool projectBusy: {
        const rows = backend.threads
        for (let i = 0; i < rows.length; i++)
            if (rows[i].status === "running" || rows[i].status === "starting") return true
        return false
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        anchors.topMargin: 16
        spacing: 4

        // Brand + connection
        RowLayout {
            Layout.fillWidth: true
            Layout.bottomMargin: 14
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
            id: projects
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: backend.projects
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: Column {
                id: proj
                required property var modelData
                readonly property bool current: modelData.id === backend.projectId
                readonly property bool onMain: current && backend.thread.kind === "orchestrator"
                width: projects.width
                spacing: 1

                Rectangle {
                    width: parent.width
                    height: 40
                    radius: Math.max(Ui.smallRadius, 6)
                    color: proj.onMain ? Ui.selection : rowHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    Rectangle {
                        width: 3; radius: 1.5
                        height: proj.onMain ? 20 : 0
                        anchors.verticalCenter: parent.verticalCenter
                        x: 1
                        color: Ui.accent
                        Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 10
                        spacing: 10
                        Rectangle { // project monogram
                            implicitWidth: 22; implicitHeight: 22
                            radius: Math.max(Ui.smallRadius, 6)
                            color: proj.current ? Ui.accentSoft : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.18)
                            Behavior on color { ColorAnimation { duration: Ui.normal } }
                            Text {
                                anchors.centerIn: parent
                                text: (proj.modelData.name || "?").charAt(0).toUpperCase()
                                color: proj.current ? Ui.accent : Ui.text
                                font.pixelSize: 11; font.weight: Font.Bold
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            text: proj.modelData.name
                            color: proj.current ? Ui.strong : Ui.text
                            font.pixelSize: Ui.fontBody
                            font.weight: proj.current ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }
                        StatusLamp { visible: proj.current; status: side.projectBusy ? "running" : "idle" }
                    }
                    HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: proj.current ? backend.openMain() : backend.selectProject(proj.modelData.id) }
                }

                // Helpers of the open project, nested under it.
                Repeater {
                    model: proj.current ? backend.threadModel : null
                    delegate: Item {
                        id: helper
                        required property string threadId
                        required property string role
                        required property string status
                        required property int depth
                        required property bool unread
                        readonly property bool selected: threadId === backend.threadId
                        width: proj.width
                        height: depth > 0 ? 32 : 0
                        visible: depth > 0
                        opacity: 0
                        Component.onCompleted: opacity = 1
                        Behavior on opacity { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
                        Rectangle {
                            anchors.fill: parent
                            anchors.leftMargin: 20
                            radius: Math.max(Ui.smallRadius, 6)
                            color: helper.selected ? Ui.selection : hHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                            Behavior on color { ColorAnimation { duration: Ui.fast } }
                        }
                        Rectangle { x: 23; width: 1; height: parent.height; color: Ui.line }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 20 + 12 + (helper.depth - 1) * 14
                            anchors.rightMargin: 10
                            spacing: 8
                            StatusLamp { status: helper.status; unread: helper.unread }
                            Text {
                                Layout.fillWidth: true
                                text: helper.role
                                color: helper.selected ? Ui.strong : Ui.text
                                font.pixelSize: Ui.fontSmall + 1
                                elide: Text.ElideRight
                            }
                            Text {
                                text: ({ running: qsTr("working"), starting: qsTr("starting"), done: qsTr("done"), stopped: qsTr("stopped"), error: qsTr("error") })[helper.status] || ""
                                color: helper.status === "done" ? Ui.ok : helper.status === "error" ? Ui.bad : Ui.muted
                                font.pixelSize: Ui.fontSmall - 1
                            }
                        }
                        HoverHandler { id: hHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: backend.selectThread(helper.threadId) }
                    }
                }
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
}
