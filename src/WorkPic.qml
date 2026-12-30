import QtQuick

// One picture, video or document of a Work card, cropped to its tile (whole: all of it shows): a
// video is its poster with a play disc, a document its icon. Nothing of a video is fetched until a tap opens it.
//   WorkPic { media: card.proof[0]; width: 112; height: 70; onTapped: … }
Rectangle {
    id: tile
    objectName: "workPic"
    property var media: ({}) // {sha, mime, name, caption, poster}
    property bool interactive: true
    property bool whole: false
    readonly property bool video: Ui.isVideo(media.mime || "")
    readonly property bool image: Ui.isImage(media.mime || "")
    readonly property string posterSha: video && media.poster && /^[0-9a-f]{64}$/.test(String(media.poster.sha || "")) ? String(media.poster.sha) : ""
    readonly property bool drawn: (image || posterSha !== "") && pic.status !== Image.Error
    signal tapped()
    radius: Ui.thumbCorner
    color: whole ? Ui.sidebar : Ui.raised
    border.color: Ui.line
    RoundedImage {
        id: pic
        anchors.fill: parent
        anchors.margins: 1
        radius: tile.radius
        visible: tile.drawn
        source: tile.image ? backend.pictureUrl(tile.media.sha) : tile.posterSha !== "" ? backend.posterUrl(tile.posterSha) : ""
        fillMode: tile.whole ? Image.PreserveAspectFit : Image.PreserveAspectCrop
        decodeWidth: tile.whole && tile.interactive ? 1600 : Ui.tileDecode // (the large one is read)
    }
    Icon {
        anchors.centerIn: parent
        visible: !tile.drawn
        name: tile.video ? "film" : tile.image ? "image" : "file-text"
        size: Math.min(22, tile.height * 0.5)
        color: Ui.muted
    }
    Rectangle {
        anchors.centerIn: parent
        visible: tile.video && tile.drawn
        readonly property real side: Math.min(32, tile.height * 0.5)
        width: side; height: side; radius: side / 2
        color: Qt.rgba(0, 0, 0, 0.55)
        Icon { anchors.centerIn: parent; anchors.horizontalCenterOffset: 1; name: "play"; size: parent.side * 0.45; color: "white" }
    }
    Rectangle {
        anchors.fill: parent
        radius: tile.radius
        color: "white"
        opacity: hover.hovered ? 0.07 : 0
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
    }
    KeyPress { corner: tile.radius; enabled: tile.interactive; onPressed: tile.tapped() }
    HoverHandler { id: hover; enabled: tile.interactive; cursorShape: Qt.PointingHandCursor }
    TapHandler { enabled: tile.interactive; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: tile.tapped() }
    Accessible.role: interactive ? Accessible.Button : Accessible.Graphic
    Accessible.name: media.caption || media.name || (video ? qsTr("video") : qsTr("picture"))
    Accessible.onPressAction: if (interactive) tapped()
}
