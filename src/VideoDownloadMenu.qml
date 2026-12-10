import QtQuick
import QtQuick.Controls

// The video viewer's download menu (the artifact panel's, 250 px): the full-quality file, then
// the captions, then the frame on screen as a PNG. Only the newest version keeps its full-quality
// file (switchboard-core: docs/site/reference/client-contract.md, "Video artifacts"): an older
// one says so in a row of its own and offers its preview copy instead. Files save into Downloads
// as they arrive (Backend::download, never whole in memory); a toast says where.
Popup {
    id: menu
    objectName: "videoDownloadMenu"
    required property var viewer
    width: 250
    padding: 6
    focus: true // (its Esc closes it, not the viewer under it)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { radius: Math.max(Ui.radius, 8); color: Ui.raised; border.color: Ui.line }

    readonly property var man: viewer.man
    readonly property var rows: {
        const out = []
        if (!man)
            return out
        const v = viewer.ver
        const named = (ext) => backend.artifactFileName(viewer.art.title || "video", ext, v < viewer.latest ? v : 0)
        if (viewer.fileKept) {
            out.push({ key: "file", icon: "film", label: qsTr("Video (%1)").arg(Ui.fileSize(man.file.size || 0)),
                       sha: man.file.sha, name: named("mp4") })
        } else {
            out.push({ key: "gone", icon: "circle-alert", label: qsTr("Full-quality file no longer kept"), disabled: true })
            const r = man.review || {}
            const p = Math.min(r.width || 0, r.height || 0)
            out.push({ key: "review", icon: "film", label: p > 0 ? qsTr("Preview copy (%1p, %2)").arg(p).arg(Ui.fileSize(r.size || 0))
                                                                   : qsTr("Preview copy (%1)").arg(Ui.fileSize(r.size || 0)),
                       sha: r.sha, name: backend.artifactFileName((viewer.art.title || "video") + " preview", "mp4", v < viewer.latest ? v : 0) })
        }
        for (const c of (man.captions || []))
            if (c && c.sha)
                out.push({ key: "captions", icon: "file-text", label: (man.captions.length > 1 && c.lang ? qsTr("Captions, %1 (.srt)").arg(c.lang) : qsTr("Captions (.srt)")),
                           sha: c.sha, name: c.name || named("srt") })
        out.push({ key: "frame", icon: "image", label: qsTr("This frame (.png)"), disabled: viewer.previewUrl === "" })
        return out
    }

    function save(row) {
        close()
        const say = (msg, action, run) => viewer.opened ? viewer.toast.show(msg, action, run) : backend.toast(msg)
        if (row.key === "frame") {
            const t = Ui.videoClock(viewer.stage.frame / viewer.fps).replace(/:/g, "-")
            const file = backend.downloadPath(backend.artifactFileName((viewer.art.title || "video") + " " + t, "png", 0))
            const err = backend.saveVideoFrame(viewer.stage.sink, file)
            const name = decodeURIComponent(file.slice(file.lastIndexOf("/") + 1))
            if (err) say(qsTr("Not saved: %1").arg(err))
            else say(qsTr("Saved %1 to Downloads").arg(name), qsTr("Show in folder"), () => backend.showInFolder(file))
            return
        }
        const file = backend.downloadPath(row.name)
        const name = decodeURIComponent(file.slice(file.lastIndexOf("/") + 1))
        say(qsTr("Downloading %1…").arg(name))
        backend.download("/blobs/" + row.sha, file, null, (err, saved) => {
            if (err) say(qsTr("Not saved: %1").arg(err))
            else say(qsTr("Saved %1 to Downloads").arg(name), qsTr("Show in folder"), () => backend.showInFolder(saved))
        })
    }

    contentItem: Column {
        spacing: 2
        Repeater {
            model: menu.rows
            Rectangle {
                id: item
                required property var modelData
                required property int index
                readonly property bool off: !!modelData.disabled
                objectName: "videoDownload_" + modelData.key
                width: menu.availableWidth
                height: 32
                radius: Math.max(Ui.smallRadius, 5)
                color: ih.hovered && !off ? Ui.selection : "transparent"
                Accessible.role: Accessible.MenuItem
                Accessible.name: modelData.label
                Accessible.onPressAction: if (!off) menu.save(modelData)
                HoverHandler { id: ih; cursorShape: item.off ? Qt.ArrowCursor : Qt.PointingHandCursor }
                TapHandler { enabled: !item.off; onTapped: menu.save(item.modelData) }
                Rectangle { // (the frame is set apart)
                    visible: item.modelData.key === "frame" && item.index > 0
                    width: parent.width; height: 1; y: -1
                    color: Ui.line
                }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 10
                    width: parent.width - 20
                    spacing: 10
                    Icon { name: item.modelData.icon; size: 14; color: item.modelData.key === "gone" ? Ui.ink(Ui.warn) : Ui.muted; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 24
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: item.modelData.label
                        color: item.off ? Ui.muted : Ui.strong
                        font.pixelSize: Ui.fontSmall + 1
                    }
                }
            }
        }
        Text { // why an older version has no full-quality file
            visible: !menu.viewer.fileKept && !!menu.man
            width: menu.availableWidth
            leftPadding: 10; rightPadding: 10; topPadding: 4; bottomPadding: 4
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: qsTr("Only the newest version keeps its full-quality file. Older versions keep their preview.")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
        }
    }
}
