import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A push or PR approval's changes: the staged commit's own diff, as the server will publish
// it on approval (GET /inbox/{id}/diff, read from its host-only stage copy, not the agent's
// mirror). Folded until asked for; loaded on the first unfold, reloaded on request. The
// files and patch use the pull request's pieces (ChangedFileList, DiffView, read only). All
// of it is agent-written: plain text only.
ColumnLayout {
    id: sd
    property string itemId: ""
    property string commit: ""      // the commit the card names: the diff must be of it
    property bool open: false
    property bool loading: false
    property bool loaded: false
    property string error: ""
    property var diff: null         // {repo, branch, base, head, commits, files, truncated}
    property int fileIndex: 0
    property int gen: 0
    readonly property var files: diff ? diff.files : []
    readonly property var file: files[fileIndex] || null
    readonly property int added: files.reduce((n, f) => n + Math.max(0, f.added), 0)
    readonly property int removed: files.reduce((n, f) => n + Math.max(0, f.removed), 0)
    spacing: 6

    function load() {
        if (!itemId) return
        const g = ++gen
        loading = true
        backend.approvalDiff(itemId, commit, (err, data) => sd.apply(g, err, data))
    }
    function apply(g, err, data) { // (tests call it with an answer of their own)
        if (g !== gen) return
        loading = false
        loaded = true
        error = err || (data && data.error) || ""
        diff = error ? null : data
        fileIndex = 0
    }
    function toggle() {
        open = !open
        if (open && !loaded && !loading) load()
    }
    onItemIdChanged: { ++gen; diff = null; loaded = false; loading = false; error = ""; if (open) load() }
    onCommitChanged: if (loaded) load()

    RowLayout {
        spacing: 6
        Item {
            implicitWidth: toggleRow.implicitWidth
            implicitHeight: toggleRow.implicitHeight
            RowLayout {
                id: toggleRow
                spacing: 4
                Icon { name: sd.open ? "chevron-down" : "chevron-right"; size: 14; color: Ui.link }
                Text {
                    textFormat: Text.PlainText
                    text: sd.open ? qsTr("Hide changes") : qsTr("Show changes")
                    color: Ui.link
                    font.pixelSize: Ui.fontSmall + 1
                }
            }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: sd.toggle() }
            KeyPress { inset: false; onPressed: sd.toggle() }
        }
        Spinner { running: sd.loading; size: 12; visible: sd.loading }
        IconButton { visible: sd.open && !sd.loading; icon: "refresh-cw"; tip: qsTr("Reload the changes"); onClicked: sd.load() }
    }

    Text { // why there's nothing to show
        Layout.fillWidth: true
        visible: sd.open && sd.loaded && !sd.loading && sd.error !== ""
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: sd.error
        color: Ui.bad
        font.pixelSize: Ui.fontSmall + 1
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: sd.open && sd.diff !== null
        spacing: 6
        Text { // N files, +A −R · against what
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: !sd.diff ? "" : sd.files.length === 0 ? qsTr("No changes compared with %1.").arg(sd.diff.base || qsTr("the default branch"))
                : qsTr("%n files", "", sd.files.length) + qsTr(", +%1 −%2 · compared with %3").arg(sd.added).arg(sd.removed).arg(sd.diff.base || qsTr("the default branch"))
            color: Ui.text
            font.pixelSize: Ui.fontSmall + 1
        }
        Text { // the commits it publishes
            Layout.fillWidth: true
            visible: !!sd.diff && sd.diff.commits.length > 0
            textFormat: Text.PlainText
            text: sd.diff ? sd.diff.commits.join("\n") : ""
            maximumLineCount: 12
            elide: Text.ElideRight
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            font.family: Ui.mono
        }
        Rectangle {
            Layout.fillWidth: true
            visible: sd.files.length > 0
            implicitHeight: col.implicitHeight
            radius: Ui.radius
            color: Ui.surface
            border.color: Ui.line
            clip: true
            ColumnLayout {
                id: col
                width: parent.width
                spacing: 0
                ChangedFileList {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(implicitHeight, 140)
                    Layout.topMargin: 4
                    files: sd.files
                    selected: sd.fileIndex
                    onPicked: (index) => sd.fileIndex = index
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line }
                DiffView {
                    objectName: "stagedDiffView"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 320
                    reviewable: false
                    repo: sd.diff ? sd.diff.repo : ""
                    commit: sd.diff ? sd.diff.head : ""
                    file: sd.file
                    truncated: !!(sd.diff && sd.diff.truncated)
                }
            }
        }
    }
}
