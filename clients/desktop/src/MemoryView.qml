import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The project's memory: the markdown files agents read at the start of every chat and
// write when asked to remember something. Read, edit, add and delete them here; git on the
// server keeps every version.
Item {
    id: mv
    property var files: []
    property string path: ""       // the open file
    property string content: ""
    property bool editing: false
    property bool saving: false
    property string error: ""
    property int listGen: 0
    property int fileGen: 0

    function fileUrl(p) { return "/projects/" + backend.projectId + "/memory/" + p.split("/").map(encodeURIComponent).join("/") }
    function load() {
        if (!backend.projectId) return
        const g = ++listGen
        backend.request("GET", "/projects/" + backend.projectId + "/memory", null, (err, data) => {
            if (g !== listGen) return
            error = err || ""
            files = err ? [] : data.sort((a, b) => a === "MEMORY.md" ? -1 : b === "MEMORY.md" ? 1 : a.localeCompare(b))
            if (path && files.indexOf(path) < 0 && !editing) path = ""
            if (path && !editing) open(path)
        })
    }
    function open(p) {
        const g = ++fileGen
        backend.request("GET", fileUrl(p), null, (err, data) => {
            if (g !== fileGen) return
            if (err) { error = err; return }
            path = p
            content = data.content
            error = ""
        })
    }
    function save() {
        const isNew = path === ""
        const p = isNew ? newName.text.trim() : path
        if (isNew && (!/^[A-Za-z0-9._\/-]+\.md$/.test(p) || p.indexOf("..") >= 0)) { // agents' existing names are kept as they are
            error = qsTr("Use a name like notes/testing.md")
            return
        }
        const pid = backend.projectId, text = editor.text
        saving = true
        backend.request("PUT", fileUrl(p), { content: text }, (err) => {
            if (pid !== backend.projectId) return
            saving = false
            if (err) { error = err; return }
            editing = false
            path = p
            content = text
            error = ""
            load()
        })
    }
    function remove() {
        const pid = backend.projectId
        backend.request("DELETE", fileUrl(path), null, (err) => {
            if (pid !== backend.projectId) return
            if (err) { error = err; return }
            path = ""
            load()
        })
    }

    readonly property string pid: backend.projectId
    onPidChanged: { ++listGen; ++fileGen; path = ""; content = ""; editing = false; saving = false; files = []; if (visible) load() }
    onVisibleChanged: if (visible) load()
    Connections {
        target: backend
        function onMemoryChanged() { if (mv.visible && !mv.editing) mv.load() }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // file list (when nothing is open)
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: mv.path === "" && !mv.editing
            spacing: 0
            Text {
                Layout.fillWidth: true
                Layout.margins: 14
                text: qsTr("Agents read this at the start of every chat. Ask one to “remember …” or edit it here.")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
                wrapMode: Text.Wrap
            }
            ListView {
                id: list
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: mv.files
                delegate: Rectangle {
                    required property string modelData
                    width: list.width
                    height: 34
                    color: h.hovered ? Ui.selection : "transparent"
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    Row {
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        Text { text: modelData === "MEMORY.md" ? "★" : "▤"; color: modelData === "MEMORY.md" ? Ui.accent : Ui.muted; font.pixelSize: 12 }
                        Text { text: modelData; color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono }
                    }
                    HoverHandler { id: h; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: mv.open(modelData) }
                }
            }
            PrimaryButton {
                Layout.margins: 14
                text: qsTr("＋ New note")
                quiet: true
                onClicked: { mv.path = ""; editor.text = "# \n"; newName.text = "notes/"; mv.editing = true; newName.forceActiveFocus() }
            }
        }

        // an open file (read or edit)
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 8
            Layout.leftMargin: 6
            visible: mv.path !== "" || mv.editing
            spacing: 4
            IconButton { glyph: "‹"; tip: qsTr("All memory files"); onClicked: { mv.editing = false; mv.path = ""; mv.error = "" } }
            Text {
                visible: mv.path !== ""
                Layout.fillWidth: true
                text: mv.path
                color: Ui.strong
                font.pixelSize: Ui.fontSmall + 1
                font.family: Ui.mono
                elide: Text.ElideMiddle
            }
            TextField {
                id: newName
                visible: mv.path === "" && mv.editing
                Layout.fillWidth: true
                placeholderText: qsTr("File name")
                font.family: Ui.mono
                font.pixelSize: Ui.fontSmall + 1
            }
            ConfirmButton {
                visible: mv.path !== "" && mv.path !== "MEMORY.md" && !mv.editing
                text: qsTr("Delete")
                confirmText: qsTr("Delete?")
                onConfirmed: mv.remove()
            }
            IconButton {
                glyph: mv.saving ? "…" : mv.editing ? "✓" : "✎"
                tip: mv.editing ? qsTr("Save (Ctrl+S)") : qsTr("Edit")
                active: mv.editing
                onClicked: mv.editing ? mv.save() : (editor.text = mv.content, mv.editing = true, editor.forceActiveFocus())
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            visible: mv.error !== ""
            text: mv.error
            color: Ui.bad
            font.pixelSize: Ui.fontSmall
            wrapMode: Text.Wrap
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line; visible: mv.path !== "" || mv.editing }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: mv.path !== "" && !mv.editing
            contentWidth: availableWidth
            TextEdit {
                width: parent.width
                padding: 18
                text: (theme.accent, markdown.render(mv.content, Ui.fontBody))
                textFormat: TextEdit.RichText
                color: Ui.text
                font.pixelSize: Ui.fontBody
                wrapMode: Text.Wrap
                readOnly: true
                selectByMouse: true
                selectionColor: Ui.selection
                onLinkActivated: (link) => backend.openLink(link)
            }
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: mv.editing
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
    }
    Shortcut { sequence: "Ctrl+S"; enabled: mv.visible && mv.editing; onActivated: mv.save() }
}
