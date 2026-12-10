import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// The connected tools (remote MCP servers) this chat's agents get: the chat dock's Tools pill,
// after Skills, styled as its neighbours (ChatDock.qml measures and compacts it with them).
// Every chat, agent and automation run of a project gets the same ones (switchboard-core
// docs/site/reference/features.md MCP-005, MCP-012, MCP-014). It counts the servers on for the
// project; a red alert when one can't be reached, a yellow one when one needs a sign-in or isn't
// checked; unplugged and dimmed when the project has no network (MCP-009); dimmed with none on.
// Its tip and accessible name say it in words. A click lists them, each with its state and its
// tools' policies, and leads to the project's settings. Names come from the server (users and
// catalogs): plain text.
//   ConnectedToolsChip { owner: dock; parts: dock.look("tools", dock.level).parts }
DockChip {
    id: chip
    objectName: "connectedToolsChip"
    property var servers: []   // GET /projects/{id}/mcp: the ones on for the project
    property string network: "open"
    property string loadedFor: "" // the project `servers` belong to
    property int seq: 0           // answers to an older request are dropped
    readonly property bool offline: network === "none"
    readonly property var troubled: servers.filter(s => s.status !== "connected")
    readonly property bool unreachable: servers.some(s => s.status === "error")
    readonly property bool open: list.visible

    // its parts at a dock form (as Memory and Skills: the word only in the widest form)
    function look(level) {
        const n = servers.length
        const parts = [{ icon: offline ? "unplug" : "plug" }]
        if (level < 1) parts.push({ text: qsTr("Tools") })
        if (n > 0) parts.push({ text: String(n), kind: "num" })
        if (!offline && unreachable) parts.push({ icon: "triangle-alert", size: 13, tint: Ui.bad })
        else if (!offline && troubled.length > 0) parts.push({ icon: "triangle-alert", size: 13, tint: Ui.warn })
        return { parts: parts, dim: offline || n === 0 }
    }
    readonly property string says: offline ? qsTr("Connected tools are off: this project has no network access.")
       : servers.length === 0 ? qsTr("Connected tools: none on for this project.")
       : troubled.length > 0 ? qsTr("Connected tools:") + "\n" + troubled.map(s => (s.name || String(s.host || "")) + ": " + Ui.mcpLook(s).word).join("\n")
       : qsTr("Connected tools: %1").arg(servers.map(s => s.name || String(s.host || "")).join(", "))
    tip: open ? "" : says // (the hover tip hides while the list shows)
    Accessible.name: says // (kept while the list shows, for a screen reader)
    active: open
    onClicked: list.visible ? list.close() : list.open()

    // One read per burst of changes (a switch in project settings is heard as project_mcp and
    // mcp_servers at once), and only the newest answer counts: an older one, or one for a
    // project no longer open, is dropped. A failed read keeps what this project showed.
    function load() {
        const pid = backend.projectId
        if (pid !== loadedFor) { servers = []; network = "open"; loadedFor = pid } // (another project's must not stay)
        const s = ++seq
        if (pid === "") return
        backend.request("GET", "/projects/" + pid + "/mcp", null, (e, r) => {
            if (s !== chip.seq || pid !== backend.projectId || e || !r) return
            chip.network = r.network || "open"
            chip.servers = (r.servers || []).filter(x => x.enabled)
        })
    }
    Timer { id: soon; interval: 40; onTriggered: chip.load() }
    Component.onCompleted: load()
    Connections {
        target: backend
        // (another project: at once, so its servers never show under the new one; its settings
        //  changed, e.g. the network: with the burst)
        function onProjectChanged() { if (backend.projectId !== chip.loadedFor) { soon.stop(); chip.load() } else soon.restart() }
        function onProjectMcpChanged(pid) { if (pid === backend.projectId) soon.restart() }
        function onMcpServersChanged() { soon.restart() } // (a server added, removed, signed in or out)
        function onConnectedChanged() { if (backend.connected) soon.restart() } // (what changed while the server was away)
        function onThreadSelected() { list.close() }
    }

    Popup {
        id: list
        objectName: "connectedToolsList"
        y: chip.height + 6
        x: 0
        margins: 8 // (kept inside the window)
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
                    : chip.servers.length === 0 ? qsTr("None are on for this project. Turn some on, or add the project's own, in its settings.")
                    : qsTr("Every chat, agent and automation in this project may use these, with your sign-in.")
                color: chip.offline ? Ui.warn : Ui.muted
                font.pixelSize: Ui.fontSmall
            }
            Repeater {
                model: KeyedModel { key: "id"; rows: chip.servers }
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
            Rectangle { visible: chip.servers.length > 0; width: list.availableWidth; height: 1; color: Ui.line }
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
