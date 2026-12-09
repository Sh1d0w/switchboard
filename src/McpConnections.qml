import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Connections → Connected tools: the MCP servers signed in on the Switchboard
// machine. First the global ones, each with its state, what can be done about it, and its
// switch for every project: on, every project's agents get it (a project can switch it off
// for itself); off, only the projects that switch it on in their own settings do, and the
// others' agents don't carry its tools in their instructions. Then each project's own
// servers, read only and grouped by project: they're added, signed in to and removed in that
// project's settings, where each group links. They're listed here too because every sign-in
// on this machine is yours, wherever it's used. Everything a server says is plain text.
ColumnLayout {
    id: mc
    spacing: 12
    property string err: ""
    property string busyId: ""
    readonly property var servers: backend.mcpServers
    readonly property var globals: servers.filter(s => !s.project_id)
    readonly property var owned: servers.filter(s => !!s.project_id)
    readonly property var everywhere: globals.filter(s => s.global_on)
    // what the servers on everywhere put in every agent's instructions (at most)
    readonly property int listedEverywhere: everywhere.reduce((n, s) => n + (s.listed || 0), 0)
    // the projects with servers of their own, in the order of the project list
    readonly property var owners: {
        const ids = []
        for (const s of owned) if (ids.indexOf(s.project_id) < 0) ids.push(s.project_id)
        const order = (backend.projects || []).map(p => p.id)
        return ids.sort((a, b) => order.indexOf(a) - order.indexOf(b))
    }
    function projectName(id) {
        const p = (backend.projects || []).find(x => x.id === id)
        return p ? p.name : id
    }

    // what a row says about its state: tint, icon, words
    function look(s) {
        if (s.status === "connected") return { tint: Ui.ok, icon: "circle-check", word: qsTr("Connected") }
        if (s.status === "needs_auth") return { tint: Ui.warn, icon: "triangle-alert", word: s.auth === "header" ? qsTr("Key refused") : qsTr("Sign in again") }
        if (s.status === "error") return { tint: Ui.bad, icon: "circle-x", word: qsTr("Can't be reached") }
        return { tint: Ui.muted, icon: "circle-dot", word: s.auth === "oauth" ? qsTr("Not signed in") : qsTr("Not checked") }
    }
    // who uses it: "used by 3 projects", "off in 1", "not used by a project yet"
    function usage(s) {
        const n = (s.projects || []).length, off = (s.off_in || []).length
        const parts = [n ? qsTr("used by %n projects", "", n) : qsTr("not used by a project yet")]
        if (s.global_on && off) parts.push(qsTr("switched off in %n projects", "", off))
        return parts.join(", ")
    }
    function detail(s) {
        if (s.status === "connected") {
            const parts = [s.auth === "oauth" ? qsTr("Signed in") : s.auth === "header" ? qsTr("With a key") : qsTr("No sign-in")]
            parts.push(qsTr("%n tools", "", s.tool_count))
            parts.push(usage(s))
            if (s.status_detail) parts.push(s.status_detail)
            return parts.join(" · ")
        }
        return s.status_detail || (s.auth === "oauth" ? qsTr("Sign in to let agents use it.") : "")
    }
    function refreshTools(s) {
        busyId = s.id
        err = ""
        backend.request("POST", "/mcp/servers/" + s.id + "/refresh-tools", null, (e, r) => {
            mc.busyId = ""
            if (e) { mc.err = e; return }
            backend.loadMcpServers()
        })
    }
    function setEverywhere(s, on) {
        err = ""
        backend.request("PATCH", "/mcp/servers/" + s.id, { global_on: on }, (e) => { mc.err = e || ""; backend.loadMcpServers() })
    }
    function remove(s) { backend.request("DELETE", "/mcp/servers/" + s.id, null, (e) => { mc.err = e || ""; backend.loadMcpServers() }) }
    function disconnectServer(s) { backend.request("POST", "/mcp/servers/" + s.id + "/disconnect", null, (e) => { mc.err = e || ""; backend.loadMcpServers() }) }

    Component.onCompleted: backend.loadMcpServers()

    // ---- header ----
    SettingsSection {
        title: qsTr("Connected tools")
        description: qsTr("Outside services agents can use, such as Jira. Sign-ins stay on the Switchboard machine; agents never see them.")
        hint: qsTr("Anyone who can reach this server can use them. A server on everywhere reaches every project; one that's off reaches only the projects that switch it on. Each project picks which of its tools its agents may use, and can add servers of its own in its settings.")
        actions: PrimaryButton { visible: mc.globals.length > 0; text: qsTr("Add a tool server"); icon: "plus"; quiet: true; onClicked: connectDlg.openNew() }
    }

    // what the servers on everywhere cost every agent's instructions
    RowLayout {
        visible: mc.globals.length > 0
        Layout.fillWidth: true
        spacing: 8
        Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "brain"; size: 14; color: Ui.muted }
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: mc.everywhere.length === 0
                  ? qsTr("None is on everywhere: only projects that switch one on carry its tools in their agents' instructions.")
                  : qsTr("On everywhere: %1. Every project's agents carry up to %2 tool names from them in their instructions; switch off what most projects don't need, and switch it on in those that do.")
                        .arg(mc.everywhere.map(s => s.name).join(", ")).arg(mc.listedEverywhere)
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
        }
    }

    // ---- the global servers ----
    Rectangle {
        Layout.fillWidth: true
        visible: mc.globals.length > 0
        implicitHeight: list.implicitHeight
        radius: Math.max(Ui.radius, 10)
        color: Ui.surface
        border.color: Ui.line
        ColumnLayout {
            id: list
            width: parent.width
            spacing: 0
            Repeater {
                model: mc.globals
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property var lk: mc.look(modelData)
                    property bool replacing: false // a new key for a key server
                    Layout.fillWidth: true
                    implicitHeight: rowCol.implicitHeight + 22
                    color: "transparent"
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    // rows arrive gently
                    opacity: 0
                    Component.onCompleted: fadeIn.start()
                    NumberAnimation { id: fadeIn; target: row; property: "opacity"; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
                    Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: Ui.line }
                    RowLayout {
                        id: rowCol
                        x: 14; y: 11
                        width: parent.width - 28
                        spacing: 12
                        Rectangle {
                            Layout.alignment: Qt.AlignTop
                            implicitWidth: 32; implicitHeight: 32; radius: 9
                            color: Qt.rgba(row.lk.tint.r, row.lk.tint.g, row.lk.tint.b, 0.14)
                            Behavior on color { ColorAnimation { duration: Ui.normal } }
                            Icon { anchors.centerIn: parent; name: row.modelData.status === "connected" ? "plug" : "unplug"; size: 16; color: row.lk.tint }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                Text { textFormat: Text.PlainText; text: row.modelData.name; color: Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold; elide: Text.ElideRight; Layout.maximumWidth: 200 }
                                Text { textFormat: Text.PlainText; text: row.modelData.host; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; elide: Text.ElideMiddle; Layout.fillWidth: true }
                                Row {
                                    spacing: 5
                                    Icon { anchors.verticalCenter: parent.verticalCenter; name: row.lk.icon; size: 13; color: row.lk.tint }
                                    Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: row.lk.word; color: row.lk.tint; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold }
                                }
                                // its switch for every project
                                Rectangle { implicitWidth: 1; implicitHeight: 18; color: Ui.line }
                                Row {
                                    spacing: 7
                                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "globe"; size: 13; color: row.modelData.global_on ? Ui.accent : Ui.muted }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        textFormat: Text.PlainText
                                        text: qsTr("Everywhere")
                                        color: row.modelData.global_on ? Ui.strong : Ui.muted
                                        font.pixelSize: Ui.fontSmall + 1
                                    }
                                    MiniSwitch {
                                        anchors.verticalCenter: parent.verticalCenter
                                        checked: !!row.modelData.global_on
                                        tip: row.modelData.global_on ? qsTr("On for every project; a project can switch it off for itself")
                                                                     : qsTr("Only the projects that switch it on get it. Switch on for every project")
                                        onToggled: (v) => mc.setEverywhere(row.modelData, v)
                                    }
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText // the server's own words
                                    text: mc.detail(row.modelData)
                                    color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                                    elide: Text.ElideRight
                                }
                                Spinner { visible: mc.busyId === row.modelData.id; size: 14 }
                                IconButton {
                                    visible: row.modelData.status === "connected" || row.modelData.status === "error"
                                    icon: "refresh-cw"
                                    tip: row.modelData.status === "error" ? qsTr("Retry") : qsTr("Read its tools again")
                                    onClicked: mc.refreshTools(row.modelData)
                                }
                                PrimaryButton {
                                    visible: row.modelData.auth === "header" && row.modelData.status !== "connected" && !row.replacing
                                    text: qsTr("Replace key")
                                    icon: "key-round"
                                    onClicked: row.replacing = true
                                }
                                PrimaryButton {
                                    visible: row.modelData.auth === "oauth" && row.modelData.status !== "connected"
                                    text: row.modelData.status === "needs_auth" ? qsTr("Sign in again") : qsTr("Sign in")
                                    icon: "log-in"
                                    onClicked: connectDlg.openSignIn(row.modelData)
                                }
                                ConfirmButton {
                                    visible: row.modelData.status === "connected" && row.modelData.auth !== "none"
                                    text: row.modelData.auth === "header" ? qsTr("Forget key") : qsTr("Disconnect")
                                    confirmText: qsTr("Click again to disconnect")
                                    onConfirmed: mc.disconnectServer(row.modelData)
                                }
                                ConfirmButton {
                                    visible: row.modelData.status !== "connected" || row.modelData.auth === "none"
                                    text: qsTr("Remove")
                                    confirmText: qsTr("Click again to remove")
                                    onConfirmed: mc.remove(row.modelData)
                                }
                            }
                            RowLayout { // the new key (write-only: the old one is never shown)
                                visible: row.replacing
                                Layout.fillWidth: true
                                spacing: 8
                                Field {
                                    id: newKey
                                    Layout.fillWidth: true
                                    echoMode: TextInput.Password
                                    placeholderText: row.modelData.scheme === "basic" ? qsTr("user:token") : qsTr("The new key or token")
                                    onAccepted: if (text !== "") saveKey.clicked()
                                }
                                PrimaryButton {
                                    id: saveKey
                                    text: qsTr("Save")
                                    enabled: newKey.text !== "" && mc.busyId !== row.modelData.id
                                    busy: mc.busyId === row.modelData.id
                                    onClicked: {
                                        mc.busyId = row.modelData.id
                                        mc.err = ""
                                        backend.request("PATCH", "/mcp/servers/" + row.modelData.id,
                                                        { header: { name: row.modelData.header || "Authorization", scheme: row.modelData.scheme || "bearer", value: newKey.text } }, (e, r) => {
                                            mc.busyId = ""
                                            if (e) { mc.err = e; return }
                                            newKey.text = ""
                                            row.replacing = false
                                            backend.loadMcpServers()
                                        })
                                    }
                                }
                                PrimaryButton { text: qsTr("Cancel"); quiet: true; flat: true; onClicked: { newKey.text = ""; row.replacing = false } }
                            }
                        }
                    }
                }
            }
        }
    }
    SettingsCard {
        visible: mc.globals.length === 0
        padding: 28
        EmptyState {
            icon: "plug"
            title: mc.owned.length ? qsTr("No tools for every project yet") : qsTr("No tools connected yet")
            text: qsTr("Add Google, Jira, Linear, GitHub or any MCP server on the public internet, for every project or only those that switch it on. A tool only one project uses is added in that project's settings.")
            actionText: qsTr("Add a tool server")
            actionIcon: "plus"
            onAction: connectDlg.openNew()
        }
    }
    ErrorBanner { text: mc.err; onDismissed: mc.err = "" }

    // ---- each project's own (managed in that project's settings) ----
    SettingsSection {
        visible: mc.owned.length > 0
        Layout.topMargin: 12
        title: qsTr("Projects' own tools")
        description: qsTr("Added in a project's settings: only that project's agents can use them. Sign in, choose tools and remove them there.")
        Repeater {
            model: mc.owners
            delegate: SettingsCard {
                id: group
                required property string modelData
                readonly property var mine: mc.owned.filter(s => s.project_id === modelData)
                padding: 0
                spacing: 0
                SettingsListRow {
                    title: mc.projectName(group.modelData)
                    subtitle: qsTr("%n servers of its own", "", group.mine.length)
                    leadingWidth: 30
                    leading: IconTile { icon: "folder-git-2"; size: 30; tint: Ui.accent }
                    actionsWidth: 160
                    actions: PrimaryButton {
                        text: qsTr("Open its settings")
                        trailingIcon: "arrow-right"
                        quiet: true
                        flat: true
                        implicitHeight: 28
                        onClicked: backend.openProjectSettings(group.modelData, "network")
                    }
                }
                Repeater {
                    model: group.mine
                    delegate: SettingsListRow {
                        id: orow
                        required property var modelData
                        readonly property var lk: mc.look(modelData)
                        divider: true
                        title: modelData.name
                        subtitle: String(modelData.host || "").split(":")[0] + (modelData.status === "connected" ? " · " + qsTr("%n tools", "", modelData.tool_count) : "")
                        leadingWidth: 30
                        leading: Item { implicitWidth: 30; implicitHeight: 16; Icon { anchors.centerIn: parent; name: orow.modelData.status === "connected" ? "plug" : "unplug"; size: 15; color: orow.lk.tint } }
                        badges: Chip { icon: orow.lk.icon; text: orow.lk.word; tint: orow.lk.tint }
                    }
                }
            }
        }
    }

    McpConnect { id: connectDlg; parent: Overlay.overlay }
}
