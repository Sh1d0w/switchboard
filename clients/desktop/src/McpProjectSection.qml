import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Project settings → Connected tools: which signed-in servers this project's chats may use
// (a switch each, applied at once), how many of each one's tools are allowed, ask or are off,
// and Choose tools. Attaching a server is the project's allowance to reach it: the Network
// section says so (reach).
ColumnLayout {
    id: sec
    spacing: 8
    property string projectId: ""
    property string network: "open"
    property var attached: [] // GET /projects/{id}/mcp servers
    property string err: ""
    signal openSettings()
    // what the Network section lists: "mcp.atlassian.com (Jira)"
    readonly property var reach: attached.filter(s => s.enabled).map(s => ({ host: String(s.host).split(":")[0], name: s.name }))

    function load() {
        if (projectId === "") { attached = []; return }
        backend.request("GET", "/projects/" + projectId + "/mcp", null, (e, r) => { if (!e && r) sec.attached = r.servers || [] })
    }
    onProjectIdChanged: load()
    Component.onCompleted: load()
    Connections {
        target: backend
        function onProjectMcpChanged(pid) { if (pid === sec.projectId) sec.load() }
        function onMcpServersChanged() { sec.load() }
    }
    function attachedOf(id) { return attached.find(s => s.id === id) || null }
    function setOn(server, on) {
        err = ""
        backend.request("PUT", "/projects/" + projectId + "/mcp/" + server.id, { enabled: on }, (e) => { sec.err = e || ""; sec.load() })
    }
    function look(s) {
        if (s.status === "connected") return { tint: Ui.ok, icon: "circle-check", word: qsTr("Connected") }
        if (s.status === "needs_auth") return { tint: Ui.warn, icon: "triangle-alert", word: qsTr("Sign in again") }
        if (s.status === "error") return { tint: Ui.bad, icon: "circle-x", word: qsTr("Can't be reached") }
        return { tint: Ui.muted, icon: "circle-dot", word: qsTr("Not signed in") }
    }

    RowLayout {
        spacing: 8
        Icon { Layout.topMargin: 8; name: "plug"; size: 15; color: Ui.muted }
        FieldLabel { text: qsTr("Connected tools") }
    }
    Text {
        visible: sec.network === "none"
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("Turned off: this project has no network access.")
        color: Ui.warn; font.pixelSize: Ui.fontSmall + 1
    }
    Text {
        visible: sec.projectId === ""
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("Once the project exists, choose here which connected tools its agents may use.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
    }
    RowLayout {
        visible: sec.projectId !== "" && backend.mcpServers.length === 0
        Layout.fillWidth: true
        spacing: 8
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: qsTr("None connected yet. Add one in Settings → Connections.")
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
        }
        PrimaryButton { text: qsTr("Open Settings"); icon: "settings"; quiet: true; onClicked: sec.openSettings() }
    }
    Repeater {
        model: sec.projectId !== "" ? backend.mcpServers : []
        delegate: Rectangle {
            id: srow
            required property var modelData
            readonly property var att: sec.attachedOf(modelData.id)
            readonly property bool on: !!att && att.enabled
            readonly property var lk: sec.look(modelData)
            Layout.fillWidth: true
            implicitHeight: 46
            radius: Math.max(Ui.radius, 10)
            color: on ? Qt.rgba(Ui.surface.r, Ui.surface.g, Ui.surface.b, 0.8) : "transparent"
            border.color: on ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35) : Ui.line
            opacity: sec.network === "none" ? 0.55 : 1
            Behavior on color { ColorAnimation { duration: Ui.normal } }
            Behavior on border.color { ColorAnimation { duration: Ui.normal } }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12; anchors.rightMargin: 10
                spacing: 10
                MiniSwitch {
                    checked: srow.on
                    tip: srow.on ? qsTr("This project's agents may use it") : qsTr("Let this project's agents use it")
                    onToggled: (v) => sec.setOn(srow.modelData, v)
                }
                Text { textFormat: Text.PlainText; text: srow.modelData.name; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; elide: Text.ElideRight; Layout.maximumWidth: 160 }
                Row {
                    spacing: 4
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: srow.lk.icon; size: 12; color: srow.lk.tint }
                    Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: srow.lk.word; color: srow.lk.tint; font.pixelSize: Ui.fontSmall }
                }
                Text {
                    Layout.fillWidth: true
                    visible: srow.on
                    textFormat: Text.PlainText
                    text: srow.att ? qsTr("%1 allowed · %2 ask · %3 off").arg(srow.att.allowed).arg(srow.att.asked).arg(srow.att.off) : ""
                    color: Ui.muted; font.pixelSize: Ui.fontSmall
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignRight
                }
                Item { visible: !srow.on; Layout.fillWidth: true }
                PrimaryButton {
                    visible: srow.on
                    text: qsTr("Choose tools")
                    icon: "list-checks"
                    quiet: true
                    onClicked: toolsDlg.openFor(sec.projectId, srow.modelData.id)
                }
            }
        }
    }
    Text {
        visible: sec.attached.some(s => s.enabled)
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("Every chat, helper and automation in this project acts with these sign-ins. Switches apply at once.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall
    }
    Text { visible: sec.err !== ""; Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: sec.err; color: Ui.bad; font.pixelSize: Ui.fontSmall }

    McpTools { id: toolsDlg; parent: Overlay.overlay; onChanged: sec.load() }
}
