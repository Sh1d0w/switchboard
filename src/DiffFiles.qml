import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Changed files and the selected one's diff: a pull request's Changes, or a branch's
// (BranchDetail). The files sit in a column beside the diff, above it when narrow. With
// reviewable, lines take comments for the chat Review is on, and its review bar shows.
Item {
    id: df
    property string repo: ""
    property string commit: ""       // the commit the diff ends at (new comments anchor to it)
    property var files: []           // [{path, old_path, added, removed, patch, omitted}]
    property bool truncated: false   // some files, or the end of the diff, are missing
    property bool reviewable: false
    property bool drafts: reviewable // (unsent comments can be sent or discarded once their request is merged, too)
    property bool loading: false
    property string error: ""
    property string emptyText: qsTr("No changed files.")
    property string note: ""         // a line above the files
    property string hostUrl: ""      // where a diff left out here can be read
    property string path: ""         // the file shown (kept by name while the files change)
    readonly property int fileIndex: {
        const i = files.findIndex(f => f.path === path)
        return i >= 0 ? i : Math.max(0, files.findIndex(f => !!f.patch)) // (first one there is something to read in)
    }
    readonly property var file: files[fileIndex] || null
    readonly property bool wide: width >= 860
    signal retry()

    readonly property var commentCounts: {
        const out = {}
        if (reviewable)
            for (const c of Review.comments) {
                const k = c.repo + "|" + c.path
                const o = out[k] || (out[k] = { total: 0, open: 0 })
                o.total++
                if (c.state !== "resolved") o.open++
            }
        return out
    }
    // Shows a line; false when the file isn't in the diff.
    function reveal(path, side, line, comment) {
        if (!files.some(f => f.path === path)) return false
        df.path = path
        Qt.callLater(diff.reveal, side, line, comment || "")
        return true
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 8
            visible: df.note !== "" && df.files.length > 0
            spacing: 8
            Icon { name: "info"; size: 14; color: Ui.muted }
            Text { objectName: "diffNote"; Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: df.note; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line; visible: df.note !== "" && df.files.length > 0 }

        ColumnLayout { // loading, failed or empty
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 48
            Layout.maximumWidth: 420
            visible: df.files.length === 0
            spacing: 12
            Spinner { Layout.alignment: Qt.AlignHCenter; running: visible; visible: df.loading; size: 18 }
            Icon { Layout.alignment: Qt.AlignHCenter; visible: !df.loading; name: df.error !== "" ? "triangle-alert" : "git-compare"; size: 28; color: df.error !== "" ? Ui.warn : Ui.muted }
            Text {
                objectName: "diffEmpty"
                Layout.fillWidth: true
                Layout.preferredWidth: 420
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: df.loading ? qsTr("Reading the changes…") : df.error !== "" ? df.error : df.emptyText
                color: Ui.muted
                font.pixelSize: Ui.fontBody
            }
            PrimaryButton { Layout.alignment: Qt.AlignHCenter; visible: !df.loading && df.error !== ""; quiet: true; icon: "refresh-cw"; text: qsTr("Try again"); onClicked: df.retry() }
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: df.files.length > 0
            columns: df.wide ? 2 : 1
            rowSpacing: 0
            columnSpacing: 0
            ChangedFileList {
                id: fileList
                objectName: "changedFiles"
                Layout.fillWidth: !df.wide
                Layout.preferredWidth: df.wide ? Math.max(260, Math.min(380, df.width * 0.28)) : -1
                Layout.fillHeight: df.wide
                Layout.preferredHeight: df.wide ? -1 : Math.min(contentHeight, 168)
                topMargin: df.wide ? 6 : 0
                files: df.files
                selected: df.fileIndex
                repo: df.repo
                counts: df.commentCounts
                onPicked: (index) => df.path = df.files[index].path
            }
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Rectangle { width: df.wide ? 1 : parent.width; height: df.wide ? parent.height : 1; color: Ui.line }
                RowLayout { // the file
                    id: head
                    x: df.wide ? 15 : 14
                    width: parent.width - 2 * x
                    height: 36
                    spacing: 10
                    Text {
                        objectName: "diffFile"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        text: !df.file ? "" : df.file.old_path && df.file.old_path !== df.file.path ? df.file.old_path + " → " + df.file.path : df.file.path
                        color: Ui.strong
                        font.family: Ui.mono
                        font.pixelSize: Ui.fontSmall + 1
                    }
                    Text { visible: !!df.file && df.file.added > 0; textFormat: Text.PlainText; text: df.file ? "+" + df.file.added : ""; color: Ui.ok; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1 }
                    Text { visible: !!df.file && df.file.removed > 0; textFormat: Text.PlainText; text: df.file ? "−" + df.file.removed : ""; color: Ui.bad; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1 }
                }
                Rectangle { anchors.top: head.bottom; width: parent.width; height: 1; color: Ui.line }
                DiffView {
                    id: diff
                    objectName: "diffView"
                    anchors.fill: parent
                    anchors.topMargin: head.height + 1
                    anchors.leftMargin: df.wide ? 1 : 0
                    repo: df.repo
                    commit: df.commit
                    file: df.file
                    truncated: df.truncated && df.fileIndex === df.files.length - 1
                    reviewable: df.reviewable
                    keepScroll: true
                    emptyText: {
                        switch (df.file ? df.file.omitted || "" : "") {
                        case "large": return qsTr("This file's diff is too large to show here.")
                        case "renamed": return qsTr("Renamed, nothing else changed.")
                        }
                        return qsTr("No text changes: a binary file or a mode change.")
                    }
                }
                PrimaryButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: head.height + 60
                    visible: df.hostUrl !== "" && !!df.file && df.file.omitted === "large"
                    quiet: true
                    trailingIcon: "external-link"
                    text: qsTr("Read it on GitHub/GitLab")
                    onClicked: backend.openLink(df.hostUrl)
                }
            }
        }
        Item { Layout.fillHeight: true; visible: df.files.length === 0 }
    }

    ReviewBar {
        objectName: "reviewBar"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        enabled: df.drafts
        shown: df.drafts && count > 0
        onShownChanged: if (!shown && Ui.within(this, Window.activeFocusItem)) diff.takeKeys() // (sent or discarded)
        onJumpTo: (c) => { if (c.repo !== df.repo || !df.reveal(c.path, c.side, c.line_end, c.id)) backend.toast(qsTr("That comment is on %1: %2").arg(c.repo).arg(c.path)) }
    }
}
