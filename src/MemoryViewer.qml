import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// One memory file, large over the window (as an artifact opens): read it, edit and save it,
// delete it, or write a new note. The Memory view (the dock's pill) lists the files and opens them
// here (Main wires the Memory view's openFile/newNote to openFile/newNote). It closes on
// Esc, a click outside or its close button; never while an edit is open, so nothing typed is
// lost. git on the server keeps every version.
Popup {
    id: viewer
    property string path: ""    // the open file ("" while a new note has no name yet)
    property string content: ""
    property bool editing: false
    property bool saving: false
    property string error: ""
    property int fileGen: 0
    readonly property bool isNew: editing && path === ""
    readonly property string pid: backend.projectId

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(1400, (parent ? parent.width : 1200) - 80)
    height: (parent ? parent.height : 800) - 80
    modal: true
    focus: true // (Esc reaches it at once)
    padding: 0
    closePolicy: editing ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.55) }
    background: Rectangle { color: Ui.sidebar; radius: Ui.radius; border.color: Ui.line }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Ui.fast } }
    onPidChanged: { ++fileGen; editing = false; saving = false; close() } // (another project's memory)
    onClosed: { editing = false; saving = false; error = "" }

    function fileUrl(p) { return "/projects/" + backend.projectId + "/memory/" + p.split("/").map(encodeURIComponent).join("/") }
    function openFile(p) {
        const g = ++fileGen
        editing = false
        error = ""
        path = p
        content = ""
        readView.contentItem.contentY = 0
        open()
        backend.request("GET", fileUrl(p), null, (err, data) => {
            if (g !== fileGen) return
            if (err) { error = err; return }
            content = data.content
        })
    }
    function newNote() {
        ++fileGen
        path = ""
        content = ""
        error = ""
        editor.text = "# \n"
        newName.text = "notes/"
        editing = true
        open()
        newName.forceActiveFocus()
    }
    function startEdit() {
        editor.text = content
        editing = true
        editor.forceActiveFocus()
    }
    // The memory list (the Memory view) reads again on memoryChanged; the server's own
    // memory_write event says the same a moment later.
    function changed() { backend.memoryChanged() }
    function save() {
        if (saving) return
        const p = isNew ? newName.text.trim() : path
        if (isNew && (!/^[A-Za-z0-9._\/-]+\.md$/.test(p) || p.indexOf("..") >= 0)) { // agents' existing names are kept as they are
            error = qsTr("Use a name like notes/testing.md")
            return
        }
        const project = backend.projectId, text = editor.text
        saving = true
        backend.request("PUT", fileUrl(p), { content: text }, (err) => {
            if (project !== backend.projectId) return
            saving = false
            if (err) { error = err; return }
            editing = false
            path = p
            content = text
            error = ""
            changed()
        })
    }
    function remove() {
        const project = backend.projectId
        backend.request("DELETE", fileUrl(path), null, (err) => {
            if (project !== backend.projectId) return
            if (err) { error = err; return }
            changed()
            close()
        })
    }
    // Leaves an edit: a new note that was never saved closes with it.
    function cancelEdit() {
        editing = false
        error = ""
        if (path === "") close()
    }

    contentItem: Rectangle {
        objectName: "memoryViewer"
        color: Ui.sidebar
        radius: Ui.radius
        clip: true
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 10
                Layout.leftMargin: 16
                spacing: 6
                Icon { name: Ui.memoryIcon(viewer.path || "notes/"); size: 16; color: viewer.path === "RULES.md" ? Ui.accent : Ui.muted }
                Text {
                    objectName: "memoryPath"
                    textFormat: Text.PlainText
                    visible: !viewer.isNew
                    Layout.fillWidth: true
                    text: viewer.path
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.family: Ui.mono
                    elide: Text.ElideMiddle
                }
                Field {
                    id: newName
                    objectName: "memoryNewName"
                    visible: viewer.isNew
                    Layout.fillWidth: true
                    placeholderText: qsTr("File name")
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontBody
                }
                ConfirmButton {
                    visible: viewer.path !== "" && !Ui.memoryKept(viewer.path) && !viewer.editing
                    text: qsTr("Delete")
                    confirmText: qsTr("Delete?")
                    onConfirmed: viewer.remove()
                }
                IconButton {
                    visible: viewer.editing
                    icon: "x"
                    tip: qsTr("Discard the edit")
                    onClicked: viewer.cancelEdit()
                }
                IconButton {
                    objectName: "memoryEdit"
                    icon: viewer.saving ? "loader" : viewer.editing ? "check" : "pencil"
                    tip: viewer.editing ? qsTr("Save (Ctrl+S)") : qsTr("Edit")
                    active: viewer.editing
                    onClicked: viewer.editing ? viewer.save() : viewer.startEdit()
                }
                CloseButton {
                    objectName: "memoryClose"
                    visible: !viewer.editing
                    onClicked: viewer.close()
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.bottomMargin: 6
                visible: viewer.error !== ""
                text: viewer.error
                color: Ui.bad
                font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line }

            // read view (its scroll bar stays in sight while there's more than fits)
            ScrollView {
                id: readView
                objectName: "memoryRead"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !viewer.editing
                contentWidth: availableWidth
                ScrollBar.vertical: ScrollBar {
                    id: readBar
                    parent: readView
                    x: readView.width - width - 2
                    y: 4
                    height: readView.height - 8
                    policy: readView.contentHeight > readView.availableHeight ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
                    contentItem: Rectangle {
                        implicitWidth: 6
                        radius: 3
                        color: Qt.rgba(Ui.text.r, Ui.text.g, Ui.text.b, readBar.pressed ? 0.55 : readBar.hovered ? 0.42 : 0.28)
                    }
                }
                TextEdit {
                    // (a column that stays readable on a wide screen; by the view's width, not the parent's:
                    // a text that wraps again while ScrollView sets that one keeps its old height there)
                    width: Math.min(readView.availableWidth, 980)
                    x: (readView.availableWidth - width) / 2
                    padding: 28
                    text: (theme.accent, markdown.revision, markdown.render(viewer.content, Ui.fontBody))
                    textFormat: TextEdit.RichText
                    color: Ui.text
                    font.pixelSize: Ui.fontBody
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
                visible: viewer.editing
                TextArea {
                    id: editor
                    objectName: "memoryEditor"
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
    }
    Shortcut { sequence: "Ctrl+S"; enabled: viewer.opened && viewer.editing; onActivated: viewer.save() }
}
