import QtQuick
import QtMultimedia
import Switchboard

// The video viewer's stage (VideoViewer.qml): the picture fitted on black, the marks of the notes
// at this moment over it, and the mark being placed. With the Area tool a drag on the picture
// marks an area; with Point a drag places the point where it ends; a click without a drag places
// a point with either (it pauses first). Marks show where; the note says what to do. The preview plays
// from the cache, or while it downloads into it (BlobPlayer).
//
// Frames: the picture shows the last frame whose start is at or before the position, and a
// position in whole milliseconds lands just before an exact start, so a frame k is sought at its
// middle, (k + 0.5) / fps (measured on Qt 6.12's FFmpeg backend: 15 of 15 frames exact that way,
// 1 of 15 off by one at its start). Which frame shows is read from the sink (the frame's own
// start time), never from the position, which runs ahead of the picture while playing.
Item {
    id: st
    property url source: ""
    property real fps: 30
    property real duration: 0         // seconds, from the manifest
    property var shapes: []           // the notes' marks to show now: [{…mark, n}]
    property var draft: null          // the mark being placed or edited: {mark, area, point}
    property string tool: "area"      // "area" or "point"
    property bool drawEnabled: true
    property alias player: player
    property bool clicked: false // the focus came from a click: no ring (Tab's focus has one)
    onActiveFocusChanged: if (!activeFocus) clicked = false
    property bool primed: false // the file's first frame was asked for
    property real startAt: -1 // the moment to show once the source has loaded (-1: its start)
    property alias audio: audioOut
    readonly property alias sink: vo.videoSink
    readonly property bool playing: player.running
    readonly property bool ready: player.mediaStatus === MediaPlayer.LoadedMedia || player.mediaStatus === MediaPlayer.BufferedMedia
                                  || player.mediaStatus === MediaPlayer.BufferingMedia || player.mediaStatus === MediaPlayer.EndOfMedia
    readonly property int frames: Math.max(1, Math.floor(duration * fps + 1e-6))
    // the frame on screen, from the sink's frame (its start), else from the position
    property real shownTime: -1
    readonly property int frame: Math.max(0, Math.min(frames - 1, Math.round((shownTime >= 0 ? shownTime : player.position / 1000) * fps)))
    // the time shown: while playing the position (smooth), paused the frame's own start
    readonly property real time: playing ? player.position / 1000 : frame / fps
    // the time asked for while its frame comes (its bytes may have to come first), else the one shown
    readonly property real aimedTime: aiming && !playing ? target / fps : time
    property bool aiming: false
    // where the picture is, in this item (the video's own shape, fitted, 12 px in)
    readonly property rect area: vo.contentRect.width > 0 ? Qt.rect(vo.x + vo.contentRect.x, vo.y + vo.contentRect.y, vo.contentRect.width, vo.contentRect.height)
                                                          : Qt.rect(vo.x, vo.y, vo.width, vo.height)
    signal drawStarted()               // a drag or click on the picture began (the viewer pauses and focuses its field)
    signal drafted(var mark)           // the draft placed or changed
    signal failed(string why, bool download)
    activeFocusOnTab: true
    Accessible.role: Accessible.Graphic
    Accessible.focusable: true
    Accessible.name: qsTr("The video")
    Accessible.description: {
        const marks = shapes.length ? qsTr("%n mark(s) of your notes at this moment.", "", shapes.length) + " " : ""
        if (!drawEnabled)
            return marks.trim()
        if (draft)
            return marks + (draft.mark === "point" ? qsTr("A point is placed: the arrow keys move it.") : qsTr("An area is placed: the arrow keys move it, with Shift they resize it."))
        return marks + (tool === "point" ? qsTr("Press Enter to put a point in the middle, then move it with the arrow keys.")
                                         : qsTr("Press Enter to mark an area in the middle, then move it with the arrow keys."))
    }
    Accessible.onPressAction: placeMiddle()
    // the tool's mark, in the middle (the keyboard's way to place one: the arrows move it then)
    function placeMiddle() {
        if (draft || !drawEnabled)
            return false
        drawStarted()
        drafted(tool === "point" ? { mark: "point", area: null, point: [0.5, 0.5] } : { mark: "area", area: [0.4, 0.4, 0.2, 0.2], point: null })
        return true
    }
    // the area a drag from a to b marks (fractions): never thinner than a hundredth of the
    // frame (a drag straight along or down is still an area), and inside it
    function areaOf(a, b) {
        const r3 = (v) => Math.round(v * 1000) / 1000
        const w = Math.max(0.01, Math.abs(b[0] - a[0])), h = Math.max(0.01, Math.abs(b[1] - a[1]))
        return [r3(Math.min(Math.min(a[0], b[0]), 1 - w)), r3(Math.min(Math.min(a[1], b[1]), 1 - h)), r3(w), r3(h)]
    }

    Rectangle { anchors.fill: parent; color: "black" } // (always: it's a picture's room)

    BlobPlayer {
        id: player
        blobs: backend
        video: st.source
        videoOutput: vo
        audioOutput: AudioOutput { id: audioOut }
        // the speed changes, the voice's pitch doesn't (the FFmpeg backend's own stretcher)
        pitchCompensation: true
        onFailed: (why, download) => st.failed(why, download)
        onMediaStatusChanged: {
            if (mediaStatus !== MediaPlayer.LoadedMedia || String(video) === "" || st.primed)
                return
            st.primed = true // (once a file: the backend says "loaded" again after a seek)
            if (playbackState === MediaPlayer.StoppedState)
                pause()
            // a frame is asked for by name: a pause alone doesn't always draw one (the FFmpeg
            // backend, a file opened again after a stop); the start, or the moment kept
            const t = st.startAt >= 0 ? Math.min(st.startAt, st.duration) : 0
            st.startAt = -1
            Qt.callLater(() => st.seekTime(t))
        }
        onVideoChanged: { // (a new file: nothing of the last one's seeking carries over)
            st.primed = false
            st.seeking = false
            st.queued = -1
            st.target = -1
            st.aiming = false
            st.shownTime = -1
        }
    }
    VideoOutput {
        id: vo
        anchors.fill: parent
        anchors.margins: 12
        fillMode: VideoOutput.PreserveAspectFit
    }
    Rectangle {
        anchors.centerIn: parent
        width: 48; height: width; radius: width / 2
        color: Qt.rgba(0, 0, 0, 0.55)
        visible: spinner.running
        Spinner { id: spinner; objectName: "videoWaiting"; anchors.centerIn: parent; size: 28; running: player.waiting && player.pictured; tint: "white" }
    }
    Connections {
        target: vo.videoSink
        function onVideoFrameChanged() {
            st.shownTime = backend.videoFrameTime(vo.videoSink)
            st.aiming = st.queued >= 0
            if (st.seeking) {
                st.seeking = false
                if (st.queued >= 0) {
                    const t = st.queued
                    st.queued = -1
                    st.seekMs(t)
                }
            }
        }
    }

    // ---- seeking: one at a time (a drag on the scrubber asks for many) ----
    property bool seeking: false
    property real queued: -1
    Timer { id: seekGuard; interval: 250; onTriggered: { st.seeking = false; if (st.queued >= 0) { const t = st.queued; st.queued = -1; st.seekMs(t) } } }
    function seekMs(ms) {
        ms = Math.max(0, Math.min(Math.round(duration * 1000), Math.round(ms)))
        if (seeking && !playing) {
            queued = ms
            return
        }
        seeking = !playing
        seekGuard.restart()
        player.position = ms
    }
    // a frame, exactly (at its middle)
    property int target: -1 // the frame last asked for (steps count from it while it comes)
    function seekFrame(k) {
        k = Math.max(0, Math.min(frames - 1, Math.round(k)))
        target = k
        aiming = true
        seekMs((k + 0.5) * 1000 / fps)
    }
    // a time: the frame it falls in
    function seekTime(t) { seekFrame(Math.floor(Math.max(0, t) * fps + 1e-6)) }
    // the frame shown, or the one asked for while it comes (keys pressed quickly add up)
    function aimFrame() { return !playing && (seeking || queued >= 0) && target >= 0 ? target : frame }
    function step(n) {
        if (playing) player.pause()
        seekFrame(aimFrame() + n)
    }
    function toggle() {
        if (playing) {
            player.pause()
        } else {
            if (player.mediaStatus === MediaPlayer.EndOfMedia || frame >= frames - 1) seekFrame(0)
            player.play()
        }
    }

    // ---- the marks ----
    Item {
        id: overlay
        x: st.area.x; y: st.area.y
        width: st.area.width; height: st.area.height
        Repeater {
            model: st.shapes
            VideoShape {
                required property var modelData
                anchors.fill: parent
                shape: modelData
                number: modelData.n || 0
            }
        }
        // marking: a drag makes an area (Area) or moves the point (Point), a click a point
        MouseArea {
            id: drawArea
            anchors.fill: parent
            enabled: st.drawEnabled
            cursorShape: st.drawEnabled ? Qt.CrossCursor : Qt.ArrowCursor
            property point from
            property bool moved: false
            function frac(x, y) { return [Math.max(0, Math.min(1, x / width)), Math.max(0, Math.min(1, y / height))] }
            function r3(v) { return Math.round(v * 1000) / 1000 }
            onPressed: (e) => {
                st.clicked = true
                st.forceActiveFocus()
                st.drawStarted()
                from = Qt.point(e.x, e.y)
                moved = false
            }
            onPositionChanged: (e) => {
                if (!pressed) return
                if (!moved && Math.abs(e.x - from.x) + Math.abs(e.y - from.y) < 4) return
                moved = true
                const a = frac(from.x, from.y), b = frac(e.x, e.y)
                if (st.tool === "point")
                    st.drafted({ mark: "point", area: null, point: [r3(b[0]), r3(b[1])] })
                else
                    st.drafted({ mark: "area", area: st.areaOf(a, b), point: null })
            }
            onReleased: (e) => {
                if (moved) return
                const a = frac(e.x, e.y)
                st.drafted({ mark: "point", area: null, point: [r3(a[0]), r3(a[1])] })
            }
        }
        VideoShape {
            objectName: "videoDraftShape"
            anchors.fill: parent
            visible: !!st.draft
            shape: st.draft
            editable: !drawArea.pressed
            onEdited: (s) => st.drafted(s)
        }
    }

    // keyboard on the stage: Enter places the tool's mark in the middle; with a draft, the
    // arrows move it and Shift+arrows resize an area
    Keys.onPressed: (e) => {
        const r3 = (v) => Math.round(v * 1000) / 1000
        if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && st.placeMiddle()) {
            e.accepted = true
            return
        }
        const arrows = { [Qt.Key_Left]: [-1, 0], [Qt.Key_Right]: [1, 0], [Qt.Key_Up]: [0, -1], [Qt.Key_Down]: [0, 1] }
        const d = arrows[e.key]
        if (!d || !st.draft || (e.modifiers & Qt.AltModifier)) return
        const s = 0.01, dr = st.draft, c = (v) => Math.max(0, Math.min(1, v))
        let n = Object.assign({}, dr)
        if (dr.area) {
            const b = dr.area.slice()
            if (e.modifiers & Qt.ShiftModifier) { b[2] = c(Math.max(0.02, b[2] + d[0] * s)); b[3] = c(Math.max(0.02, b[3] + d[1] * s)) }
            else { b[0] = c(Math.min(1 - b[2], b[0] + d[0] * s)); b[1] = c(Math.min(1 - b[3], b[1] + d[1] * s)) }
            n.area = b.map(r3)
        } else if (dr.point) {
            n.point = [r3(c(dr.point[0] + d[0] * s)), r3(c(dr.point[1] + d[1] * s))]
        }
        st.drafted(n)
        e.accepted = true
    }
    Rectangle { // keyboard focus (Tab's, not a click's)
        anchors.fill: parent
        color: "transparent"
        border.color: Ui.accent
        border.width: 2
        visible: st.activeFocus && !st.clicked
        opacity: 0.6
    }
}
