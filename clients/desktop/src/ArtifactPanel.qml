import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// An artifact opened beside the chat: read it, step through versions, edit and save.
// Markdown and plans render natively; HTML and mermaid diagrams render in the preview
// sandbox (SandboxView), with their source a click away; code shows as source.
Rectangle {
    id: panel
    readonly property var a: backend.artifact
    readonly property bool hasArtifact: a.id !== undefined
    property bool editing: false
    property bool showSource: false
    property string pendingLink: "" // a link the preview asked to open, waiting for the user
    readonly property bool previewable: a.kind === "html" || a.kind === "mermaid"
    property bool saving: false
    property string editingId: ""  // the artifact being edited
    property int baseVersion: 0    // the version the edit started from (conflict check)
    color: Ui.sidebar
    clip: true
    onVisibleChanged: if (!visible) { showSource = false; pendingLink = "" }

    // A different artifact (or none) leaves edit mode, so its text can never be saved
    // into another artifact.
    onAChanged: {
        pendingLink = ""
        if (editing && a.id !== editingId) {
            editing = false
            saving = false
        }
        if (!editing)
            editor.text = a.content || ""
    }

    Connections {
        target: backend
        function onArtifactSaved(version) { panel.saving = false; panel.editing = false }
        function onArtifactSaveFailed(error, latest) {
            panel.saving = false
            if (latest > panel.baseVersion) {
                panel.baseVersion = latest
                toastHint.show(qsTr("The agent saved v%1 while you were editing. Your text is kept: save again to keep yours.").arg(latest))
            } else {
                toastHint.show(qsTr("Not saved: %1").arg(error))
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: panel.hasArtifact

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 52
            color: "transparent"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 8
                spacing: 6
                Column {
                    Layout.fillWidth: true
                    Text { textFormat: Text.PlainText; width: parent.width; text: panel.a.title || ""; color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold; elide: Text.ElideRight }
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("%1 · edited by %2").arg(panel.a.kind || "").arg(panel.a.author === "user" ? qsTr("you") : (panel.a.author || ""))
                        color: Ui.muted; font.pixelSize: Ui.fontSmall
                    }
                }
                IconButton {
                    icon: "code"
                    visible: panel.previewable && !panel.editing
                    active: panel.showSource
                    tip: panel.showSource ? qsTr("Show the preview") : qsTr("Show the source")
                    onClicked: panel.showSource = !panel.showSource
                }
                IconButton { icon: "chevron-left"; tip: qsTr("Older version"); visible: !panel.editing; enabled: (panel.a.version || 1) > 1; opacity: enabled ? 1 : 0.3; onClicked: backend.openArtifact(panel.a.id, panel.a.version - 1) }
                Text { textFormat: Text.PlainText; text: "v" + (panel.a.version || 1) + (panel.a.version < panel.a.latest ? " / " + panel.a.latest : ""); color: Ui.text; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                IconButton { icon: "chevron-right"; tip: qsTr("Newer version"); visible: !panel.editing; enabled: panel.a.version < panel.a.latest; opacity: enabled ? 1 : 0.3; onClicked: backend.openArtifact(panel.a.id, panel.a.version + 1) }
                IconButton {
                    icon: panel.saving ? "loader" : panel.editing ? "check" : "pencil"
                    tip: panel.editing ? qsTr("Save (Ctrl+S)") : qsTr("Edit")
                    active: panel.editing
                    onClicked: panel.toggleEdit()
                }
                IconButton { icon: "x"; tip: qsTr("Back to the artifacts (Esc)"); onClicked: { panel.editing = false; backend.closeArtifact() } }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line }
        }

        // preview (HTML, diagrams): created only while shown
        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            active: panel.previewable && !panel.showSource && !panel.editing && panel.visible
            visible: active
            sourceComponent: SandboxView {
                kind: panel.a.kind
                source: panel.a.content || ""
                onLinkRequested: (url) => panel.pendingLink = url
            }
        }

        Rectangle { // the preview never opens links itself: the user sees the address first
            Layout.fillWidth: true
            implicitHeight: linkRow.implicitHeight + 16
            visible: panel.pendingLink !== ""
            color: Ui.surface
            Rectangle { width: parent.width; height: 1; color: Ui.line }
            RowLayout {
                id: linkRow
                anchors.fill: parent
                anchors.margins: 8
                anchors.leftMargin: 14
                spacing: 8
                Column {
                    Layout.fillWidth: true
                    Text { textFormat: Text.PlainText; text: qsTr("The page wants to open:"); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                    Text { width: parent.width; text: panel.pendingLink; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono; elide: Text.ElideMiddle; textFormat: Text.PlainText }
                }
                PrimaryButton { text: qsTr("Open in browser"); onClicked: { backend.openLink(panel.pendingLink); panel.pendingLink = "" } }
                IconButton { icon: "x"; tip: qsTr("Ignore"); onClicked: panel.pendingLink = "" }
            }
        }

        // read view
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !panel.editing && !(panel.previewable && !panel.showSource)
            contentWidth: availableWidth
            TextEdit {
                width: parent.width
                padding: 18
                text: (panel.a.kind === "markdown" || panel.a.kind === "plan") ? (theme.accent, markdown.revision, markdown.render(panel.a.content || "", Ui.fontBody)) : (panel.a.content || "")
                textFormat: (panel.a.kind === "markdown" || panel.a.kind === "plan") ? TextEdit.RichText : TextEdit.PlainText
                font.family: (panel.a.kind === "markdown" || panel.a.kind === "plan") ? Qt.application.font.family : Ui.mono
                font.pixelSize: Ui.fontBody
                color: Ui.text
                wrapMode: Text.Wrap
                readOnly: true
                selectByMouse: true
                selectionColor: Ui.selection
                onLinkActivated: (link) => backend.openLink(link)
                LinkCursor {}
            }
        }

        // edit view
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: panel.editing
            TextArea {
                id: editor
                padding: 18
                font.family: Ui.mono
                font.pixelSize: Ui.fontBody
                color: Ui.strong
                wrapMode: TextEdit.Wrap
                background: Rectangle { color: Ui.bg }
                selectionColor: Ui.selection
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 34
            visible: panel.a.version < panel.a.latest && !panel.editing
            color: Ui.accentSoft
            Text { textFormat: Text.PlainText; anchors.centerIn: parent; text: qsTr("Viewing an older version — newest is v%1").arg(panel.a.latest); color: Ui.accent; font.pixelSize: Ui.fontSmall }
            TapHandler { onTapped: backend.openArtifact(panel.a.id) }
        }
    }

    Shortcut { sequence: "Ctrl+S"; enabled: panel.editing && panel.visible && !(panel.Window.window && panel.Window.window.saveKeyTaken); onActivated: panel.toggleEdit() }

    Toast { id: toastHint }

    // Stays in edit mode until the server confirms the save; a failed save keeps the text.
    function toggleEdit() {
        if (saving)
            return
        if (editing) {
            if (editor.text === (a.content || "") && baseVersion === a.version) {
                editing = false
                return
            }
            saving = true
            backend.saveArtifact(editor.text, baseVersion)
        } else {
            if (a.version < a.latest) { backend.openArtifact(a.id); return }
            editor.text = a.content || ""
            editingId = a.id
            baseVersion = a.version
            editing = true
            editor.forceActiveFocus()
        }
    }
}
