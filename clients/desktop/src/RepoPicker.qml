import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Pick a repository from a connected GitHub/GitLab account, or enter any git URL.
Popup {
    id: picker
    signal picked(string name, string url, string conn)
    anchors.centerIn: Overlay.overlay
    width: 560
    height: 520
    modal: true
    padding: 0
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.4) }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 12); border.color: Ui.line }

    property string source: ""   // connection id, or "" for a plain URL
    property var repos: []
    property bool loading: false
    property string err: ""
    property int seq: 0 // only the newest request may update the list

    function pickDefault() {
        const ready = backend.connections.filter(c => c.ready)
        source = ready.length ? ready[0].id : ""
        load()
    }
    onOpened: { search.text = ""; pickDefault(); backend.loadConnections() }
    Connections {
        target: backend
        function onConnectionsChanged() { if (picker.opened && picker.source === "") picker.pickDefault() }
    }
    function load() {
        const my = ++seq
        repos = []
        err = ""
        loading = source !== ""
        if (!source) return
        backend.request("GET", "/connections/" + source + "/repos?q=" + encodeURIComponent(search.text.trim()), null, (e, r) => {
            if (my !== picker.seq) return
            loading = false
            err = e || ""
            repos = r || []
        })
    }
    Timer { id: debounce; interval: 300; onTriggered: picker.load() }

    contentItem: ColumnLayout {
        spacing: 10
        Text { textFormat: Text.PlainText; Layout.margins: 18; Layout.bottomMargin: 0; text: qsTr("Add a repository"); color: Ui.strong; font.pixelSize: Ui.fontLarge + 1; font.weight: Font.DemiBold }
        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 18
            Layout.rightMargin: 18
            spacing: 6
            Repeater {
                model: backend.connections.filter(c => c.ready).concat([{ id: "", kind: "url", account: "" }])
                delegate: Chip {
                    required property var modelData
                    text: modelData.kind === "url" ? qsTr("Git URL") : (modelData.kind === "github" ? "GitHub" : "GitLab") + (modelData.account ? " · " + modelData.account : "")
                    filled: picker.source === modelData.id
                    tint: picker.source === modelData.id ? Ui.accent : Ui.muted
                    clickable: true
                    onClicked: { picker.source = modelData.id; picker.load() }
                }
            }
        }
        // connection: search + list
        Field {
            id: search
            visible: picker.source !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 18
            Layout.rightMargin: 18
            placeholderText: qsTr("Search repositories")
            onTextEdited: debounce.restart()
        }
        ListView {
            visible: picker.source !== ""
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: picker.repos
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                required property var modelData
                width: ListView.view.width
                height: 52
                color: rHover.hovered ? Ui.selection : "transparent"
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 18
                    width: parent.width - 36
                    spacing: 2
                    Row {
                        spacing: 6
                        Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: modelData.full_name; color: Ui.strong; font.pixelSize: Ui.fontBody }
                        Icon { anchors.verticalCenter: parent.verticalCenter; visible: modelData.private; name: "lock"; size: 14; color: Ui.muted }
                    }
                    Text { textFormat: Text.PlainText; width: parent.width; text: modelData.description || ""; color: Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight; visible: text !== "" }
                }
                HoverHandler { id: rHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { picker.picked(modelData.name, modelData.url, picker.source); picker.close() } }
            }
            Spinner { anchors.centerIn: parent; running: picker.loading; size: 20 }
            Text {
                textFormat: Text.PlainText
                anchors.centerIn: parent
                width: parent.width - 60
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                visible: !picker.loading && picker.repos.length === 0
                text: picker.err || qsTr("No repositories found.")
                color: picker.err ? Ui.bad : Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
        }
        // plain URL
        ColumnLayout {
            visible: picker.source === ""
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 18
            Layout.rightMargin: 18
            spacing: 8
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("An https:// or ssh:// address on a public host or one of your private git hosts, or a path inside a local repository folder (Settings → Git connections → Repositories). It's cloned without this computer's SSH keys or saved passwords.")
                      + " " + (backend.connections.length === 0 ? qsTr("For private repositories, connect GitHub or GitLab in Settings.")
                                                               : qsTr("Pick private repositories from a connection above."))
                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
            }
            Field { id: urlField; Layout.fillWidth: true; placeholderText: "https://github.com/owner/repo.git" }
            Field { id: nameField; Layout.fillWidth: true; placeholderText: qsTr("Name (optional)") }
            Item { Layout.fillHeight: true }
            PrimaryButton {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Add")
                enabled: urlField.text.trim() !== ""
                onClicked: {
                    const u = urlField.text.trim()
                    picker.picked(nameField.text.trim() || u.split(/[/:]/).pop().replace(/\.git$/, ""), u, "")
                    urlField.text = ""; nameField.text = ""
                    picker.close()
                }
            }
        }
        Item { Layout.preferredHeight: 8 }
    }
}
