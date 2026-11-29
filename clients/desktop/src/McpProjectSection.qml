import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Project settings → Network & tools → Connected tools: which signed-in servers this
// project's chats may use (a switch each, applied at once), how many of each one's tools
// are allowed, ask or are off, and Choose tools. Attaching a server is the project's
// allowance to reach it: the Network section says so (reach).
SettingsSection {
    id: sec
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

    title: qsTr("Connected tools")
    description: qsTr("Outside services its agents may use, with your sign-in.")
    hint: qsTr("Servers are added and signed in to in Settings → Connections. Here a switch lets this project's chats, helpers and automations use one; Choose tools sets each of its tools to Allow, Ask or Off. Switchboard calls them itself, so the network policy above doesn't apply to them.")
    actions: Row { // switches don't wait for Save
        visible: sec.projectId !== "" && backend.mcpServers.length > 0
        spacing: 5
        Icon { anchors.verticalCenter: parent.verticalCenter; name: "zap"; size: 12; color: Ui.muted }
        Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: qsTr("Applies at once"); color: Ui.muted; font.pixelSize: Ui.fontSmall }
    }

    SettingsCard { // no network: nothing to reach them with
        visible: sec.network === "none"
        tone: Ui.warn
        padding: 12
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Icon { name: "wifi-off"; size: 15; color: Ui.warn }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Turned off: this project has no network access.")
                color: Ui.strong; font.pixelSize: Ui.fontSmall + 1
            }
        }
    }
    SettingsCard { // a new project: there's nothing to attach them to yet
        visible: sec.projectId === ""
        EmptyState {
            Layout.topMargin: 6
            Layout.bottomMargin: 6
            icon: "plug"
            title: qsTr("Available once it's created")
            text: qsTr("Once the project exists, choose here which connected tools its agents may use.")
        }
    }
    SettingsCard {
        visible: sec.projectId !== "" && backend.mcpServers.length === 0
        EmptyState {
            Layout.topMargin: 6
            Layout.bottomMargin: 6
            icon: "plug"
            title: qsTr("No connected tools")
            text: qsTr("None connected yet. Add one in Settings → Connections.")
            actionText: qsTr("Open Settings")
            actionIcon: "settings"
            onAction: sec.openSettings()
        }
    }
    SettingsCard {
        visible: sec.projectId !== "" && backend.mcpServers.length > 0
        padding: 0
        spacing: 0
        opacity: sec.network === "none" ? 0.55 : 1
        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
        Repeater {
            model: sec.projectId !== "" ? backend.mcpServers : []
            delegate: SettingsListRow {
                id: srow
                required property var modelData
                required property int index
                readonly property var att: sec.attachedOf(modelData.id)
                readonly property bool on: !!att && att.enabled
                readonly property var lk: sec.look(modelData)
                divider: index > 0
                title: modelData.name
                subtitle: srow.on && srow.att ? qsTr("%1 allowed · %2 ask · %3 off").arg(srow.att.allowed).arg(srow.att.asked).arg(srow.att.off)
                                              : String(modelData.host || "").split(":")[0]
                leadingWidth: 34
                leading: IconTile { icon: "plug"; tint: srow.on ? Ui.accent : Ui.muted }
                badges: Chip { icon: srow.lk.icon; text: srow.lk.word; tint: srow.lk.tint }
                actionsWidth: 136
                actions: PrimaryButton {
                    visible: srow.on
                    text: qsTr("Choose tools")
                    icon: "list-checks"
                    quiet: true
                    implicitHeight: 28
                    onClicked: toolsDlg.openFor(sec.projectId, srow.modelData.id)
                }
                trailingWidth: 40
                trailing: MiniSwitch {
                    checked: srow.on
                    tip: srow.on ? qsTr("This project's agents may use it") : qsTr("Let this project's agents use it")
                    onToggled: (v) => sec.setOn(srow.modelData, v)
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
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
    }
    ErrorBanner { text: sec.err; onDismissed: sec.err = "" }

    McpTools { id: toolsDlg; parent: Overlay.overlay; onChanged: sec.load() }
}
