import QtQuick
import QtQuick.Layouts

// Settings → Connections, in three parts picked at its top: Git hosts (GitHub, GitLab),
// connected tools (remote MCP servers) and repositories (what a project's repository
// address may name). All three stay made, so a setup under way survives a look at another.
ColumnLayout {
    id: pane
    spacing: 24
    property string part: "git" // git | tools | repos
    function loadPolicy() { repoPolicy.load() }

    Segmented {
        Layout.preferredWidth: Math.min(pane.width, 420)
        options: [
            { key: "git", label: qsTr("Git hosts") },
            { key: "tools", label: qsTr("Connected tools") },
            { key: "repos", label: qsTr("Repositories") }
        ]
        current: pane.part
        onPicked: (k) => pane.part = k
    }

    GitConnections { visible: pane.part === "git"; Layout.fillWidth: true }
    McpConnections { visible: pane.part === "tools"; Layout.fillWidth: true }
    RepoPolicy { id: repoPolicy; visible: pane.part === "repos"; Layout.fillWidth: true }
}
