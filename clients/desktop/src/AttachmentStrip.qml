import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

// The files waiting to go with the next message, above the composer's text: image
// thumbnails and file cards. Each uploads as soon as it's added and can be removed (✕)
// until the message is sent.
Item {
    id: strip
    signal openImage(string url)
    readonly property int count: files.count
    property int uploading: 0 // still on their way to the server
    property int failed: 0
    readonly property int maxFiles: 10
    readonly property real maxSize: 20 * 1024 * 1024
    implicitHeight: count > 0 ? 72 : 0

    ListModel { id: files }
    property int seq: 0

    function isImage(mime) {
        return ["image/png", "image/jpeg", "image/gif", "image/webp", "image/bmp", "image/svg+xml"].indexOf(String(mime).split(";")[0]) >= 0
    }
    function indexOf(uid) {
        for (let i = 0; i < files.count; i++)
            if (files.get(i).uid === uid) return i
        return -1
    }
    function recount() {
        let up = 0, bad = 0
        for (let i = 0; i < files.count; i++) {
            const f = files.get(i)
            if (f.error !== "") bad++
            else if (f.sha === "") up++
        }
        failed = bad // first: a send waiting for the uploads checks it
        uploading = up
    }

    // urls: local file URLs (a drop, the file dialog)
    function addUrls(urls) {
        for (let i = 0; i < urls.length; i++)
            add(backend.localFile(String(urls[i])))
    }
    // Ctrl+V: true when the clipboard held an image or files (they're attached then)
    function paste() {
        const got = backend.pasteFiles()
        for (let i = 0; i < got.length; i++) add(got[i])
        return got.length > 0
    }
    function add(f) {
        if (!f || !f.exists) return
        if (files.count >= maxFiles) {
            backend.toast(qsTr("Up to %1 files a message").arg(maxFiles))
            return
        }
        for (let i = 0; i < files.count; i++) // the same file twice
            if (files.get(i).url === f.url && f.url !== "") return
        let error = ""
        if (f.dir) error = qsTr("Folders can't be attached")
        else if (f.size > maxSize) error = qsTr("Too large (max 20 MB)")
        else if (f.size === 0) error = qsTr("The file is empty")
        const uid = ++seq
        files.append({ uid: uid, url: f.url, name: f.name, size: f.size, mime: f.mime || "", image: error === "" && isImage(f.mime),
                       progress: 0, sha: "", error: error, handle: 0 })
        if (error === "") upload(uid)
        recount()
        Qt.callLater(() => list.positionViewAtEnd())
    }
    function upload(uid) {
        const i = indexOf(uid)
        const h = backend.uploadAttachment(files.get(i).url, files.get(i).name,
            (p) => { const j = indexOf(uid); if (j >= 0) files.setProperty(j, "progress", p) },
            (err, ref) => {
                const j = indexOf(uid)
                if (j < 0) return
                files.setProperty(j, "handle", 0)
                if (err) files.setProperty(j, "error", err)
                else { files.setProperty(j, "sha", ref.sha); files.setProperty(j, "progress", 1) }
                recount()
            })
        files.setProperty(i, "handle", h)
    }
    function remove(uid) {
        const i = indexOf(uid)
        if (i < 0) return
        if (files.get(i).handle) backend.cancelUpload(files.get(i).handle)
        files.remove(i)
        recount()
    }
    function clear() {
        for (let i = 0; i < files.count; i++)
            if (files.get(i).handle) backend.cancelUpload(files.get(i).handle)
        files.clear()
        recount()
    }
    // what the message sends: the server's refs of the uploaded files
    function refs() {
        const out = []
        for (let i = 0; i < files.count; i++) {
            const f = files.get(i)
            if (f.sha !== "") out.push({ sha: f.sha, name: f.name, mime: f.mime, size: f.size })
        }
        return out
    }
    // a message that failed to send gives its files back (already uploaded)
    function restore(refs) {
        for (let i = 0; i < refs.length; i++) {
            const r = refs[i]
            const image = isImage(r.mime)
            files.append({ uid: ++seq, url: image ? backend.blobUrl(r.sha) : "", name: r.name, size: r.size, mime: r.mime,
                           image: image, progress: 1, sha: r.sha, error: "", handle: 0 })
        }
        recount()
    }

    ListView {
        id: list
        anchors.fill: parent
        orientation: ListView.Horizontal
        spacing: 10
        rightMargin: 10
        clip: true
        interactive: contentWidth > width
        boundsBehavior: Flickable.StopAtBounds
        model: files
        ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded; height: 4 }

        add: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.normal }
                NumberAnimation { property: "scale"; from: 0.6; to: 1; duration: Ui.slow; easing.type: Easing.OutBack }
            }
        }
        remove: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast }
                NumberAnimation { property: "scale"; to: 0.6; duration: Ui.normal; easing.type: Easing.InCubic }
            }
        }
        displaced: Transition { NumberAnimation { properties: "x"; duration: Ui.normal; easing.type: Easing.OutCubic } }

        delegate: Item {
            id: tile
            required property int uid
            required property string url
            required property string name
            required property real size
            required property string mime
            required property bool image
            required property real progress
            required property string sha
            required property string error
            readonly property bool busy: sha === "" && error === ""
            readonly property bool hovered: tileHover.hovered
            width: image ? 64 : chip.width
            height: 72
            HoverHandler { id: tileHover }

            // ---- an image: a cover-cropped thumbnail ----
            Rectangle {
                id: thumb
                visible: tile.image
                y: 8
                width: 64; height: 64
                radius: 12
                color: Ui.raised
                border.color: tile.error !== "" ? Ui.bad : Ui.line
                RoundedImage {
                    id: pic
                    anchors.fill: parent
                    anchors.margins: 1
                    radius: 11
                    source: tile.image ? tile.url : ""
                    decodeWidth: 160
                    scale: tile.hovered ? 1.04 : 1
                    Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                }
                Spinner { anchors.centerIn: parent; size: 16; running: tile.image && pic.status === Image.Loading }
                Rectangle { // uploading: a veil with a filling ring
                    anchors.fill: parent
                    radius: 12
                    color: Qt.rgba(0, 0, 0, 0.45)
                    opacity: tile.busy ? 1 : 0
                    visible: opacity > 0
                    Behavior on opacity { NumberAnimation { duration: Ui.slow } }
                    Shape {
                        anchors.centerIn: parent
                        width: 26; height: 26
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: Qt.rgba(1, 1, 1, 0.25); strokeWidth: 3; fillColor: "transparent"
                            PathAngleArc { centerX: 13; centerY: 13; radiusX: 11; radiusY: 11; startAngle: 0; sweepAngle: 360 }
                        }
                        ShapePath {
                            strokeColor: "white"; strokeWidth: 3; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                            PathAngleArc {
                                centerX: 13; centerY: 13; radiusX: 11; radiusY: 11; startAngle: -90
                                sweepAngle: Math.max(8, 360 * tile.progress)
                                Behavior on sweepAngle { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                            }
                        }
                    }
                }
                Rectangle { // failed
                    anchors.fill: parent
                    radius: 12
                    visible: tile.error !== ""
                    color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.45)
                    Text { textFormat: Text.PlainText; anchors.centerIn: parent; text: "!"; color: "white"; font.pixelSize: 20; font.bold: true }
                }
                HoverHandler { cursorShape: tile.error === "" ? Qt.PointingHandCursor : Qt.ArrowCursor }
                TapHandler { enabled: tile.error === ""; onTapped: strip.openImage(tile.url) }
            }

            // ---- any other file: a card ----
            FileChip {
                id: chip
                visible: !tile.image
                y: 8
                name: tile.name
                size: tile.size
                mime: tile.mime
                failed: tile.error !== ""
                progress: tile.busy ? tile.progress : -1
                note: tile.error !== "" ? tile.error : tile.busy ? qsTr("Uploading… %1%").arg(Math.round(tile.progress * 100)) : ""
                height: 64
            }

            ToolTip.visible: tile.hovered && (tile.image || tile.error !== "")
            ToolTip.delay: 500
            ToolTip.text: tile.error !== "" ? tile.name + " — " + tile.error : tile.name + " · " + Ui.fileSize(tile.size)

            // ---- ✕ ----
            Rectangle {
                x: tile.width - 15
                y: 2
                width: 20; height: 20
                radius: 10
                color: xHover.hovered ? Ui.bad : Ui.raised
                border.color: xHover.hovered ? Ui.bad : Ui.line
                opacity: tile.hovered || tile.error !== "" ? 1 : 0
                scale: tile.hovered || tile.error !== "" ? (xTap.pressed ? 0.85 : 1) : 0.6
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Text {
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                    text: "✕"
                    color: xHover.hovered ? "white" : Ui.text
                    font.pixelSize: 10
                    font.bold: true
                }
                HoverHandler { id: xHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { id: xTap; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: strip.remove(tile.uid) }
            }
        }
    }
}
