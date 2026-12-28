import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Shapes
import Switchboard

// The files waiting to go with the next message, above the composer's text: image
// thumbnails and file cards. Each uploads as soon as it's added and can be removed (x)
// until the message is sent.
Item {
    id: strip
    property string chatId: "" // each chat keeps its own files, uploaded to it
    property string holders: "/threads/" // where the server has such a chat
    property bool opensNew: false // "" is a chat made with its first file: they wait for adopt()
    signal needsChat()
    signal emptied() // its last file was removed (not sent)
    signal openImage(var items, int index) // the waiting pictures (by url), and the one clicked
    readonly property int count: files ? files.count : 0
    property int uploading: 0 // still on their way to the server
    property int failed: 0
    property var remarks: [] // what the server said of files here: [{name, note}]
    // what the server takes (GET /uploads/limits; an older server: 20 MB a file, 50 MB a message)
    readonly property int maxFiles: backend.uploadLimits.max_files || 10
    readonly property real maxSize: backend.uploadLimits.max_file || 20 * 1024 * 1024
    readonly property real maxTotal: backend.uploadLimits.max_message || 50 * 1024 * 1024
    readonly property bool chunked: !!backend.uploadLimits.chunked
    implicitHeight: count > 0 ? 72 : 0

    // one list of files per chat; uploads finish into the list they were added to
    Component { id: modelC; ListModel {} }
    property var models: ({})
    property var files: null
    property int seq: 0
    onChatIdChanged: show()
    Component.onCompleted: show()
    function show() {
        if (!models[chatId]) models[chatId] = modelC.createObject(strip)
        files = models[chatId]
        recount()
    }

    // the viewer, on the waiting pictures, from the one at url
    function openPictures(url) {
        const pics = []
        let at = 0
        for (let i = 0; i < files.count; i++) {
            const f = files.get(i)
            if (!f.image || f.error !== "") continue
            if (f.url === url) at = pics.length
            pics.push({ url: f.url, name: f.name, mime: f.mime })
        }
        openImage(pics, at)
    }

    function indexIn(m, uid) {
        for (let i = 0; i < m.count; i++)
            if (m.get(i).uid === uid) return i
        return -1
    }
    function holderOf(chat) { return chat === "" ? "" : holders + chat }
    function chatOf(m) {
        for (const id in models)
            if (models[id] === m) return id
        return ""
    }
    function recount() {
        let up = 0, bad = 0
        const said = []
        for (let i = 0; i < files.count; i++) {
            const f = files.get(i)
            if (f.error !== "") bad++
            else if (f.sha === "") up++
            else if (f.remark !== "") said.push({ name: f.name, note: f.remark })
        }
        remarks = said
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
        let total = f.size
        for (let i = 0; i < files.count; i++)
            if (files.get(i).error === "") total += files.get(i).size
        if (f.dir) error = qsTr("Folders can't be attached")
        else if (f.size > maxSize && !chunked) error = qsTr("This server takes files up to %1. Update the server to send larger ones.").arg(Ui.limitSize(maxSize))
        else if (f.size > maxSize) error = qsTr("Too large (max %1)").arg(Ui.limitSize(maxSize))
        else if (total > maxTotal) error = qsTr("Too much for one message (max %1 in all)").arg(Ui.limitSize(maxTotal))
        else if (f.size === 0) error = qsTr("The file is empty")
        const uid = ++seq
        files.append({ uid: uid, url: f.url, name: f.name, size: f.size, mime: f.mime || "", image: error === "" && Ui.isImage(f.mime),
                       progress: 0, sha: "", error: error, handle: 0, phase: "", sent: 0, eta: -1, remark: "" })
        if (error === "") {
            if (chatId === "" && opensNew) needsChat()
            else upload(files, uid)
        }
        recount()
        Qt.callLater(() => list.positionViewAtEnd())
    }
    function upload(m, uid) {
        const i = indexIn(m, uid)
        const holder = holderOf(chatOf(m))
        const h = backend.uploadAttachment(holderOf(chatOf(m)), m.get(i).url, m.get(i).name,
            (p, info) => {
                const j = indexIn(m, uid)
                if (j < 0) return
                m.setProperty(j, "progress", p)
                if (info) { // (a large file, in chunks: where it is, and how long it still takes)
                    m.setProperty(j, "phase", info.state)
                    m.setProperty(j, "sent", info.sent)
                    m.setProperty(j, "eta", info.eta)
                }
            },
            (err, ref) => {
                const j = indexIn(m, uid)
                if (j < 0) { // removed meanwhile: the server forgets it too
                    if (!err && ref) backend.deleteAttachment(holder, ref.sha)
                    return
                }
                m.setProperty(j, "handle", 0)
                if (err) m.setProperty(j, "error", err)
                else { m.setProperty(j, "sha", ref.sha); m.setProperty(j, "remark", ref.note || ""); m.setProperty(j, "progress", 1) }
                if (m === files) recount()
            })
        m.setProperty(i, "handle", h)
    }
    // removed: gone from the server at once (a file dropped by mistake)
    function remove(uid) {
        const i = indexIn(files, uid)
        if (i < 0) return
        const f = files.get(i)
        if (f.handle) backend.cancelUpload(f.handle)
        if (f.sha !== "") backend.deleteAttachment(holderOf(chatId), f.sha)
        files.remove(i)
        recount()
        if (files.count === 0) emptied()
    }
    // the new chat was made: what waited for it uploads to it
    function adopt(id) {
        const m = models[""]
        if (!m) return
        delete models[""]
        models[id] = m
        for (let i = 0; i < m.count; i++)
            if (m.get(i).sha === "" && m.get(i).error === "" && !m.get(i).handle) upload(m, m.get(i).uid)
    }
    function adoptFailed(error) {
        const m = models[""]
        for (let i = 0; m && i < m.count; i++)
            if (m.get(i).sha === "" && m.get(i).error === "") m.setProperty(i, "error", error)
        recount()
    }
    // a chat that is gone (the server drops what it had)
    function drop(chat) {
        const m = models[chat]
        if (!m) return
        for (let i = 0; i < m.count; i++)
            if (m.get(i).handle) backend.cancelUpload(m.get(i).handle)
        m.clear()
        if (m === files) recount()
        else { delete models[chat]; m.destroy() }
    }
    // after sending: the files are the message's now
    function clear() {
        files.clear()
        recount()
    }
    // what the message sends: the server's refs of the uploaded files
    function refs() {
        const out = []
        for (let i = 0; i < files.count; i++) {
            const f = files.get(i)
            if (f.sha !== "") out.push(f.remark === "" ? { sha: f.sha, name: f.name, mime: f.mime, size: f.size }
                                                 : { sha: f.sha, name: f.name, mime: f.mime, size: f.size, note: f.remark })
        }
        return out
    }
    // a message that failed to send gives its files back (already uploaded)
    // files given back (a send that failed), into a chat's list: the open one's by default
    function countFor(chat) { return models[chat] ? models[chat].count : 0 }
    function restore(refs) { restoreTo(refs, chatId) }
    function restoreTo(refs, chat) {
        if (!models[chat]) models[chat] = modelC.createObject(strip)
        const into = models[chat]
        for (let i = 0; i < refs.length; i++) {
            const r = refs[i]
            const image = Ui.isImage(r.mime)
            into.append({ uid: ++seq, url: image ? backend.blobUrl(r.sha) : "", name: r.name, size: r.size, mime: r.mime,
                           image: image, progress: 1, sha: r.sha, error: "", handle: 0, phase: "", sent: 0, eta: -1, remark: r.note || "" })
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
        // (displaced rows also finish an add that was cut short, or they would stay faded)
        displaced: Transition {
            NumberAnimation { properties: "x"; duration: Ui.normal; easing.type: Easing.OutCubic }
            NumberAnimation { property: "opacity"; to: 1; duration: Ui.normal }
            NumberAnimation { property: "scale"; to: 1; duration: Ui.normal }
        }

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
            required property string phase // a large file's: queued | sending | waiting | finishing ("" a small one)
            required property real sent
            required property real eta
            readonly property bool busy: sha === "" && error === ""
            // the line under its name while it goes, and once it's there
            readonly property string note: {
                if (error !== "") return error
                if (!busy) return Ui.isVideo(mime) ? qsTr("%1 · video").arg(Ui.fileSize(size)) : ""
                if (phase === "queued") return qsTr("Waiting")
                if (phase === "waiting") return qsTr("Waiting for the connection…")
                if (phase === "finishing") return qsTr("Finishing…")
                if (phase === "sending") {
                    const parts = [qsTr("Uploading… %1%").arg(Math.floor(progress * 100)), qsTr("%1 of %2").arg(Ui.fileSize(sent)).arg(Ui.fileSize(size))]
                    const left = Ui.timeLeft(eta)
                    if (left !== "") parts.push(left)
                    return parts.join(" · ")
                }
                return qsTr("Uploading… %1%").arg(Math.round(progress * 100))
            }
            readonly property bool picture: image && error === "" // (a failed one is a card too: its error under its name)
            readonly property bool hovered: tileHover.hovered
            width: picture ? 64 : chip.width
            height: 72
            HoverHandler { id: tileHover }

            // ---- an image: a cover-cropped thumbnail ----
            Rectangle {
                id: thumb
                visible: tile.picture
                y: 8
                width: 64; height: 64
                radius: Ui.cardCorner
                color: Ui.raised
                border.color: Ui.line
                RoundedImage {
                    id: pic
                    anchors.fill: parent
                    anchors.margins: 1
                    radius: Ui.thumbCorner
                    source: tile.image ? tile.url : ""
                    decodeWidth: 160
                    scale: tile.hovered ? 1.04 : 1
                    Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                }
                Spinner { anchors.centerIn: parent; size: 16; running: tile.image && pic.status === Image.Loading }
                Rectangle { // uploading: a veil with a filling ring
                    anchors.fill: parent
                    radius: Ui.cardCorner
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
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: strip.openPictures(tile.url) }
            }

            // ---- any other file: a card ----
            FileChip {
                id: chip
                visible: !tile.picture
                y: 8
                name: tile.name
                size: tile.size
                mime: tile.mime
                failed: tile.error !== ""
                progress: tile.busy ? tile.progress : -1
                note: tile.note
                // (a large file's line says more: room for it)
                width: tile.phase !== "" && tile.busy ? 330 : implicitWidth
                height: 64
            }

            Tip.shown: tile.hovered && !xHover.hovered && (tile.image || tile.error !== "")
            Tip.text: tile.error !== "" ? tile.error : tile.name + " · " + Ui.fileSize(tile.size)

            // ---- remove ----
            Rectangle {
                x: tile.width - 15
                y: 2
                width: 20; height: 20
                radius: height / 2
                color: xTap.pressed ? Qt.darker(Ui.bad, 1.2) : xHover.hovered ? Ui.bad : Ui.raised // (no press scale: it would move the release out of bounds)
                border.color: xHover.hovered ? Ui.bad : Ui.line
                opacity: tile.hovered || tile.error !== "" ? 1 : 0
                scale: tile.hovered || tile.error !== "" ? 1 : 0.6
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Icon { anchors.centerIn: parent; name: "x"; size: 12; color: xHover.hovered ? "white" : Ui.text }
                HoverHandler { id: xHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { id: xTap; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: strip.remove(tile.uid) }
            }
        }
    }
}
