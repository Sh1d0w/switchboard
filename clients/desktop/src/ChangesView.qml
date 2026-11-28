import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// What the open chat committed on its branch, per repository and file. Read from the
// branch as last published (after each turn), so it lags a running agent by one turn.
Item {
    id: cv
    property var repos: []
    property bool loading: false
    property string error: ""
    property int repoIndex: 0
    property int fileIndex: 0
    property int gen: 0
    readonly property var repo: repos[repoIndex] || null
    readonly property var files: repo ? repo.files : []
    readonly property var fileLines: repo ? linesOf(repo.patch, files[fileIndex] ? files[fileIndex].path : "") : []

    function load() {
        if (!backend.threadId) return
        const g = ++gen
        loading = true
        backend.request("GET", "/threads/" + backend.threadId + "/changes", null, (err, data) => {
            if (g !== gen) return
            loading = false
            error = err || ""
            repos = err ? [] : data
            if (repoIndex >= repos.length) repoIndex = 0
            if (fileIndex >= files.length) fileIndex = 0
        })
    }

    // The lines of one file's section of a unified diff.
    function linesOf(patch, path) {
        if (!patch || !path) return []
        const sections = patch.split(/^(?=diff --git )/m)
        for (const s of sections) {
            const head = s.slice(0, s.indexOf("\n"))
            if (head.endsWith(" b/" + path) || head.endsWith(" " + path)) {
                const lines = s.split("\n")
                const start = lines.findIndex(l => l.startsWith("@@"))
                return start < 0 ? [qsTr("(no text changes: binary file, rename or mode change)")] : lines.slice(start)
            }
        }
        return []
    }

    readonly property string tid: backend.threadId
    readonly property string status: backend.thread.status || ""
    onTidChanged: { repos = []; repoIndex = 0; fileIndex = 0; if (visible) load() }
    onVisibleChanged: if (visible) load()
    onStatusChanged: if (visible && status !== "running" && status !== "starting") load() // a turn ended: branch published

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout { // repository tabs + refresh
            Layout.fillWidth: true
            Layout.margins: 12
            Layout.bottomMargin: 6
            spacing: 6
            Repeater {
                model: cv.repos
                Chip {
                    required property var modelData
                    required property int index
                    text: modelData.repo
                    filled: index === cv.repoIndex
                    tint: index === cv.repoIndex ? Ui.accent : Ui.muted
                    clickable: true
                    onClicked: { cv.repoIndex = index; cv.fileIndex = 0 }
                }
            }
            Item { Layout.fillWidth: true }
            Spinner { running: cv.loading; size: 12; visible: cv.loading }
            IconButton { glyph: "↻"; tip: qsTr("Refresh"); onClicked: cv.load() }
        }

        Text { // branch, base, commits
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            visible: cv.repo !== null && !cv.repo.error
            text: cv.repo ? cv.repo.branch + " → " + (cv.repo.base || qsTr("start")) + " · "
                  + (cv.repo.commits.length === 1 ? qsTr("1 commit") : qsTr("%1 commits").arg(cv.repo.commits.length)) : ""
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            font.family: Ui.mono
            elide: Text.ElideMiddle
        }

        // empty / error states
        Column {
            Layout.fillWidth: true
            Layout.topMargin: 40
            visible: !cv.loading && (cv.error !== "" || cv.repos.length === 0 || (cv.repo && (cv.repo.error || cv.files.length === 0)))
            spacing: 8
            Text { anchors.horizontalCenter: parent.horizontalCenter; text: "±"; color: Ui.muted; font.pixelSize: 28 }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Ui.muted
                font.pixelSize: Ui.fontBody
                text: cv.error !== "" ? cv.error
                    : cv.repos.length === 0 ? qsTr("This project has no repositories, or the chat hasn't started yet.")
                    : cv.repo.error ? qsTr("%1 Changes show here once the agent commits on its branch.").arg(cv.repo.error)
                    : qsTr("No changes compared with %1.").arg(cv.repo.base || qsTr("the default branch"))
            }
        }

        ListView { // files
            id: fileList
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 180)
            Layout.topMargin: 8
            visible: cv.files.length > 0
            clip: true
            model: cv.files
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                required property var modelData
                required property int index
                width: fileList.width
                height: 28
                color: index === cv.fileIndex ? Ui.selection : fh.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        text: modelData.path
                        color: index === cv.fileIndex ? Ui.strong : Ui.text
                        font.pixelSize: Ui.fontSmall + 1
                        font.family: Ui.mono
                        elide: Text.ElideLeft
                    }
                    Text { visible: modelData.added >= 0; text: "+" + modelData.added; color: Ui.ok; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                    Text { visible: modelData.removed >= 0; text: "−" + modelData.removed; color: Ui.bad; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                    Text { visible: modelData.added < 0; text: qsTr("binary"); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                }
                HoverHandler { id: fh; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: cv.fileIndex = index }
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line; visible: cv.files.length > 0; Layout.topMargin: 6 }

        ListView { // the selected file's diff
            id: diff
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: cv.files.length > 0
            clip: true
            model: cv.fileLines
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                required property string modelData
                readonly property string k: modelData.charAt(0)
                width: diff.width
                height: line.implicitHeight
                color: k === "+" ? Qt.rgba(Ui.ok.r, Ui.ok.g, Ui.ok.b, 0.10) : k === "-" ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.10)
                     : k === "@" ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.08) : "transparent"
                Text {
                    id: line
                    width: parent.width
                    leftPadding: 12
                    rightPadding: 12
                    topPadding: k === "@" ? 5 : 1
                    bottomPadding: k === "@" ? 5 : 1
                    text: modelData
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                    color: k === "+" ? Ui.ok : k === "-" ? Ui.bad : k === "@" ? Ui.accent : Ui.text
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontSmall
                }
            }
            footer: Text {
                visible: cv.repo && cv.repo.truncated
                width: diff.width
                padding: 12
                text: qsTr("The diff is long; it was cut short here.")
                color: Ui.warn
                font.pixelSize: Ui.fontSmall
            }
        }
    }
}
