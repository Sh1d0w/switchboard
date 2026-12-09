import QtQuick
import QtQuick.Controls
import QtMultimedia

// A video in a chat (an agent's recording, a file the user sent): play and pause, a bar to seek,
// the time, replay at the end, and the full-size player. Nothing is fetched or decoded until the
// user asks (client contract, "Video waits for a tap"): the media backend parses the file, and
// an agent chose its bytes. Qt Multimedia fetches outside QML's network guard, so it plays a
// local copy (backend.fetchBlob).
Rectangle {
    id: box
    property string sha: ""
    property string name: ""
    property real maxWidth: 560
    property string localUrl: ""
    property bool wanted: false
    // the video's own shape once it's known (a phone recording is tall), else 16:10
    readonly property real aspect: vo.sourceRect.width > 0 ? vo.sourceRect.height / vo.sourceRect.width : 0.625
    readonly property bool playing: player.playbackState === MediaPlayer.PlayingState
    readonly property bool ended: player.mediaStatus === MediaPlayer.EndOfMedia

    width: Math.min(maxWidth, aspect > 1 ? 300 : 560)
    height: Math.min(width * aspect, 520)
    radius: Ui.radius
    color: "black"
    clip: true

    function toggle() {
        if (!wanted) {
            wanted = true
            backend.fetchBlob(sha, name, (u) => { localUrl = u; player.play() })
        } else if (localUrl !== "") {
            if (playing) player.pause()
            else {
                if (ended) player.position = 0
                player.play()
            }
        }
    }
    function clock(ms) {
        const s = Math.max(0, Math.round(ms / 1000))
        return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0")
    }

    MediaPlayer { id: player; source: box.localUrl; videoOutput: vo; audioOutput: AudioOutput {} }
    VideoOutput { id: vo; anchors.fill: parent }
    Spinner { anchors.centerIn: parent; running: box.wanted && box.localUrl === ""; size: 18 }

    TapHandler { onTapped: box.toggle() }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }

    Rectangle { // play / replay, over the video whatever the theme
        anchors.centerIn: parent
        width: 52; height: 52; radius: 26
        color: Qt.rgba(0, 0, 0, 0.55)
        visible: !box.playing && !(box.wanted && box.localUrl === "")
        Icon { anchors.centerIn: parent; anchors.horizontalCenterOffset: box.ended ? 0 : 2; name: box.ended ? "rotate-ccw" : "play"; size: 24; color: "white" }
    }

    Item { // the bar: the time, a track to seek on, the full-size player
        id: bar
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        height: 30
        visible: box.localUrl !== "" && (hover.hovered || !box.playing)
        Rectangle { anchors.fill: parent; gradient: Gradient { GradientStop { position: 0; color: "transparent" } GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.6) } } }
        Text {
            id: time
            anchors.left: parent.left; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: box.clock(player.position) + " / " + box.clock(player.duration)
            color: "white"
            font.pixelSize: Ui.fontSmall
        }
        Item {
            id: track
            anchors.left: time.right; anchors.leftMargin: 10
            anchors.right: full.left; anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            height: 16
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 4; radius: 2; color: Qt.rgba(1, 1, 1, 0.3) }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: player.duration > 0 ? parent.width * player.position / player.duration : 0
                height: 4; radius: 2
                color: "white"
            }
            TapHandler { // (an exclusive grab: the video's own tap doesn't also play or pause)
                gesturePolicy: TapHandler.ReleaseWithinBounds
                onTapped: (ev) => { if (player.duration > 0) player.position = Math.round(player.duration * Math.max(0, Math.min(1, ev.position.x / track.width))) }
            }
        }
        Rectangle {
            id: full
            anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
            width: 24; height: 24; radius: 6
            color: fullHover.hovered ? Qt.rgba(1, 1, 1, 0.2) : "transparent"
            Icon { anchors.centerIn: parent; name: "maximize-2"; size: 14; color: "white" }
            HoverHandler { id: fullHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: { player.pause(); backend.openBlob(box.sha, box.name) } }
            ToolTip.visible: fullHover.hovered
            ToolTip.text: qsTr("Open in the video player")
        }
    }
}
