import QtQuick

// The files of a message in the transcript: images as a tidy grid (click for full size),
// other files as cards (click to open or save). Aligned to the right, like the bubble (or to
// the left, for an agent's files: alignLeft).
Column {
    id: grid
    property var items: []
    property real maxWidth: 480
    property bool alignLeft: false
    signal openImage(string url)
    spacing: 6

    readonly property var images: items.filter((a) => Ui.isImage(a.mime))
    readonly property var others: items.filter((a) => !Ui.isImage(a.mime))
    readonly property int cols: images.length <= 1 ? 1 : images.length === 2 || images.length === 4 ? 2 : 3
    readonly property real tile: images.length === 1 ? Math.min(300, maxWidth)
                                                      : Math.min(cols === 2 ? 160 : 124, (maxWidth - (cols - 1) * 6) / cols)

    Grid {
        anchors.right: grid.alignLeft ? undefined : parent.right
        visible: grid.images.length > 0
        columns: grid.cols
        spacing: 6
        Repeater {
            model: grid.images
            delegate: Rectangle {
                id: cell
                required property var modelData
                readonly property string url: backend.blobUrl(modelData.sha)
                width: grid.tile
                // one image keeps its shape (within reason); several are squares. The shape is
                // known before it loads (its size comes with the attachment, or from an earlier
                // showing), so the row doesn't change height when it does.
                readonly property var known: modelData.w > 0 ? [modelData.w, modelData.h] : Ui.imageSize(modelData.sha)
                readonly property real aspect: pic.aspect > 0 ? pic.aspect : known[0] > 0 ? known[1] / known[0] : 0.66
                height: grid.images.length === 1 ? Math.max(90, Math.min(340, width * aspect)) : width
                radius: 14
                color: Ui.surface
                border.color: Ui.line
                RoundedImage {
                    id: pic
                    anchors.fill: parent
                    radius: 14
                    source: cell.url
                    decodeWidth: grid.images.length === 1 ? 900 : 400
                }
                Spinner { anchors.centerIn: parent; size: 16; running: pic.status === Image.Loading }
                Text {
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                    visible: pic.status === Image.Error
                    text: cell.modelData.name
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
                scale: cellTap.pressed ? 0.98 : 1
                Behavior on scale { NumberAnimation { duration: Ui.fast } }
                HoverHandler { id: cellHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { id: cellTap; onTapped: grid.openImage(cell.url) }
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
                name: modelData.name
                size: modelData.size
                mime: modelData.mime
                clickable: true
                onClicked: backend.openBlob(modelData.sha, modelData.name)
            }
        }
    }
}
