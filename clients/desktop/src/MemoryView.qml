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
    property var hits: []
    property int searchGen: 0
    property bool searched: false // a result for the current text has arrived
    property int fileGen: 0

    function fileUrl(p) { return "/projects/" + backend.projectId + "/memory/" + p.split("/").map(encodeURIComponent).join("/") }
    function load() {
        if (!backend.projectId) return
        tidyCard.load()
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

    function search() {
        const q = msearch.text.trim()
        const g = ++searchGen
        if (!q) { hits = []; return }
        backend.request("GET", "/projects/" + backend.projectId + "/memory-search?q=" + encodeURIComponent(q), null, (e, r) => {
            if (g !== searchGen) return
            hits = e ? [] : r
            searched = true
        })
    }

    readonly property string pid: backend.projectId
    onPidChanged: {
        ++listGen; ++fileGen; ++searchGen
        path = ""; content = ""; editing = false; saving = false; files = []; hits = []; searched = false
        msearch.text = ""
        if (visible) load()
    }
    onVisibleChanged: if (visible) load()
    Connections {
        target: backend
        function onMemoryChanged() {
            if (!mv.visible || mv.editing) return
            mv.load()
            if (msearch.text.trim()) mv.search()
        }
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
            Field { // search by words (and meaning, with an embedding model)
                id: msearch
                Layout.fillWidth: true
                Layout.margins: 12
                Layout.bottomMargin: 0
                placeholderText: qsTr("Search memory")
                onTextEdited: { mv.searched = false; searchTimer.restart() }
                Timer {
                    id: searchTimer
                    interval: 250
                    onTriggered: mv.search()
                }
            }
            ListView {
                id: hitList
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: msearch.text.trim() !== ""
                clip: true
                model: mv.hits
                spacing: 2
                delegate: Rectangle {
                    required property var modelData
                    width: hitList.width
                    implicitHeight: hcol.implicitHeight + 16
                    color: hh.hovered ? Ui.selection : "transparent"
                    Column {
                        id: hcol
                        x: 14; y: 8
                        width: parent.width - 28
                        spacing: 3
                        Text { text: modelData.path + (modelData.heading ? "  ·  " + modelData.heading : ""); color: Ui.accent; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; elide: Text.ElideRight; width: parent.width; textFormat: Text.PlainText }
                        Text { text: modelData.text; color: Ui.text; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; width: parent.width; textFormat: Text.PlainText }
                    }
                    HoverHandler { id: hh; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: mv.open(modelData.path) }
                }
                Text {
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                    visible: hitList.count === 0 && mv.searched
                    text: qsTr("Nothing found")
                    color: Ui.muted; font.pixelSize: Ui.fontBody
                }
            }
            Text {
                textFormat: Text.PlainText
                visible: msearch.text.trim() === ""
                Layout.fillWidth: true
                Layout.margins: 14
                text: qsTr("Agents read this at the start of every chat. Ask one to “remember …” or edit it here.")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
                wrapMode: Text.Wrap
            }
            MemoryTidyCard { // merges duplicates, drops stale facts (now, weekly or monthly)
                id: tidyCard
                visible: msearch.text.trim() === ""
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                Layout.bottomMargin: 6
            }
            ListView {
                id: list
                visible: msearch.text.trim() === ""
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
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: modelData === "MEMORY.md" ? "star" : "file-text"; size: 14; color: modelData === "MEMORY.md" ? Ui.accent : Ui.muted }
                        Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: modelData; color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono }
                    }
                    HoverHandler { id: h; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: mv.open(modelData) }
                }
            }
            PrimaryButton {
                Layout.margins: 14
                text: qsTr("New note")
                icon: "plus"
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
            IconButton { icon: "arrow-left"; tip: qsTr("All memory files"); onClicked: { mv.editing = false; mv.path = ""; mv.error = "" } }
            Text {
                textFormat: Text.PlainText
                visible: mv.path !== ""
                Layout.fillWidth: true
                text: mv.path
                color: Ui.strong
                font.pixelSize: Ui.fontSmall + 1
                font.family: Ui.mono
                elide: Text.ElideMiddle
            }
            Field {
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
                icon: mv.saving ? "loader" : mv.editing ? "check" : "pencil"
                tip: mv.editing ? qsTr("Save (Ctrl+S)") : qsTr("Edit")
                active: mv.editing
                onClicked: mv.editing ? mv.save() : (editor.text = mv.content, mv.editing = true, editor.forceActiveFocus())
            }
        }
        Text {
            textFormat: Text.PlainText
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
                text: (theme.accent, markdown.revision, markdown.render(mv.content, Ui.fontBody))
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
    Shortcut { sequence: "Ctrl+S"; enabled: mv.visible && mv.editing && !(mv.Window.window && mv.Window.window.saveKeyTaken); onActivated: mv.save() }
}
