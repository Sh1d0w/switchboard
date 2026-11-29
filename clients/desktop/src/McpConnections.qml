import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Connections → Connected tools: the MCP servers signed in on the Switchboard
// machine, each with its state and what can be done about it. Everything a server says
// (its name, errors) is shown as plain text.
ColumnLayout {
    id: mc
    spacing: 12
    property string err: ""
    property string busyId: ""
    readonly property var servers: backend.mcpServers

    // what a row says about its state: tint, icon, words
    function look(s) {
        if (s.status === "connected") return { tint: Ui.ok, icon: "circle-check", word: qsTr("Connected") }
        if (s.status === "needs_auth") return { tint: Ui.warn, icon: "triangle-alert", word: s.auth === "header" ? qsTr("Key refused") : qsTr("Sign in again") }
        if (s.status === "error") return { tint: Ui.bad, icon: "circle-x", word: qsTr("Can't be reached") }
        return { tint: Ui.muted, icon: "circle-dot", word: s.auth === "oauth" ? qsTr("Not signed in") : qsTr("Not checked") }
    }
    function detail(s) {
        if (s.status === "connected") {
            const parts = [s.auth === "oauth" ? qsTr("Signed in") : s.auth === "header" ? qsTr("With a key") : qsTr("No sign-in")]
            parts.push(qsTr("%n tools", "", s.tool_count))
            parts.push(s.projects.length ? qsTr("used by %n projects", "", s.projects.length) : qsTr("not used by a project yet"))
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
            const n = (r.added || []).length + (r.removed || []).length + (r.changed || []).length
            mc.err = ""
            backend.loadMcpServers()
            if (n === 0) return
        })
    }
    function remove(s) { backend.request("DELETE", "/mcp/servers/" + s.id, null, (e) => { mc.err = e || ""; backend.loadMcpServers() }) }
    function disconnectServer(s) { backend.request("POST", "/mcp/servers/" + s.id + "/disconnect", null, (e) => { mc.err = e || ""; backend.loadMcpServers() }) }

    Component.onCompleted: backend.loadMcpServers()

    // ---- header ----
    Rectangle { Layout.fillWidth: true; Layout.topMargin: 10; height: 1; color: Ui.line }
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Rectangle {
            implicitWidth: 40; implicitHeight: 40; radius: 11
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.darker(Ui.accent, 1.25) }
                GradientStop { position: 1; color: Ui.accent }
            }
            Icon { anchors.centerIn: parent; name: "plug"; size: 20; color: Ui.accentText }
        }
        Column {
            Layout.fillWidth: true
            spacing: 2
            Text { textFormat: Text.PlainText; text: qsTr("Connected tools"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
            Text {
                textFormat: Text.PlainText
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("Outside services agents can use, such as Jira. Sign-ins stay on the Switchboard machine; agents never see them. Anyone who can reach this server can use them.")
                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
            }
        }
    }

    // ---- the servers ----
    Rectangle {
        Layout.fillWidth: true
        visible: mc.servers.length > 0
        implicitHeight: list.implicitHeight
        radius: Math.max(Ui.radius, 10)
        color: "transparent"
        border.color: Ui.line
        clip: true
        ColumnLayout {
            id: list
            width: parent.width
            spacing: 0
            Repeater {
                model: mc.servers
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property var lk: mc.look(modelData)
                    property bool replacing: false // a new key for a key server
                    Layout.fillWidth: true
                    implicitHeight: rowCol.implicitHeight + 22
                    color: rh.hovered ? Qt.rgba(Ui.surface.r, Ui.surface.g, Ui.surface.b, 0.7) : "transparent"
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    // rows arrive gently
                    opacity: 0
                    Component.onCompleted: fadeIn.start()
                    NumberAnimation { id: fadeIn; target: row; property: "opacity"; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
                    Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: Ui.line }
                    HoverHandler { id: rh }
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
    Text {
        visible: mc.servers.length === 0
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("None yet. Add Jira, Linear, GitHub or any MCP server on the public internet; then pick, per project, which tools its agents may use.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
    }
    RowLayout {
        spacing: 8
        PrimaryButton { text: qsTr("Add a tool server"); icon: "plus"; quiet: true; onClicked: connectDlg.openNew() }
    }
    Text { visible: mc.err !== ""; Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: mc.err; color: Ui.bad; font.pixelSize: Ui.fontSmall }

    McpConnect { id: connectDlg; parent: Overlay.overlay }
}
