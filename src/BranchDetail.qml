import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The open chat's commits in a repository that no request shows yet, in the request view's
// place: their diff, where line comments go to the agent.
Item {
    id: bd
    property string repo: ""
    property BranchChanges branch: null
    readonly property var entry: branch ? branch.repo(repo) : null
    signal back()
    signal closed()
    function stepBack() { return false }
    function takeReveal() {
        const r = Review.pendingReveal
        if (!r || r.repo !== repo || !branch || branch.loading || !branch.known) return
        Review.pendingReveal = null
        if (r.tid === backend.threadId && !files.reveal(r.path, r.side, r.line, r.comment))
            backend.toast(qsTr("%1 is no longer changed on this branch").arg(r.path))
    }
    onEntryChanged: Qt.callLater(takeReveal)
    Component.onCompleted: Qt.callLater(takeReveal)
    Connections { target: bd.branch; function onLoadingChanged() { Qt.callLater(bd.takeReveal) } }
    Connections { target: Review; function onRevealRequested() { Qt.callLater(bd.takeReveal) } }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 10
            Layout.leftMargin: 8
            spacing: 6
            IconButton { objectName: "branchBack"; icon: "arrow-left"; tip: qsTr("All pull requests"); onClicked: bd.back() }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    text: qsTr("Changes on this chat's branch")
                    color: Ui.strong
                    font.pixelSize: Ui.fontLarge
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                    text: {
                        const e = bd.entry
                        if (!e) return bd.repo
                        const n = (e.commits || []).length
                        return [bd.repo, (e.base || qsTr("start")) + " ← " + e.branch, n === 1 ? qsTr("1 commit") : qsTr("%1 commits").arg(n)].join("  ·  ")
                    }
                }
            }
            IconButton { icon: "refresh-cw"; iconSize: 14; tip: qsTr("Read the branch again"); enabled: !!bd.branch && !bd.branch.loading; onClicked: bd.branch.load() }
            CloseButton { objectName: "branchClose"; onClicked: bd.closed() }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
        DiffFiles {
            id: files
            objectName: "branchFiles"
            Layout.fillWidth: true
            Layout.fillHeight: true
            repo: bd.repo
            commit: bd.entry ? bd.entry.head || "" : ""
            files: bd.entry ? bd.entry.files || [] : []
            truncated: !!bd.entry && !!bd.entry.truncated
            reviewable: true
            loading: !!bd.branch && bd.branch.loading
            error: bd.entry && bd.entry.error ? bd.entry.error : bd.branch ? bd.branch.error : ""
            onRetry: bd.branch.load()
        }
    }
}
