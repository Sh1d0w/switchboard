import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// What the open chat committed on its branch, per repository and file. Read from the
// branch as last published (after each turn), so it lags a running agent by one turn. The
// request is the Changes store's (Changes.qml), shared with the chat dock's Changes chip.
// Lines take review comments (DiffView); the review being written floats at the bottom.
Item {
    id: cv
    clip: true // nothing (a long header, a tooltip-free edge) ever paints past the dialog
    property var repos: []
    readonly property bool loading: Changes.loading
    property string error: ""
    property double readAt: 0 // when repos were read (an error with repos: the read before it failed)
    property int repoIndex: 0
    property int fileIndex: 0
    property bool picked: false // the user chose the repository (a reload keeps it, changed or not)
    readonly property var repo: repos[repoIndex] || null
    readonly property var files: repo ? repo.files : []
    readonly property var file: files[fileIndex] || null
    // large: over the window (ChangesViewer), the files in a column beside the diff.
    // suspended: a compact one while the large one shows (one view takes reveals and keys)
    property bool large: false
    property bool suspended: false
    signal expandRequested()
    signal dismissRequested()
    // the other view's state, so the switch shows the same thing at once (a load then refreshes it)
    function takeFrom(o) {
        if (o.tid !== tid) return
        repos = o.repos; error = o.error; readAt = o.readAt; picked = o.picked
        repoIndex = o.repoIndex; fileIndex = o.fileIndex
    }

    // A file:line chip in the chat (or the review bar) asked for a line: pick its repository
    // and file, then let the diff scroll there. Waits for a load in progress.
    Connections {
        target: Review
        enabled: cv.large ? cv.visible : !cv.suspended
        function onRevealRequested() { cv.sync(); if (cv.repos.length && !cv.loading) cv.applyReveal(); else cv.load() }
    }
    readonly property bool takesReveals: large ? visible : !suspended
    // a reveal asked for in this chat (one left over from another chat is dropped)
    function revealHere() {
        const r = Review.pendingReveal
        if (r && r.tid !== tid) Review.pendingReveal = null
        return !!Review.pendingReveal
    }
    function applyReveal() {
        if (!revealHere()) return
        const r = Review.pendingReveal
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

    // The repository row shows the repositories the chat changed, plus any whose read failed
    // (its chip carries the error, so it stays reachable — CHG-001); nothing unchanged to wade
    // through, and the one on screen stays even with none, so a reload that empties it doesn't
    // take the view's context away. Chips while they fit two rows at this width, the dropdown
    // past that; the cap is measured from the laid-out chips (chipBox.childrenRect), not a fixed
    // count, so it follows the dialog width and the real names.
    readonly property var shownRepos: {
        const list = (repos || []).filter(r =>
            (r.files && r.files.length > 0) || (r.error && r.error !== "Nothing committed yet."))
        const cur = repo
        // the picked one keeps its place even with nothing to show; one already listed (its read
        // failed) is not added twice
        if (list.length > 0 && cur && !(cur.files && cur.files.length) && list.indexOf(cur) < 0) list.push(cur)
        return list
    }
    readonly property bool chipsFit: chipBox.childrenRect.height <= 2 * 20 + 4
    readonly property var repoCounts: shownRepos.map(r => (r.files ? r.files.length : 0))
    // the closed dropdown names what is on screen (the branch line is the same in every
    // repository, so without this nothing does), then how many repositories changed
    readonly property string repoClosedText: {
        const changed = (repos || []).filter(r => r.files && r.files.length > 0).length
        if (!repo) return qsTr("%n repositories", "", changed)
        const n = repo.files ? repo.files.length : 0
        return repo.repo + (n > 0 ? "  " + n : "") + " · " + qsTr("%n repositories", "", changed)
    }
    // the row shows shownRepos but the view indexes repos: map between them by name (they are unique)
    function realIndexOf(shown) {
        const r = shownRepos[shown]
        return r ? repos.findIndex(x => x.repo === r.repo) : repoIndex
    }
    // the dropdown's selection follows the view's (a reload may keep or move it)
    function setRepoSelect() {
        if (!repoSelect) return
        const i = shownRepos.findIndex(r => repo && r.repo === repo.repo)
        if (repoSelect.currentIndex !== i) repoSelect.currentIndex = i
    }
    onRepoIndexChanged: setRepoSelect()
    onReposChanged: Qt.callLater(setRepoSelect)
    // a new model resets the combo's currentIndex to 0 before onRepoIndexChanged runs, so the
    // re-sync also waits for the shown list itself
    onShownReposChanged: Qt.callLater(setRepoSelect)

    // Loads go through the store (one request at a time, shared with the dock); a reload keeps
    // the selected repository and file.
    function load() { Changes.fetch() }
    function fetch() { Changes.fetch() }
    // The store's answer for this chat: shown (unchanged, the view stays as it is). Out of
    // sight it waits (the large view is always there): taken when the view shows, or when a
    // reveal is waiting for it.
    function take() {
        if (Changes.tid !== tid) return
        const takes = large ? visible : !suspended // (as takesReveals: read now, in onVisibleChanged it may not have followed yet)
        if (!visible && !(takes && revealHere())) return
        sync()
        if (Changes.known && takes) applyReveal()
    }
    function sync() {
        if (Changes.tid !== tid) return
        // (the repository shown stays unless it was the default and has nothing: another may have changes now)
        const keepRepo = repo && (picked || repo.files.length > 0) ? repo.repo : "", keepFile = file ? file.path : ""
        error = Changes.error
        readAt = Changes.readAt
        const next = Changes.repos
        if (next !== repos && JSON.stringify(next) !== JSON.stringify(repos)) {
            repos = next
            repoIndex = pickRepo(repos, keepRepo)
            fileIndex = Math.max(0, files.findIndex(f => f.path === keepFile))
        }
    }
    Connections {
        target: Changes
        function onUpdated(t) { if (t === cv.tid) cv.take() }
    }

    // The repository to show: the one shown before, else the first with changes (a chat that
    // changed only its second repository opens there, not on an empty first one).
    function pickRepo(list, keep) {
        const kept = keep ? list.findIndex(r => r.repo === keep) : -1
        if (kept >= 0) return kept
        return Math.max(0, list.findIndex(r => r.files && r.files.length > 0))
    }
    readonly property string tid: backend.threadId
    // (the store reads the chat when it's opened and when a turn ends; coming into sight, it's
    //  read again if nothing is known of it, the last read failed or the answer is 15 s old)
    onTidChanged: { repos = []; error = ""; readAt = 0; repoIndex = 0; fileIndex = 0; picked = false; take() }
    onVisibleChanged: { counted(); if (visible) { take(); Changes.ensure(15000) } }
    // (the store reads an archived chat only while a view shows it)
    property bool seen: false
    function counted() { if (seen !== visible) { seen = visible; Changes.viewers += visible ? 1 : -1 } }
    Component.onCompleted: { counted(); take() }
    Component.onDestruction: if (seen) { seen = false; Changes.viewers-- }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout { // the header: the title on its row, the repositories on the row below
            Layout.fillWidth: true
            Layout.margins: 12
            Layout.leftMargin: cv.large ? 18 : 12
            Layout.bottomMargin: 6
            spacing: 6
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 5
                Text { // (large: what this is, and whose) — its own row, so the repository row below never pushes it
                    visible: cv.large
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: qsTr("Changes") + (backend.thread.title ? " · " + backend.thread.title : "")
                    color: Ui.strong
                    font.pixelSize: Ui.fontLarge
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                RowLayout { // the repositories: chips while they fit two rows, the dropdown past that
                    Layout.fillWidth: true
                    spacing: 6
                    Item {
                        id: repoArea
                        Layout.fillWidth: true
                        Layout.minimumWidth: 150
                        Layout.preferredHeight: cv.chipsFit ? chipBox.childrenRect.height : 26
                        Flow { // the chips, wrapping; hidden once the dropdown takes the row over
                            id: chipBox
                            width: parent.width
                            spacing: 4
                            visible: cv.chipsFit
                            Repeater {
                                model: cv.shownRepos
                                Chip { // the repository and how many files it changed (only the changed and the failed ones show, plus the picked one if it has none)
                                    required property var modelData
                                    required property int index
                                    readonly property int changed: modelData.files ? modelData.files.length : 0
                                    readonly property string why: changed === 1 ? qsTr("1 file changed")
                                         : changed > 0 ? qsTr("%1 files changed").arg(changed)
                                         : modelData.error ? modelData.error : qsTr("No changes here")
                                    objectName: "repoChip"
                                    text: modelData.repo + (changed > 0 ? "  " + changed : "")
                                    filled: modelData.repo === (cv.repo ? cv.repo.repo : "")
                                    tint: modelData.repo === (cv.repo ? cv.repo.repo : "") ? Ui.accent : Ui.muted
                                    clickable: true
                                    maximumWidth: Math.min(220, cv.width * 0.4) // a long name elides instead of painting under the buttons
                                    ariaName: modelData.repo
                                    tip: modelData.repo + " — " + why
                                    onClicked: { cv.repoIndex = cv.realIndexOf(index); cv.fileIndex = 0; cv.picked = true }
                                }
                            }
                        }
                        Select { // the same choice as a dropdown: the row's summary closed, the changed repositories open
                            id: repoSelect
                            objectName: "repoSelect"
                            anchors.verticalCenter: parent.verticalCenter
                            height: 26 // compact, beside the 20 px chips rather than the 34 px form fields
                            width: Math.min(parent.width, summaryText.implicitWidth + 46)
                            visible: !cv.chipsFit
                            model: cv.shownRepos
                            textRole: "repo"
                            counts: cv.repoCounts
                            rows: cv.shownRepos.map(r => r.repo)
                            closedText: cv.repoClosedText
                            onActivated: (index) => {
                                const ri = cv.realIndexOf(index)
                                if (ri !== cv.repoIndex) { cv.repoIndex = ri; cv.fileIndex = 0; cv.picked = true }
                            }
                        }
                        Text { id: summaryText; visible: false; text: cv.repoClosedText; font.pixelSize: Ui.fontBody } // measures the closed box's width
                    }
                    Spinner { running: cv.loading; size: 12; visible: cv.loading }
                    IconButton { icon: "refresh-cw"; tip: qsTr("Refresh"); onClicked: cv.load() }
                    IconButton {
                        objectName: "changesExpand"
                        icon: cv.large ? "x" : "maximize-2"
                        tip: cv.large ? qsTr("Close (Esc)") : qsTr("Open large, to read and review the whole diff")
                        onClicked: cv.large ? cv.dismissRequested() : cv.expandRequested()
                    }
                }
            }
        }

        Text { textFormat: Text.PlainText; // branch, base, commits
            Layout.fillWidth: true
            Layout.leftMargin: cv.large ? 18 : 14
            Layout.rightMargin: 14
            visible: cv.repo !== null && !cv.repo.error
            text: cv.repo ? cv.repo.branch + " → " + (cv.repo.base || qsTr("start")) + " · "
                  + (cv.repo.commits.length === 1 ? qsTr("1 commit") : qsTr("%1 commits").arg(cv.repo.commits.length)) : ""
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            font.family: Ui.mono
            elide: Text.ElideMiddle
        }
        Text { // the last read failed: what was read before stays, said so
            objectName: "changesStale"
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: cv.large ? 18 : 14
            Layout.rightMargin: 14
            Layout.topMargin: 4
            visible: cv.error !== "" && cv.repos.length > 0
            text: visible ? qsTr("Couldn't read them again: %1 Shown as read at %2.").arg(cv.error.replace(/\.?$/, ".")).arg(Qt.formatTime(new Date(cv.readAt), "hh:mm")) : ""
            color: Ui.ink(Ui.warn)
            font.pixelSize: Ui.fontSmall
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }

        // empty / error states
        Column {
            Layout.fillWidth: true
            Layout.topMargin: 40
            visible: !cv.loading && (cv.repos.length === 0 || (cv.repo && (cv.repo.error || cv.files.length === 0)))
            spacing: 8
            Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "git-compare"; size: 32; color: Ui.muted }
            Text {
                textFormat: Text.PlainText
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Ui.muted
                font.pixelSize: Ui.fontBody
                text: cv.error !== "" && cv.repos.length === 0 ? cv.error
                    : cv.repos.length === 0 ? qsTr("This project has no repositories, or the chat hasn't started yet.")
                    : cv.repo.error === "Nothing committed yet." ? qsTr("%1 Changes show here once the agent commits on its branch.").arg(cv.repo.error)
                    : cv.repo.error ? cv.repo.error // (e.g. a branch that isn't a plain commit: no hint that waiting helps)
                    : qsTr("No changes compared with %1.").arg(cv.repo.base || qsTr("the default branch"))
            }
        }

        // the files above the diff; large: in a column beside it
        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: 8
            visible: cv.files.length > 0
            columns: cv.large ? 2 : 1
            rowSpacing: 0
            columnSpacing: 0
            ChangedFileList { // files
                id: fileList
                objectName: "changedFiles"
                Layout.fillWidth: !cv.large
                Layout.preferredWidth: cv.large ? Math.min(360, cv.width * 0.28) : -1
                Layout.fillHeight: cv.large
                Layout.preferredHeight: cv.large ? -1 : implicitHeight
                Layout.bottomMargin: cv.large ? 0 : 6
                implicitHeight: cv.large ? contentHeight : Math.min(contentHeight, 180)
                files: cv.files
                selected: cv.fileIndex
                repo: cv.repo ? cv.repo.repo : ""
                counts: cv.commentCounts
                onPicked: (index) => cv.fileIndex = index
            }
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Rectangle { width: cv.large ? 1 : parent.width; height: cv.large ? parent.height : 1; color: Ui.line }
                DiffView { // the selected file's diff, with review comments
                    id: diff
                    objectName: "diffView"
                    anchors.fill: parent
                    anchors.topMargin: cv.large ? 0 : 1
                    anchors.leftMargin: cv.large ? 1 : 0
                    repo: cv.repo ? cv.repo.repo : ""
                    commit: cv.repo ? (cv.repo.head || "") : ""
                    file: cv.file
                    truncated: !!(cv.repo && cv.repo.truncated)
                }
            }
        }
        Item { Layout.fillHeight: true; visible: cv.files.length === 0 } // without a diff, the rest sits at the top
    }

    ReviewBar {
        objectName: "reviewBar"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        onJumpTo: (c) => Review.reveal(c.repo, c.path, c.side, c.line_end, c.id)
    }
}
