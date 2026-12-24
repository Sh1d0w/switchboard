import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// One memory file: read it, edit and save it,
// delete it, or write a new note. The Memory view (the dock's pill) lists the files and opens them
// here (Main wires the Memory view's openFile/newNote to openFile/newNote). It closes on
// Esc, a click outside or its close button; never while an edit is open, so nothing typed is
// lost. git on the server keeps every version.
ModalFrame {
    id: viewer
    size: "large"
    property string path: ""    // the open file ("" while a new note has no name yet)
    property string content: ""
    property bool editing: false
    property bool saving: false
    property string error: ""
    property int fileGen: 0
    readonly property bool isNew: editing && path === ""
    readonly property string pid: backend.projectId

    titleName: "memoryPath"
    title: isNew ? qsTr("New note") : path.slice(path.lastIndexOf("/") + 1)
    note: isNew ? "" : path.slice(0, Math.max(0, path.lastIndexOf("/")))
    mono: !isNew
    closeName: "memoryClose"
    closable: !editing
    holdOpen: editing
    holdHeight: true
    function pressEscape() { if (!editing) close() }
    headerActions: [
        ConfirmButton {
            visible: viewer.path !== "" && !Ui.memoryKept(viewer.path) && !viewer.editing
            text: qsTr("Delete")
            confirmText: qsTr("Delete?")
            onConfirmed: viewer.remove()
        },
        IconButton {
            objectName: "memoryEdit"
            visible: !viewer.editing
            implicitWidth: 32; implicitHeight: 32
            icon: "pencil"
            tip: qsTr("Edit")
            onClicked: viewer.startEdit()
        }
    ]
    footerShown: editing
    footer: [
        PrimaryButton { objectName: "memoryDiscard"; text: qsTr("Cancel"); quiet: true; enabled: !viewer.saving; onClicked: viewer.cancelEdit() },
        PrimaryButton { objectName: "memorySave"; text: qsTr("Save"); busy: viewer.saving; onClicked: viewer.save() }
    ]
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

    fillHeight: editing ? Ui.modalHeight : readText.implicitHeight + (error !== "" ? 40 : 0)
    scroller: readView.contentItem
    fill: Item {
        objectName: "memoryViewer"
        anchors.fill: parent
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            ColumnLayout {
                visible: viewer.isNew
                Layout.fillWidth: true
                Layout.margins: 20
                Layout.bottomMargin: 12
                spacing: 6
                FieldLabel { topPadding: 0; text: qsTr("File name") }
                Field {
                    id: newName
                    objectName: "memoryNewName"
                    Layout.fillWidth: true
                    placeholderText: "notes/testing.md"
                    font.family: Ui.mono
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: viewer.isNew ? 0 : 12
                Layout.bottomMargin: 10
                visible: viewer.error !== ""
                text: viewer.error
                color: Ui.bad
                font.pixelSize: Ui.fontBody
                wrapMode: Text.Wrap
            }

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
                        visible: readBar.size < 1
                        implicitWidth: 6
                        radius: 3
                        color: Qt.rgba(Ui.text.r, Ui.text.g, Ui.text.b, readBar.pressed ? 0.55 : readBar.hovered ? 0.42 : 0.28)
                    }
                }
                TextEdit {
                    id: readText
                    // (by the view's width, not the parent's: a text that wraps again while ScrollView
                    // sets that one keeps its old height there)
                    width: readView.availableWidth
                    padding: 20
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
                    padding: 20
                    topPadding: 20 // (the style sets its own)
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontBody
                    color: Ui.strong
                    wrapMode: TextEdit.Wrap
                    background: Rectangle { color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55) }
                    Keys.onTabPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason) // (to Save, not a tab in the note)
                    Keys.onBacktabPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
                    selectionColor: Ui.selection
                }
            }
        }
    }
    Shortcut { sequence: "Ctrl+S"; enabled: viewer.opened && viewer.editing; onActivated: viewer.save() }
}
