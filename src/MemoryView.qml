import QtQuick
import Switchboard
import QtQuick.Layouts

// The project's memory: the markdown files agents read at the start of every chat and
// write when asked to remember something. Listed and searched here; a file opens large over
// the window (MemoryViewer, through openFile), where it's read, edited and
// deleted, and a new note is written. git on the server keeps every version.
Item {
    id: mv
    signal openFile(string path)
    signal newNote()
    property var files: []
    property string error: ""
    property int listGen: 0
    property var hits: []
    property int searchGen: 0
    property bool searched: false // a result for the current text has arrived

    function fileUrl(p) { return "/projects/" + backend.projectId + "/memory/" + p.split("/").map(encodeURIComponent).join("/") }
    function load() {
        if (!backend.projectId) return
        tidyCard.load()
        const g = ++listGen
        backend.request("GET", "/projects/" + backend.projectId + "/memory", null, (err, data) => {
            if (g !== listGen) return
            error = err || ""
            files = err ? [] : data.sort(Ui.memoryOrder)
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
        ++listGen; ++searchGen
        files = []; hits = []; searched = false
        msearch.text = ""
        if (visible) load()
    }
    onVisibleChanged: if (visible) load()
    Connections {
        target: backend
        function onMemoryChanged() {
            if (!mv.visible) return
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
                    TapHandler { onTapped: mv.openFile(modelData.path) }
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
                text: qsTr("Every agent follows RULES.md. Facts, notes and past work come up when a message is about them. Ask an agent to “remember …” or edit here.")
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
                model: KeyedModel { rows: mv.files } // (keyed by the path: the rows stay when memory is written)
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
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: Ui.memoryIcon(modelData); size: 14; color: modelData === "RULES.md" ? Ui.accent : Ui.muted }
                        Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: modelData; color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono }
                    }
                    HoverHandler { id: h; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: mv.openFile(modelData) }
                }
            }
            PrimaryButton {
                Layout.margins: 14
                text: qsTr("New note")
                icon: "plus"
                quiet: true
                onClicked: mv.newNote()
            }
        }

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.margins: 14
            visible: mv.error !== ""
            text: mv.error
            color: Ui.bad
            font.pixelSize: Ui.fontSmall
            wrapMode: Text.Wrap
        }
    }
}
