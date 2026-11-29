import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Project settings → Network & tools → Connected tools, in three groups: the servers on
// everywhere (a switch each turns one off for this project), this project's own (added,
// signed in to and removed here; no other project sees them), and the global servers that
// are off everywhere (a switch turns one on for this project only). Each server that's on
// has Choose tools (Allow, Ask or Off per tool), and the top line says what they cost its
// agents' instructions. Switches apply at once. A server on for the project is its allowance
// to reach it: the Network section says so (reach).
SettingsSection {
    id: sec
    property string projectId: ""
    property string network: "open"
    property var servers: [] // GET /projects/{id}/mcp: every global server and this project's own
    property var context: ({ servers: 0, tools: 0, chars: 0 })
    property string err: ""
    signal openSettings()
    readonly property var everywhere: servers.filter(s => !s.project_id && s.global_on)
    readonly property var own: servers.filter(s => !!s.project_id)
    readonly property var offEverywhere: servers.filter(s => !s.project_id && !s.global_on)
    // what the Network section lists: "mcp.atlassian.com (Jira)"
    readonly property var reach: servers.filter(s => s.enabled).map(s => ({ host: String(s.host).split(":")[0], name: s.name }))

    function load() {
        if (projectId === "") { servers = []; context = ({ servers: 0, tools: 0, chars: 0 }); return }
        backend.request("GET", "/projects/" + projectId + "/mcp", null, (e, r) => {
            if (e || !r) return
            sec.servers = r.servers || []
            sec.context = r.context || ({ servers: 0, tools: 0, chars: 0 })
        })
    }
    onProjectIdChanged: load()
    Component.onCompleted: load()
    Connections {
        target: backend
        function onProjectMcpChanged(pid) { if (pid === sec.projectId) sec.load() }
        function onMcpServersChanged() { sec.load() }
    }
    function setOn(server, on) {
        err = ""
        backend.request("PUT", "/projects/" + projectId + "/mcp/" + server.id, { enabled: on }, (e) => { sec.err = e || ""; sec.load() })
    }
    property string busyId: ""
    function refreshTools(server) {
        err = ""
        busyId = server.id
        backend.request("POST", "/mcp/servers/" + server.id + "/refresh-tools", null, (e) => { sec.busyId = ""; sec.err = e || ""; sec.load(); backend.loadMcpServers() })
    }
    // a new key for a project's own key server (write-only: the old one is never shown)
    function replaceKey(server, value, done) {
        err = ""
        busyId = server.id
        backend.request("PATCH", "/mcp/servers/" + server.id, { header: { name: server.header || "Authorization", scheme: server.scheme || "bearer", value: value } }, (e) => {
            sec.busyId = ""
            if (e) { sec.err = e; return }
            done()
            sec.load()
            backend.loadMcpServers()
        })
    }
    function remove(server) {
        err = ""
        backend.request("DELETE", "/mcp/servers/" + server.id, null, (e) => { sec.err = e || ""; sec.load(); backend.loadMcpServers() })
    }
    function look(s) {
        if (s.status === "connected") return { tint: Ui.ok, icon: "circle-check", word: qsTr("Connected") }
        if (s.status === "needs_auth") return { tint: Ui.warn, icon: "triangle-alert", word: s.auth === "header" ? qsTr("Key refused") : qsTr("Sign in again") }
        if (s.status === "error") return { tint: Ui.bad, icon: "circle-x", word: qsTr("Can't be reached") }
        return { tint: Ui.muted, icon: "circle-dot", word: s.auth === "oauth" ? qsTr("Not signed in") : qsTr("Not checked") }
    }
    function subtitle(s) {
        if (s.enabled) return qsTr("%1 allowed · %2 ask · %3 off").arg(s.allowed).arg(s.asked).arg(s.off)
        if (s.project_id || s.global_on) return qsTr("Switched off for this project")
        // off everywhere: an "off" this project chose stays off if it's switched on everywhere
        if (s.choice === "off") return qsTr("Switched off here, even if on everywhere")
        return String(s.host || "").split(":")[0]
    }

    title: qsTr("Connected tools")
    description: qsTr("Outside services its agents may use, with your sign-in.")
    hint: qsTr("Servers for every project are added in Settings → Connections; servers only this project uses are added here. Choose tools sets each tool to Allow, Ask or Off for this project. Switchboard calls them itself, so the network policy above doesn't apply to them.")
    actions: AtOnce { visible: sec.projectId !== "" } // (switches don't wait for Save)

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
    SettingsCard { // a new project: there's nothing to switch on yet
        visible: sec.projectId === ""
        EmptyState {
            Layout.topMargin: 6
            Layout.bottomMargin: 6
            icon: "plug"
            title: qsTr("Available once it's created")
            text: qsTr("Once the project exists, choose here which connected tools its agents may use, and add its own.")
        }
    }

    // what they cost its agents' instructions
    RowLayout {
        visible: sec.projectId !== "" && sec.network !== "none"
        Layout.fillWidth: true
        spacing: 8
        Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "brain"; size: 14; color: sec.context.servers > 0 ? Ui.accent : Ui.muted }
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: sec.context.servers > 0
                  ? qsTr("%n tools in agents' instructions", "", sec.context.tools) + " " + qsTr("from %n servers", "", sec.context.servers)
                    + " · " + qsTr("about %1 tokens. Switch off what this project doesn't need.").arg(Math.max(1, Math.round(sec.context.chars / 4)))
                  : qsTr("No connected tools are on for this project: nothing is added to its agents' instructions.")
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
        }
    }

    // one server: its state, its switch here, and what can be done about it
    Component {
        id: serverRow
        SettingsListRow {
            id: srow
            required property var modelData
            required property int index
            readonly property bool own: !!modelData.project_id
            readonly property bool on: !!modelData.enabled
            readonly property var lk: sec.look(modelData)
            readonly property bool signIn: own && modelData.auth === "oauth" && modelData.status !== "connected"
            readonly property bool keyRefused: own && modelData.auth === "header" && modelData.status !== "connected"
            property bool replacing: false
            divider: true
            title: modelData.name
            subtitle: sec.subtitle(modelData)
            leadingWidth: 34
            leading: IconTile { icon: srow.own ? "folder-git-2" : "globe"; tint: srow.on ? Ui.accent : Ui.muted }
            badges: Chip { icon: srow.lk.icon; text: srow.lk.word; tint: srow.lk.tint }
            actionsWidth: 260
            actions: [
                Spinner { visible: sec.busyId === srow.modelData.id; size: 14 },
                IconButton { // (a project's own server is kept up here; global ones in Settings)
                    visible: srow.own && (srow.modelData.status === "connected" || srow.modelData.status === "error")
                    icon: "refresh-cw"
                    tip: srow.modelData.status === "error" ? qsTr("Retry") : qsTr("Read its tools again")
                    onClicked: sec.refreshTools(srow.modelData)
                },
                PrimaryButton {
                    visible: srow.keyRefused && !srow.replacing
                    text: qsTr("Replace key")
                    icon: "key-round"
                    implicitHeight: 28
                    onClicked: srow.replacing = true
                },
                PrimaryButton {
                    visible: srow.signIn
                    text: srow.modelData.status === "needs_auth" ? qsTr("Sign in again") : qsTr("Sign in")
                    icon: "log-in"
                    implicitHeight: 28
                    onClicked: connectDlg.openSignIn(srow.modelData)
                },
                PrimaryButton {
                    visible: srow.on && !srow.signIn && !srow.keyRefused
                    text: qsTr("Choose tools")
                    icon: "list-checks"
                    quiet: true
                    implicitHeight: 28
                    onClicked: toolsDlg.openFor(sec.projectId, srow.modelData.id)
                },
                ConfirmButton {
                    visible: srow.own
                    text: qsTr("Remove")
                    confirmText: qsTr("Click again")
                    implicitHeight: 28
                    onConfirmed: sec.remove(srow.modelData)
                }
            ]
            trailingWidth: 40
            trailing: MiniSwitch {
                checked: srow.on
                tip: srow.on ? qsTr("This project's agents may use it") : qsTr("Let this project's agents use it")
                onToggled: (v) => sec.setOn(srow.modelData, v)
            }
            RowLayout { // the new key, under the row
                visible: srow.replacing
                Layout.fillWidth: true
                spacing: 8
                Field {
                    id: newKey
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    placeholderText: srow.modelData.scheme === "basic" ? qsTr("user:token") : qsTr("The new key or token")
                    onAccepted: if (text !== "") saveKey.clicked()
                }
                PrimaryButton {
                    id: saveKey
                    text: qsTr("Save")
                    enabled: newKey.text !== "" && sec.busyId !== srow.modelData.id
                    onClicked: sec.replaceKey(srow.modelData, newKey.text, () => { newKey.text = ""; srow.replacing = false })
                }
                PrimaryButton { text: qsTr("Cancel"); quiet: true; flat: true; onClicked: { newKey.text = ""; srow.replacing = false } }
            }
        }
    }

    // ---- on everywhere ----
    SettingsCard {
        visible: sec.projectId !== "" && sec.everywhere.length > 0
        padding: 0
        spacing: 0
        opacity: sec.network === "none" ? 0.55 : 1
        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
        SettingsListRow {
            header: true
            title: qsTr("Everywhere")
            subtitle: qsTr("On for every project in Settings. Switch one off and this project's agents don't get it.")
            leadingWidth: 34
            leading: Item { implicitWidth: 34; implicitHeight: 16; Icon { anchors.centerIn: parent; name: "globe"; size: 15; color: Ui.muted } }
        }
        Repeater { model: sec.projectId !== "" ? sec.everywhere : []; delegate: serverRow }
    }

    // ---- this project's own ----
    SettingsCard {
        visible: sec.projectId !== ""
        padding: 0
        spacing: 0
        opacity: sec.network === "none" ? 0.55 : 1
        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
        SettingsListRow {
            header: true
            title: qsTr("This project's own")
            subtitle: qsTr("Only this project's agents see these; they go with the project.")
            leadingWidth: 34
            leading: Item { implicitWidth: 34; implicitHeight: 16; Icon { anchors.centerIn: parent; name: "folder-git-2"; size: 15; color: Ui.muted } }
            actionsWidth: sec.own.length > 0 ? 190 : 0
            actions: PrimaryButton {
                visible: sec.own.length > 0
                text: qsTr("Add a tool server")
                icon: "plus"
                quiet: true
                implicitHeight: 28
                onClicked: connectDlg.openNew(sec.projectId)
            }
        }
        Repeater { model: sec.projectId !== "" ? sec.own : []; delegate: serverRow }
        Rectangle { visible: sec.own.length === 0; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
        EmptyState {
            visible: sec.own.length === 0
            Layout.topMargin: 18
            Layout.bottomMargin: 18
            icon: "plug"
            title: qsTr("No tool servers of its own")
            text: qsTr("Add one that only this project uses: a client's Jira, this app's Sentry.")
            actionText: qsTr("Add a tool server for this project")
            actionIcon: "plus"
            onAction: connectDlg.openNew(sec.projectId)
        }
    }

    // ---- off everywhere: on here only if this project switches one on ----
    SettingsCard {
        visible: sec.projectId !== "" && sec.offEverywhere.length > 0
        padding: 0
        spacing: 0
        opacity: sec.network === "none" ? 0.55 : 1
        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
        SettingsListRow {
            header: true
            title: qsTr("Off everywhere")
            subtitle: qsTr("Switched off in Settings. Switch one on for this project only.")
            leadingWidth: 34
            leading: Item { implicitWidth: 34; implicitHeight: 16; Icon { anchors.centerIn: parent; name: "power"; size: 15; color: Ui.muted } }
        }
        Repeater { model: sec.projectId !== "" ? sec.offEverywhere : []; delegate: serverRow }
    }

    // servers for every project live in Settings
    RowLayout {
        visible: sec.projectId !== "" && sec.everywhere.length + sec.offEverywhere.length === 0
        Layout.fillWidth: true
        spacing: 6
        Icon { name: "globe"; size: 13; color: Ui.muted }
        Text {
            textFormat: Text.PlainText
            text: qsTr("Tools for every project are added in Settings → Connections.")
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
        }
        PrimaryButton { text: qsTr("Open Settings"); trailingIcon: "arrow-right"; quiet: true; flat: true; implicitHeight: 26; onClicked: sec.openSettings() }
        Item { Layout.fillWidth: true }
    }
    Text {
        visible: sec.servers.some(s => s.enabled)
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("Every chat, helper and automation in this project acts with these sign-ins. Switches apply at once.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
    }
    ErrorBanner { text: sec.err; onDismissed: sec.err = "" }

    McpTools { id: toolsDlg; parent: Overlay.overlay; onChanged: sec.load() }
    McpConnect { id: connectDlg; parent: Overlay.overlay; onClosed: sec.load() }
}
