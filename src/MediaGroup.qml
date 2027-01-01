import QtQuick
import QtQuick.Controls
import Switchboard

// A run of the agent's pictures and videos (ChatModel merges consecutive media events into one
// row): uniform square tiles, cover-cropped, as many columns as the room allows (never below
// two), at most `cap` of them and a "+N" tile for the rest. A tile's click opens the viewer on
// the one tapped (openImage, with the run's whole list — the viewer steps through pictures and
// videos mixed); "+N" opens it on the first hidden one. The tiles are the picture grid's (a
// hover wash and a Download corner, a press scales it, a spinner while a picture loads); a
// video is its poster with a play disc, a film icon when the server made none — nothing of a
// video is fetched until a tap opens it (switchboard-core: client-contract.md, "Video waits for
// a tap"). Captions live in the viewer, not here.
Item {
    id: group
    property var items: [] // the run's media events: [{sha, name, mime, size, caption, w, h, poster}]
    property real maxWidth: 480
    property int cap: 8
    signal openImage(var items, int index) // (the run's items, and the one tapped)
    signal saveImage(var item) // (a tile's Download: Main's ImageSaver)
    objectName: "mediaGroup"

    readonly property real side: 148
    readonly property int cols: Math.max(2, Math.min(5, Math.floor((maxWidth + 6) / (side + 6))))
    readonly property real tile: Math.min(side, (maxWidth - (cols - 1) * 6) / cols)
    readonly property var shown: items.slice(0, cap)
    readonly property int hidden: items.length - shown.length
    implicitHeight: grid.height

    Grid {
        id: grid
        columns: group.cols
        spacing: 6
        Repeater {
            model: group.shown
            delegate: Rectangle {
                id: cell
                objectName: "mediaGroupTile"
                required property var modelData
                required property int index
                readonly property bool video: Ui.isVideo(modelData.mime)
                readonly property string posterSha: video && modelData.poster && /^[0-9a-f]{64}$/.test(String(modelData.poster.sha || "")) ? String(modelData.poster.sha) : ""
                width: group.tile
                height: group.tile
                radius: Ui.cardCorner
                color: Ui.surface
                border.color: Ui.line
                RoundedImage {
                    id: pic
                    anchors.fill: parent
                    radius: Ui.cardCorner
                    visible: !cell.video || (cell.posterSha !== "" && pic.status !== Image.Error)
                    source: cell.video ? (cell.posterSha !== "" ? backend.posterUrl(cell.posterSha) : "") : backend.pictureUrl(cell.modelData.sha)
                    decodeWidth: Ui.tileDecode
                }
                Rectangle { // a video's play disc, over its poster (the film icon below stands in when there is none)
                    objectName: "mediaGroupDisc"
                    anchors.centerIn: parent
                    visible: cell.video && cell.posterSha !== "" && pic.status !== Image.Error
                    width: 36; height: 36; radius: height / 2
                    color: Qt.rgba(0, 0, 0, 0.55)
                    Icon { anchors.centerIn: parent; anchors.horizontalCenterOffset: 2; name: "play"; size: 16; color: "white" }
                }
                Icon { // no poster (or it wouldn't load): a film icon on the surface — it still opens
                    objectName: "mediaGroupFilm"
                    anchors.centerIn: parent
                    visible: cell.video && (cell.posterSha === "" || pic.status === Image.Error)
                    name: "film"
                    size: 26
                    color: Ui.muted
                }
                Spinner { anchors.centerIn: parent; size: 16; running: !cell.video && pic.status === Image.Loading }
                Text { // (a picture that wouldn't load says its name)
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                    visible: !cell.video && pic.status === Image.Error
                    text: cell.modelData.name
                    width: parent.width - 16
                    elide: Text.ElideMiddle
                    horizontalAlignment: Text.AlignHCenter
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
                Rectangle { // hover wash
                    anchors.fill: parent
                    radius: Ui.cardCorner
                    color: "white"
                    opacity: cellHover.hovered ? 0.07 : 0
                    Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                }
                scale: cellTap.pressed && !dl.under(cellTap.point.position) ? 0.98 : 1
                Behavior on scale { NumberAnimation { duration: Ui.fast } }
                HoverHandler { id: cellHover; cursorShape: Qt.PointingHandCursor }
                // (a screen reader reaches the tile without the hover, and says which file)
                Accessible.role: Accessible.Button
                Accessible.name: cell.modelData.name || (cell.video ? qsTr("video") : qsTr("picture"))
                Accessible.onPressAction: group.openImage(group.items, cell.index)
                // (a click on Download is the button's, not the viewer's)
                TapHandler { id: cellTap; onTapped: (point) => { if (!dl.under(point.position)) group.openImage(group.items, cell.index) } }
                Rectangle { // Download, on hover: its original file, picture or video
                    id: dl
                    objectName: "mediaGroupDownload"
                    readonly property bool shown: visible && (cellHover.hovered || save.showing || save.ended)
                    // whether a point (in the tile's coordinates) is on the button, as shown
                    function under(p) { return shown && contains(mapFromItem(cell, p.x, p.y)) }
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: 6
                    width: 28; height: 28; radius: height / 2
                    visible: cell.width >= 64 && !!cell.modelData.sha && (cell.video || pic.status !== Image.Error)
                    opacity: shown ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                    color: Qt.rgba(0, 0, 0, dlHover.hovered ? 0.72 : 0.55)
                    Icon { anchors.centerIn: parent; name: save.icon; size: save.showing ? 12 : 15; color: "white" }
                    SaveState { id: save; file: cell.modelData; tint: "white"; track: Qt.rgba(1, 1, 1, 0.3) }
                    HoverHandler { id: dlHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { enabled: dl.shown; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: save.click(() => group.saveImage(cell.modelData)) }
                    Tip.shown: dlHover.hovered
                    Tip.text: save.tip
                    // (a screen reader reaches it without the hover, and says which file)
                    Accessible.role: Accessible.Button
                    Accessible.name: save.showing ? save.tip : qsTr("Download %1").arg(cell.modelData.name || (cell.video ? qsTr("video") : qsTr("picture")))
                    Accessible.onPressAction: save.click(() => group.saveImage(cell.modelData))
                }
            }
        }
        Repeater { // "+N": the rest of the run; the viewer opens on the first hidden one
            model: group.hidden > 0 ? 1 : 0
            delegate: Rectangle {
                id: more
                objectName: "mediaGroupMore"
                width: group.tile
                height: group.tile
                radius: Ui.cardCorner
                color: moreHover.hovered ? Ui.raised : Ui.surface
                border.color: Ui.line
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Column {
                    anchors.centerIn: parent
                    Text {
                        textFormat: Text.PlainText
                        text: "+" + group.hidden
                        color: Ui.text
                        font.pixelSize: Ui.fontLarge
                        font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("more")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                }
                HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("+%1 more, opens the viewer at item %2").arg(group.hidden).arg(group.cap + 1)
                Accessible.onPressAction: group.openImage(group.items, group.cap)
                TapHandler { onTapped: group.openImage(group.items, group.cap) }
            }
        }
    }
}
