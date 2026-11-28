import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// What the open chat committed on its branch, per repository and file. Read from the
// branch as last published (after each turn), so it lags a running agent by one turn.
// Lines take review comments (DiffView); the review being written floats at the bottom.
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
    readonly property var file: files[fileIndex] || null

    // A file:line chip in the chat (or the review bar) asked for a line: pick its repository
    // and file, then let the diff scroll there. Waits for a load in progress.
    Connections {
        target: Review
        function onRevealRequested() { if (cv.repos.length && !cv.loading) cv.applyReveal(); else cv.load() }
    }
    function applyReveal() {
        const r = Review.pendingReveal
        if (!r) return
        Review.pendingReveal = null
        const ri = repos.findIndex(x => x.repo === r.repo)
        const fi = ri < 0 ? -1 : repos[ri].files.findIndex(f => f.path === r.path)
        if (fi < 0) { backend.toast(qsTr("%1 is no longer changed on this branch").arg(r.path)); return }
        repoIndex = ri
        fileIndex = fi
        Qt.callLater(() => diff.reveal(r.side, r.line, r.comment))
    }
    // comments per file, for the file list: {total, open}
    readonly property var commentCounts: {
        const out = {}
        for (const c of Review.comments) {
            const k = c.repo + "|" + c.path
            const o = out[k] || (out[k] = { total: 0, open: 0 })
            o.total++
            if (c.state !== "resolved") o.open++
        }
        return out
    }

    // Loads are coalesced (a chat switch changes several inputs at once); a reload keeps
    // the selected repository and file.
    property bool queued: false
    function load() { if (!queued) { queued = true; Qt.callLater(fetch) } }
    function fetch() {
        queued = false
        if (!backend.threadId || !visible) return
        const g = ++gen
        const keepRepo = repo ? repo.repo : "", keepFile = file ? file.path : ""
        loading = true
        backend.request("GET", "/threads/" + backend.threadId + "/changes", null, (err, data) => {
            if (g !== gen) return
            loading = false
            error = err || ""
            const next = err ? [] : data
            if (JSON.stringify(next) !== JSON.stringify(repos)) { // unchanged: keep the view as it is
                repos = next
                repoIndex = Math.max(0, repos.findIndex(r => r.repo === keepRepo))
                fileIndex = Math.max(0, files.findIndex(f => f.path === keepFile))
            }
            applyReveal()
        })
    }

    readonly property string tid: backend.threadId
    readonly property string status: backend.thread.status || ""
    onTidChanged: { ++gen; repos = []; repoIndex = 0; fileIndex = 0; load() }
    onVisibleChanged: if (visible) load()
    onStatusChanged: if (status !== "running" && status !== "starting") load() // a turn ended: branch published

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
            IconButton { icon: "refresh-cw"; tip: qsTr("Refresh"); onClicked: cv.load() }
        }

        Text { textFormat: Text.PlainText; // branch, base, commits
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
            Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "git-compare"; size: 32; color: Ui.muted }
            Text {
                textFormat: Text.PlainText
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
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: modelData.path
                        color: index === cv.fileIndex ? Ui.strong : Ui.text
                        font.pixelSize: Ui.fontSmall + 1
                        font.family: Ui.mono
                        elide: Text.ElideLeft
                    }
                    Row { // its review comments (accent while any is open)
                        readonly property var n: cv.commentCounts[(cv.repo ? cv.repo.repo : "") + "|" + modelData.path] || null
                        visible: n !== null
                        spacing: 3
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "message-square"; size: 12; color: parent.n && parent.n.open ? Ui.accent : Ui.muted }
                        Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: parent.n ? parent.n.total : ""; color: parent.n && parent.n.open ? Ui.accent : Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                    }
                    Text { textFormat: Text.PlainText; visible: modelData.added >= 0; text: "+" + modelData.added; color: Ui.ok; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                    Text { textFormat: Text.PlainText; visible: modelData.removed >= 0; text: "−" + modelData.removed; color: Ui.bad; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                    Text { textFormat: Text.PlainText; visible: modelData.added < 0; text: qsTr("binary"); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                }
                HoverHandler { id: fh; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: cv.fileIndex = index }
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line; visible: cv.files.length > 0; Layout.topMargin: 6 }

        DiffView { // the selected file's diff, with review comments
            id: diff
            objectName: "diffView"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: cv.files.length > 0
            repo: cv.repo ? cv.repo.repo : ""
            commit: cv.repo ? (cv.repo.head || "") : ""
            file: cv.file
            truncated: !!(cv.repo && cv.repo.truncated)
        }
        Item { Layout.fillHeight: true; visible: !diff.visible } // without a diff, the rest sits at the top
    }

    ReviewBar {
        objectName: "reviewBar"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        onJumpTo: (c) => Review.reveal(c.repo, c.path, c.side, c.line_end, c.id)
    }
}
