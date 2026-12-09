import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The connected tools (remote MCP servers) this chat's agents get, in the chat header: how
// many servers are on for the project (every chat, agent and automation run of a project gets
// the same ones: switchboard-core docs/site/reference/features.md MCP-005, MCP-012, MCP-014),
// warning-tinted when one of them isn't connected, and off when the project has no network
// (MCP-009). A click lists them, each with its state and its tools' policies, and leads to
// the project's settings. Nothing shows when no server is on. Names come from the server
// (users and catalogs): plain text.
//   ConnectedToolsChip {}
Chip {
    id: chip
    objectName: "connectedToolsChip"
    property var servers: []   // GET /projects/{id}/mcp: the ones on for the project
    property string network: "open"
    property string loadedFor: ""
    readonly property bool offline: network === "none"
    readonly property var troubled: servers.filter(s => s.status !== "connected")
    visible: servers.length > 0
    icon: offline ? "unplug" : "plug"
    text: qsTr("Connected tools · %1").arg(servers.length)
    tint: offline ? Ui.muted : troubled.length > 0 ? Ui.warn : Ui.accent
    clickable: true
    tip: list.visible ? "" : offline ? qsTr("Connected tools are off: this project has no network access.")
       : troubled.length > 0 ? troubled.map(s => s.name + ": " + Ui.mcpLook(s).word).join("\n")
       : servers.map(s => s.name).join(", ")
    onClicked: list.visible ? list.close() : list.open()

    // (a reply for a project no longer open is dropped)
    function load() {
        const pid = backend.projectId
        if (pid === "") { servers = []; loadedFor = ""; return }
        backend.request("GET", "/projects/" + pid + "/mcp", null, (e, r) => {
            if (pid !== backend.projectId) return
            if (e || !r) {
                if (chip.loadedFor !== pid) chip.servers = [] // (another project's must not stay)
                return
            }
            chip.loadedFor = pid
            chip.network = r.network || "open"
            chip.servers = (r.servers || []).filter(s => s.enabled)
        })
    }
    Component.onCompleted: load()
    Connections {
        target: backend
        function onProjectChanged() { chip.load() } // (another project, or its settings: the network)
        function onProjectMcpChanged(pid) { if (pid === backend.projectId) chip.load() }
        function onMcpServersChanged() { chip.load() }
        function onThreadSelected() { list.close() }
    }
    onServersChanged: if (servers.length === 0) list.close()

    Popup {
        id: list
        objectName: "connectedToolsList"
        y: chip.height + 6
        x: chip.width - width
        width: 380
        padding: 6
        focus: true // (Esc reaches it at once)
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
            NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
        }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
        background: Rectangle { radius: Math.max(Ui.radius, 8); color: Ui.raised; border.color: Ui.line }
        contentItem: Column {
            spacing: 2
            Text {
                x: 10
                width: parent.width - 20
                topPadding: 4
                bottomPadding: 4
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: chip.offline ? qsTr("Off: this project has no network access, so its agents get none of these.")
                                   : qsTr("Every chat, agent and automation in this project may use these, with your sign-in.")
                color: chip.offline ? Ui.warn : Ui.muted
                font.pixelSize: Ui.fontSmall
            }
            Repeater {
                model: chip.servers
                Rectangle {
                    id: row
                    required property var modelData
                    readonly property var lk: Ui.mcpLook(modelData)
                    objectName: "connectedToolRow"
                    width: list.availableWidth
                    implicitHeight: rl.implicitHeight + 16
                    radius: Math.max(Ui.smallRadius, 5)
                    color: "transparent"
                    RowLayout {
                        id: rl
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 10
                        // the project's own, or one for every project (as in project settings)
                        Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: row.modelData.project_id ? "folder" : "globe"; size: 14; color: Ui.muted }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                objectName: "connectedToolName"
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                text: row.modelData.name || String(row.modelData.host || "")
                                color: Ui.strong
                                font.pixelSize: Ui.fontBody
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                text: String(row.modelData.host || "").split(":")[0] + "  ·  "
                                      + qsTr("%1 allowed · %2 ask · %3 off").arg(row.modelData.allowed || 0).arg(row.modelData.asked || 0).arg(row.modelData.off || 0)
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                            }
                        }
                        Chip {
                            objectName: "connectedToolState"
                            Layout.alignment: Qt.AlignTop
                            icon: row.lk.icon
                            text: row.lk.word
                            tint: row.lk.tint
                        }
                    }
                }
            }
            Rectangle { width: list.availableWidth; height: 1; color: Ui.line }
            Item {
                width: list.availableWidth
                height: 34
                PrimaryButton {
                    objectName: "connectedToolsSettings"
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    implicitHeight: 28
                    quiet: true
                    flat: true
                    text: qsTr("Choose in project settings")
                    trailingIcon: "arrow-right"
                    onClicked: {
                        list.close()
                        backend.openProjectSettings(backend.projectId, "network")
                    }
                }
            }
        }
    }
}
