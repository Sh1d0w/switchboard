import QtQuick
import Switchboard
import QtQuick.Layouts

// The project's memory: the markdown files agents read at the start of every chat and
// write when asked to remember something. Listed and searched here; a file opens large over
// the window (MemoryViewer, through openFile), where it's read, edited and deleted. git on the server keeps every version.
Item {
    id: mv
    signal openFile(string path)
    readonly property alias searchField: msearch
    readonly property bool searching: msearch.text.trim() !== ""
    implicitHeight: 54 + (searching ? Math.max(hitList.contentHeight, 90) + 24 : tidyCard.implicitHeight + 20 + files.length * 40 + 16) + (error !== "" ? 40 : 0)
    property var files: []
    property string error: ""
    property int listGen: 0
    property var hits: []
    property int searchGen: 0
    property bool searched: false // a result for the current text has arrived

    // one line on what a file is, from where it sits
    function summary(p) {
        if (p === "RULES.md") return qsTr("The user's rules, in every agent's instructions")
        if (p === "MEMORY.md") return qsTr("Facts: how to build and test, gotchas, decisions")
        const m = /^work\/(\d{4})-(\d{2})\.md$/.exec(p)
        if (m) return qsTr("Work log, %1").arg(new Date(+m[1], +m[2] - 1, 1).toLocaleDateString(Qt.locale(), "MMMM yyyy"))
        if (p.startsWith("notes/")) return qsTr("Detail behind a line in MEMORY.md")
        if (p.startsWith("archive/")) return qsTr("Retired facts")
        return ""
    }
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
    property string shownQuery: "" // what the hits are for
    function search() {
        const q = msearch.text.trim()
        const g = ++searchGen
        if (!q) { hits = []; shownQuery = ""; return }
        backend.request("GET", "/projects/" + backend.projectId + "/memory-search?q=" + encodeURIComponent(q), null, (e, r) => {
            if (g !== searchGen) return
            hits = e ? [] : r
            searched = true
            if (q === shownQuery) return // (memory changed: the place in the list stays)
            shownQuery = q
            hitList.currentIndex = hits.length ? 0 : -1
            hitList.positionViewAtBeginning()
        })
    }

    readonly property string pid: backend.projectId
    onPidChanged: {
        ++listGen; ++searchGen
        files = []; hits = []; searched = false; shownQuery = ""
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
                Layout.margins: 20
                Layout.bottomMargin: 0
                leftPadding: 32
                Icon { x: 11; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 14; color: Ui.muted }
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
                Layout.topMargin: 8
                clip: true
                model: KeyedModel { key: "path,heading"; rows: mv.hits } // (keyed: a row the keyboard is on stays when memory changes)
                spacing: 2
                delegate: Rectangle {
                    required property var modelData
                    width: hitList.width
                    implicitHeight: hcol.implicitHeight + 16
                    color: hh.hovered ? Ui.lit : "transparent"
                    Column {
                        id: hcol
                        x: 20; y: 8
                        width: parent.width - 40
                        spacing: 3
                        Text { text: modelData.path + (modelData.heading ? "  ·  " + modelData.heading : ""); color: Ui.accent; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; elide: Text.ElideRight; width: parent.width; textFormat: Text.PlainText }
                        Text { text: modelData.text; color: Ui.text; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; width: parent.width; textFormat: Text.PlainText }
                    }
                    HoverHandler { id: hh; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: mv.openFile(modelData.path) }
                    KeyPress { onPressed: mv.openFile(modelData.path) }
                }
                Text {
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                    visible: hitList.count === 0 && mv.searched
                    text: qsTr("Nothing found")
                    color: Ui.secondary; font.pixelSize: Ui.fontBody
                }
            }
            MemoryTidyCard { // merges duplicates, drops stale facts (now, weekly or monthly)
                id: tidyCard
                visible: msearch.text.trim() === ""
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.topMargin: 14
                Layout.rightMargin: 20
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
                    height: 40
                    color: h.hovered ? Ui.lit : "transparent"
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    RowLayout {
                        x: 20
                        width: parent.width - 40
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 10
                        Icon { name: Ui.memoryIcon(modelData); size: 15; color: modelData === "RULES.md" ? Ui.accent : Ui.muted }
                        Text { textFormat: Text.PlainText; text: modelData; color: Ui.strong; font.pixelSize: Ui.fontBody }
                        Text {
                            objectName: "memoryFileSummary"
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: mv.summary(modelData)
                            color: Ui.secondary
                            font.pixelSize: Ui.fontSmall + 1
                            elide: Text.ElideRight
                        }
                    }
                    HoverHandler { id: h; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: mv.openFile(modelData) }
                    KeyPress { onPressed: mv.openFile(modelData) }
                }
            }
        }

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.margins: 20
            Layout.topMargin: 6
            visible: mv.error !== ""
            text: mv.error
            color: Ui.bad
            font.pixelSize: Ui.fontSmall
            wrapMode: Text.Wrap
        }
    }
}
