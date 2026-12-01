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
    property bool picked: false // the user chose the repository (a reload keeps it, changed or not)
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
        // (the repository shown stays unless it was the default and has nothing: another may have changes now)
        const keepRepo = repo && (picked || repo.files.length > 0) ? repo.repo : "", keepFile = file ? file.path : ""
        loading = true
        backend.request("GET", "/threads/" + backend.threadId + "/changes", null, (err, data) => {
            if (g !== gen) return
            loading = false
            error = err || ""
            const next = err ? [] : data
            if (JSON.stringify(next) !== JSON.stringify(repos)) { // unchanged: keep the view as it is
                repos = next
                repoIndex = pickRepo(repos, keepRepo)
                fileIndex = Math.max(0, files.findIndex(f => f.path === keepFile))
            }
            applyReveal()
        })
    }

    // The repository to show: the one shown before, else the first with changes (a chat that
    // changed only its second repository opens there, not on an empty first one).
    function pickRepo(list, keep) {
        const kept = keep ? list.findIndex(r => r.repo === keep) : -1
        if (kept >= 0) return kept
        return Math.max(0, list.findIndex(r => r.files && r.files.length > 0))
    }
    readonly property bool lead: backend.thread.kind === "orchestrator" && !backend.thread.parent_id
    readonly property string tid: backend.threadId
    readonly property string status: backend.thread.status || ""
    onTidChanged: { ++gen; repos = []; repoIndex = 0; fileIndex = 0; picked = false; load() }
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
                Chip { // the repository, and how many files it changed (none: dimmed)
                    required property var modelData
                    required property int index
                    readonly property int changed: modelData.files ? modelData.files.length : 0
                    objectName: "repoChip"
                    text: modelData.repo + (changed > 0 ? "  " + changed : "")
                    filled: index === cv.repoIndex
                    tint: index === cv.repoIndex ? Ui.accent : Ui.muted
                    opacity: changed > 0 || index === cv.repoIndex ? 1 : 0.6
                    clickable: true
                    tip: changed === 1 ? qsTr("1 file changed") : changed > 0 ? qsTr("%1 files changed").arg(changed)
                         : modelData.error ? modelData.error : qsTr("No changes here")
                    onClicked: { cv.repoIndex = index; cv.fileIndex = 0; cv.picked = true }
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
                    : cv.repos.length === 0 ? (cv.lead ? qsTr("The coordinator doesn't change code itself. Open one of its agents to see and review what it changed, per repository.")
                                                       : qsTr("This project has no repositories, or the chat hasn't started yet."))
                    : cv.repo.error === "Nothing committed yet." ? qsTr("%1 Changes show here once the agent commits on its branch.").arg(cv.repo.error)
                    : cv.repo.error ? cv.repo.error // (e.g. a branch that isn't a plain commit: no hint that waiting helps)
                    : qsTr("No changes compared with %1.").arg(cv.repo.base || qsTr("the default branch"))
            }
        }

        ChangedFileList { // files
            id: fileList
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            Layout.topMargin: 8
            visible: cv.files.length > 0
            files: cv.files
            selected: cv.fileIndex
            repo: cv.repo ? cv.repo.repo : ""
            counts: cv.commentCounts
            onPicked: (index) => cv.fileIndex = index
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
