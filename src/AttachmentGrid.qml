import QtQuick
import QtQuick.Controls

// The files of a message in the transcript: images as a tidy grid (click for full size, the
// viewer then steps through this message's pictures), other files as cards (click to open or
// save). Aligned to the right, like the bubble (or to the left, for an agent's files: alignLeft).
// labelled: each picture carries its caption under it (an agent's description of it), at most
// two to a row so the text stays readable. A lone picture is a thumbnail, 240 px on its long side.
// Videos play in place (VideoPlayer, a tap starts it), one under the other, captions under them;
// their Enlarge opens the viewer (openImage, with the video alone) and Download saves (saveImage).
// Documents with a preview (a PDF, Word or PowerPoint file the server made pages of) are cards
// with their first page (DocumentCard); a click opens the page viewer.
// Hovering a picture shows a Download button in its corner: its original file (saveImage).
Column {
    id: grid
    property var items: []
    property real maxWidth: 480
    property bool alignLeft: false
    property bool labelled: false
    signal openImage(var items, int index) // (the pictures, and the one clicked)
    signal openDocument(var doc)           // (DocumentCard.documentInfo())
    property bool agentFiles: labelled     // an agent's files (an agent's path for comments), not the user's uploads
    signal saveImage(var item) // (a picture's download: Main's ImageSaver)
    // the message's text: a video review's notes file (review-<id>-vN.sbnotes.json, sent from
    // a video viewer) is a chip "3 changes · version 3" that opens the viewer at that version,
    // read from the text's first line, "Review of [title](artifact:id) vN: K changes"
    property string messageText: ""
    readonly property var review: {
        const m = /^Review of \[[^\n]*\]\(artifact:(ar_[0-9a-f]+)\) v(\d+): (\d+) changes?$/m.exec(messageText.split("\n")[0] || "")
        return m ? { id: m[1], version: Number(m[2]), count: Number(m[3]) } : null
    }
    function isNotes(a) {
        return !!review && /^review-[A-Za-z0-9]{1,8}-v\d+\.sbnotes\.json$/.test(a.name || "") && a.name.indexOf("-v" + review.version + ".") > 0
    }
    spacing: 6

    readonly property var images: items.filter((a) => Ui.isImage(a.mime))
    readonly property var videos: items.filter((a) => Ui.isVideo(a.mime))
    // (a server that makes previews says so with each document's preview; an older one: chips)
    readonly property var docs: items.filter((a) => !Ui.isImage(a.mime) && !Ui.isVideo(a.mime) && !!a.preview && typeof a.preview === "object")
    readonly property var others: items.filter((a) => !Ui.isImage(a.mime) && !Ui.isVideo(a.mime) && !(!!a.preview && typeof a.preview === "object"))
    readonly property bool single: images.length === 1
    readonly property int cols: images.length <= 1 ? 1 : labelled || images.length === 2 || images.length === 4 ? 2 : 3
    readonly property real thumb: Math.min(240, maxWidth) // a lone picture's long side
    readonly property real tile: single ? thumb : Math.min(cols === 2 ? 160 : 124, (maxWidth - (cols - 1) * 6) / cols)

    Grid {
        anchors.right: grid.alignLeft ? undefined : parent.right
        visible: grid.images.length > 0
        columns: grid.cols
        spacing: 6
        verticalItemAlignment: Grid.AlignTop // (uneven captions don't stagger the tiles)
        Repeater {
            model: grid.images
            delegate: Column {
                id: cellBox
                required property var modelData
                required property int index
                readonly property string caption: grid.labelled ? (modelData.caption || "") : ""
                spacing: 4
                Rectangle {
                    id: cell
                    objectName: "attachmentTile"
                    readonly property string url: backend.blobUrl(cellBox.modelData.sha)
                    // a lone picture keeps its shape (within reason, the rest cropped) inside a
                    // thumb x thumb box; several are squares. The shape is known before it loads
                    // (its size comes with the attachment, or from an earlier showing), so the
                    // row doesn't change height when it does.
                    readonly property var known: cellBox.modelData.w > 0 ? [cellBox.modelData.w, cellBox.modelData.h] : Ui.imageSize(cellBox.modelData.sha)
                    readonly property real aspect: Math.max(0.4, Math.min(3, known[0] > 0 ? known[1] / known[0] : pic.aspect > 0 ? pic.aspect : 0.66))
                    width: grid.single ? (aspect > 1 ? grid.thumb / aspect : grid.thumb) : grid.tile
                    height: grid.single ? (aspect > 1 ? grid.thumb : grid.thumb * aspect) : width
                    radius: 14
                    color: Ui.surface
                    border.color: Ui.line
                    RoundedImage {
                        id: pic
                        anchors.fill: parent
                        radius: 14
                        source: cell.url
                        decodeWidth: grid.single ? 2 * grid.thumb : 400
                        onStatusChanged: if (status === Image.Ready && !(cellBox.modelData.w > 0)) Ui.imageSize(cellBox.modelData.sha, pictureWidth, pictureHeight)
                    }
                    Spinner { anchors.centerIn: parent; size: 16; running: pic.status === Image.Loading }
                    Text {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        visible: pic.status === Image.Error
                        text: cellBox.modelData.name
                        width: parent.width - 16
                        elide: Text.ElideMiddle
                        horizontalAlignment: Text.AlignHCenter
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                    Rectangle { // hover wash
                        anchors.fill: parent
                        radius: 14
                        color: "white"
                        opacity: cellHover.hovered ? 0.07 : 0
                        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                    }
                    scale: cellTap.pressed && !dl.under(cellTap.point.position) ? 0.98 : 1
                    Behavior on scale { NumberAnimation { duration: Ui.fast } }
                    HoverHandler { id: cellHover; cursorShape: Qt.PointingHandCursor }
                    // (a click on Download is the button's, not the viewer's)
                    TapHandler { id: cellTap; onTapped: (point) => { if (!dl.under(point.position)) grid.openImage(grid.images, cellBox.index) } }
                    Rectangle { // Download, on hover: over the picture, whatever the theme
                        id: dl
                        objectName: "attachmentDownload"
                        readonly property bool shown: visible && cellHover.hovered
                        // whether a point (in the tile's coordinates) is on the button, as shown
                        function under(p) { return shown && contains(mapFromItem(cell, p.x, p.y)) }
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.margins: 6
                        width: 28; height: 28; radius: 14
                        // (only a picture the server has, as the viewer's button)
                        visible: cell.width >= 64 && pic.status !== Image.Error && !!cellBox.modelData.sha
                        opacity: shown ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                        color: Qt.rgba(0, 0, 0, dlHover.hovered ? 0.72 : 0.55)
                        Icon { anchors.centerIn: parent; name: "download"; size: 15; color: "white" }
                        HoverHandler { id: dlHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { enabled: dl.shown; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: grid.saveImage(cellBox.modelData) }
                        ToolTip.visible: dlHover.hovered
                        ToolTip.text: qsTr("Download")
                        ToolTip.delay: 500
                        // (a screen reader reaches it without the hover, and says which picture)
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Download %1").arg(cellBox.modelData.name || qsTr("picture"))
                        Accessible.onPressAction: grid.saveImage(cellBox.modelData)
                    }
                }
                Text { // what the agent said this picture shows
                    objectName: "attachmentCaption"
                    visible: cellBox.caption !== ""
                    textFormat: Text.PlainText
                    text: cellBox.caption
                    // a lone thumbnail may be narrow (a tall picture): its caption gets the
                    // thumbnail's full box at least
                    width: grid.single ? Math.max(cell.width, Math.min(grid.maxWidth, 2 * grid.thumb)) : cell.width
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    horizontalAlignment: grid.alignLeft ? Text.AlignLeft : Text.AlignRight
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
        }
    }

    Repeater {
        model: grid.videos
        delegate: Column {
            id: vidBox
            required property var modelData
            readonly property string caption: grid.labelled ? (modelData.caption || "") : ""
            anchors.right: grid.alignLeft ? undefined : parent.right
            spacing: 4
            VideoPlayer {
                id: vp
                sha: vidBox.modelData.sha
                name: vidBox.modelData.name
                mime: vidBox.modelData.mime
                poster: vidBox.modelData.poster || null
                maxWidth: grid.maxWidth
                anchors.right: grid.alignLeft ? undefined : parent.right
                onEnlargeRequested: (v) => grid.openImage([Object.assign({ caption: vidBox.caption }, v)], 0)
                onDownloadRequested: (v) => grid.saveImage(v)
            }
            Text {
                visible: vidBox.caption !== ""
                width: vp.width
                textFormat: Text.PlainText
                text: vidBox.caption
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
                maximumLineCount: 4
                elide: Text.ElideRight
            }
        }
    }

    Flow { // documents: their first page, side by side, wrapping
        anchors.right: grid.alignLeft ? undefined : parent.right
        visible: grid.docs.length > 0
        spacing: 6
        width: {
            let w = 0
            for (let i = 0; i < children.length; i++)
                if (children[i].width > 0) w += children[i].width + spacing
            return Math.min(grid.maxWidth, Math.max(0, w - spacing))
        }
        Repeater {
            model: grid.docs
            delegate: DocumentCard {
                required property var modelData
                file: Object.assign({}, modelData, { agentFile: grid.agentFiles })
                maxWidth: Math.min(260, grid.maxWidth)
                onOpenDocument: (doc) => grid.openDocument(doc)
            }
        }
    }

    Flow { // cards side by side, wrapping within the column, as wide as they need
        id: cards
        anchors.right: grid.alignLeft ? undefined : parent.right
        visible: grid.others.length > 0
        spacing: 6
        width: {
            let w = 0
            for (let i = 0; i < children.length; i++)
                if (children[i].width > 0) w += children[i].width + spacing
            return Math.min(grid.maxWidth, Math.max(0, w - spacing))
        }
        Repeater {
            model: grid.others
            delegate: FileChip {
                required property var modelData
                readonly property bool notes: grid.isNotes(modelData)
                objectName: notes ? "videoNotesChip" : ""
                name: notes ? qsTr("%n change(s) · version %1", "", grid.review.count).arg(grid.review.version) : modelData.name
                size: modelData.size
                mime: notes ? "video/mp4" : modelData.mime // (the film badge)
                note: notes ? qsTr("Video review · open") : ""
                clickable: true
                onClicked: notes ? backend.openArtifact(grid.review.id, grid.review.version, false, true) : backend.openBlob(modelData.sha, modelData.name)
            }
        }
    }
}
