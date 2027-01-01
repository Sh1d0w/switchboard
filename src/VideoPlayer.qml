import QtQuick
import QtQuick.Controls
import QtMultimedia
import QtQuick.Effects
import Switchboard

// A video in a chat (an agent's recording, a file the user sent): play and pause, a bar to seek,
// the time, replay at the end; Download (the file, saved where the user picks: downloadRequested,
// Main's ImageSaver) and Enlarge (the full-window viewer, Lightbox.qml: enlargeRequested). Before
// it plays it shows its poster, a picture of an early frame the server names with the video
// (switchboard-core: docs/site/reference/client-contract.md, "Video in a media event"), else
// black. Nothing of the video itself is fetched or decoded until the user asks (the contract's
// "Video waits for a tap": the media backend parses the file, and an agent chose its bytes); the
// poster is a picture, decoded strictly (backend.posterUrl: a damaged one stays black). Then it
// plays while it downloads into the cache (BlobPlayer: Qt Multimedia would fetch outside QML's
// network guard), a spinner over it while it waits for more.
//
// large: the Lightbox's player, filling its place: the same controls, no Enlarge, and the
// window's fullscreen (F) instead. It starts where the inline one was (startAt, ms; localUrl
// handed over: the same download) and plays at once when autoplay is set.
Rectangle {
    id: box
    property string sha: ""
    property string name: ""
    property string mime: "video/mp4"
    property var poster: null // {sha, w, h} (the media event's), or null
    property real maxWidth: 560
    property string localUrl: "" // (handed over: the inline player's, or "")
    property string fetchedUrl: "" // (this player's own. Kept apart from localUrl, whose binding
                                   // from the viewer must survive a tap — see onShaChanged)
    readonly property string url: fetchedUrl !== "" ? fetchedUrl : localUrl
    property bool wanted: false
    property bool large: false
    property bool autoplay: false
    property real startAt: 0
    property bool fullscreen: false // (large: the window is fullscreen for it)
    readonly property alias player: player
    signal enlargeRequested(var video) // {sha, name, mime, poster, localUrl, position, playing}
    signal downloadRequested(var video) // {sha, name, mime}
    signal fullscreenRequested(bool on)

    // The viewer steps from one video to the next with this one player alive (one Loader serves
    // every video page): back to the next video's poster — nothing fetched, wanted or playing of
    // the last. localUrl is the new item's by its binding (never assigned here, so it survives);
    // fetchedUrl and the play state are this player's own, and go.
    onShaChanged: {
        fetchedUrl = "" // (first: a stop would load the last one again)
        player.stop()
        wanted = false
        seekPending = false
        pauseAfterSeek = false
    }

    readonly property bool hasPoster: !!poster && /^[0-9a-f]{64}$/.test(String(poster.sha || ""))
    // the video's own shape once it's known (a phone recording is tall), else its poster's, else 16:10
    readonly property real aspect: vo.sourceRect.width > 0 ? vo.sourceRect.height / vo.sourceRect.width
                                 : hasPoster && poster.w > 0 && poster.h > 0 ? poster.h / poster.w : 0.625
    readonly property bool playing: player.running
    readonly property bool ended: player.mediaStatus === MediaPlayer.EndOfMedia
    // a frame of the video is on screen (from then on the poster gives way)
    readonly property bool showsFrame: url !== "" && (player.pictured || ended)
    readonly property bool loading: wanted && !showsFrame

    width: large ? (parent ? parent.width : 0) : Math.min(maxWidth, aspect > 1 ? 300 : 560)
    height: large ? (parent ? parent.height : 0) : Math.min(width * aspect, 520)
    radius: large ? 0 : Ui.cardCorner
    color: large ? "transparent" : "black"
    clip: true
    // a clip is square: the corners come from a mask (none on the software renderer, as RoundedImage)
    layer.enabled: !large && GraphicsInfo.api !== GraphicsInfo.Software
    layer.smooth: true
    layer.effect: MultiEffect {
        maskEnabled: true
        maskSource: cornerMask
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1.0
    }
    Item {
        id: cornerMask
        anchors.fill: parent
        layer.enabled: box.layer.enabled
        layer.smooth: true
        visible: false
        Rectangle { anchors.fill: parent; radius: box.radius; color: "black" }
    }

    function toggle() {
        if (!wanted) {
            wanted = true
            if (url === "")
                fetchedUrl = backend.videoUrl(sha, name)
            begin()
        } else if (loading) {
            return
        } else if (playing) {
            player.pause()
        } else {
            if (ended) player.position = 0
            player.play()
        }
    }
    // play from startAt (a position set before the file has loaded is lost: it waits for it)
    property bool seekPending: false
    property bool pauseAfterSeek: false
    function begin() {
        seekPending = startAt > 0
        player.play()
    }
    function clock(ms) {
        const s = Math.max(0, Math.round(ms / 1000))
        return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0")
    }
    function seekBy(ms) {
        if (player.duration > 0)
            player.position = Math.max(0, Math.min(player.duration, player.position + ms))
    }
    function enlarge() {
        const was = playing || loading
        player.pause()
        if (loading) // (nothing of it shows yet: the viewer's player starts it, not this one)
            wanted = false
        enlargeRequested({ sha: sha, name: name, mime: mime, poster: poster, localUrl: url,
                           position: player.position, playing: was })
    }
    Component.onCompleted: {
        if (autoplay)
            toggle()
        else if (url !== "" && startAt > 0) { // (handed over paused: the same frame, paused)
            wanted = true
            seekPending = true
            pauseAfterSeek = true
        }
    }

    BlobPlayer {
        id: player
        blobs: backend
        video: box.url
        videoOutput: vo
        audioOutput: AudioOutput {}
        onMediaStatusChanged: {
            if (!box.seekPending || (mediaStatus !== MediaPlayer.LoadedMedia && mediaStatus !== MediaPlayer.BufferedMedia))
                return
            box.seekPending = false
            position = box.startAt
            if (box.pauseAfterSeek) {
                box.pauseAfterSeek = false
                pause()
            }
        }
        onFailed: (why, download) => { // (the play button is back, for another try)
            const asked = box.wanted
            box.wanted = false
            box.fetchedUrl = ""
            if (asked) // (else the viewer's player, enlarged meanwhile, says it)
                backend.toast(download ? qsTr("Couldn't download the file: %1").arg(why) : qsTr("Couldn't play %1: %2").arg(box.name).arg(why))
        }
    }
    VideoOutput { id: vo; anchors.fill: parent }
    Image { // the poster, until a frame of the video shows
        objectName: "videoPoster"
        anchors.fill: parent
        visible: box.hasPoster && !box.showsFrame && status === Image.Ready
        source: box.hasPoster ? backend.posterUrl(box.poster.sha) : ""
        sourceSize.width: box.large ? 2560 : 1120
        fillMode: Image.PreserveAspectFit
        asynchronous: true
    }
    VideoProgress {
        objectName: "videoWaiting"
        anchors.centerIn: parent
        visible: box.loading || player.waiting
        ring: box.large ? 56 : 44
        received: player.received
        total: player.total
    }

    TapHandler { onTapped: box.toggle() }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }

    Rectangle { // play / replay, over the video whatever the theme
        anchors.centerIn: parent
        width: box.large ? 64 : 52; height: width; radius: width / 2
        color: Qt.rgba(0, 0, 0, 0.55)
        visible: !box.playing && !box.loading && !player.waiting
        Icon { anchors.centerIn: parent; anchors.horizontalCenterOffset: box.ended ? 0 : 2; name: box.ended ? "rotate-ccw" : "play"; size: box.large ? 30 : 24; color: "white" }
    }

    Item { // the bar: the time and a track to seek on (once it's loaded), Download, Enlarge
        id: bar
        objectName: "videoBar"
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        height: box.large ? 40 : 30
        visible: hover.hovered || !box.playing
        Rectangle { anchors.fill: parent; gradient: Gradient { GradientStop { position: 0; color: "transparent" } GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.6) } } }
        Text {
            id: time
            anchors.left: parent.left; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter
            visible: box.url !== "" && player.duration > 0
            textFormat: Text.PlainText
            text: box.clock(player.position) + " / " + box.clock(player.duration)
            color: "white"
            font.pixelSize: Ui.fontSmall
        }
        Item {
            id: track
            visible: box.url !== "" && player.duration > 0
            anchors.left: time.right; anchors.leftMargin: 10
            anchors.right: buttons.left; anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            height: 16
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 4; radius: height / 2; color: Qt.rgba(1, 1, 1, 0.3) }
            Repeater { // what is downloaded
                model: player.downloaded
                Rectangle {
                    required property point modelData
                    anchors.verticalCenter: parent.verticalCenter
                    x: track.width * modelData.x
                    width: track.width * (modelData.y - modelData.x)
                    height: 4; radius: height / 2
                    color: Qt.rgba(1, 1, 1, 0.45)
                }
            }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: player.duration > 0 ? parent.width * player.position / player.duration : 0
                height: 4; radius: height / 2
                color: "white"
            }
            TapHandler { // (an exclusive grab: the video's own tap doesn't also play or pause)
                gesturePolicy: TapHandler.ReleaseWithinBounds
                onTapped: (ev) => { if (player.duration > 0) player.position = Math.round(player.duration * Math.max(0, Math.min(1, ev.position.x / track.width))) }
            }
        }
        Row {
            id: buttons
            anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            BarButton {
                objectName: "videoDownload"
                large: box.large
                visible: !box.large // (the viewer has its own, beside its close button)
                icon: save.icon
                tip: save.tip
                onClicked: save.click(() => box.downloadRequested({ sha: box.sha, name: box.name, mime: box.mime }))
                SaveState { id: save; file: ({ sha: box.sha, name: box.name, mime: box.mime }); size: 20; tint: "white"; track: Qt.rgba(1, 1, 1, 0.3) }
            }
            BarButton {
                objectName: "videoEnlarge"
                large: box.large
                visible: !box.large
                icon: "maximize-2"
                tip: qsTr("Enlarge")
                onClicked: box.enlarge()
            }
            BarButton {
                objectName: "videoFullscreen"
                large: box.large
                visible: box.large
                icon: box.fullscreen ? "minimize" : "maximize"
                tip: box.fullscreen ? qsTr("Exit full screen") : qsTr("Full screen"); keys: "F"
                onClicked: box.fullscreenRequested(!box.fullscreen)
            }
        }
    }

    // a small button on the bar, white over the video whatever the theme
    component BarButton: Rectangle {
        id: bb
        property string icon: ""
        property string tip: ""
        property string keys: ""
        property bool large: false
        signal clicked()
        width: large ? 30 : 24; height: width; radius: Ui.rowCorner
        color: bbHover.hovered ? Qt.rgba(1, 1, 1, 0.2) : "transparent"
        Icon { anchors.centerIn: parent; name: bb.icon; size: bb.large ? 18 : 14; color: "white" }
        HoverHandler { id: bbHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: bb.clicked() }
        Tip.shown: bbHover.hovered
        Tip.text: bb.tip
        Tip.keys: bb.keys
        Accessible.role: Accessible.Button
        Accessible.name: bb.tip
        Accessible.onPressAction: bb.clicked()
    }
}
