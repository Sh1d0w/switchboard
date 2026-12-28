import QtQuick
import QtQuick.Controls
import Switchboard

// The video viewer's scrubber: a 4 px track (6 px while hovered), the played part in the accent,
// a 12 px knob; what is downloaded shows lighter. Hovering shows the time (and the chapter) above the pointer; a click or a drag
// seeks (seek(seconds, final): final once the drag ends, the picture follows meanwhile, one seek
// at a time, which the caller throttles). Each queued note is a 10 px dot (a range note: a band
// with its dot at its start), its number on hover; a click on one gives noteClicked. The marked
// range is a band at the accent 0.35 with two handles that drag; with rangeMode on, a drag on
// the track marks a range instead of seeking. Chapters leave 2 px gaps in the track.
Item {
    id: sc
    property real duration: 0       // seconds
    property real position: 0       // seconds
    property real rangeFrom: -1     // the marked range (seconds), -1 for none
    property real rangeTo: -1
    property bool rangeMode: false
    property var notes: []          // [{n, at, to}]
    property var chapters: []       // [{t, title}]
    property var downloaded: []     // the stretches that are here, x to y as fractions
    signal seek(real seconds, bool final)
    signal noteClicked(int index)
    signal rangeEdited(real from, real to)
    signal rangeMarked()            // a drag in range mode ended: the range is there
    readonly property real pad: 6   // (the knob doesn't leave the item at either end)
    readonly property real track: width - 2 * pad
    readonly property bool hovered: hover.hovered
    implicitHeight: 24
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.Slider
    Accessible.name: qsTr("Position in the video")
    Accessible.description: qsTr("Left and Right move 5 seconds, comma and period one frame")

    // time ↔ position, clamped to the video
    function xAt(t) { return duration > 0 ? pad + Math.max(0, Math.min(1, t / duration)) * track : pad }
    function timeAt(x) { return duration > 0 && track > 0 ? Math.max(0, Math.min(1, (x - pad) / track)) * duration : 0 }
    function chapterAt(t) {
        let name = ""
        for (const c of chapters)
            if (c.t <= t) name = c.title || ""
        return name
    }

    // ---- the track ----
    Item {
        id: trackBox
        x: sc.pad; width: sc.track
        anchors.verticalCenter: parent.verticalCenter
        height: hover.hovered || drag.active ? 6 : 4
        Behavior on height { NumberAnimation { duration: Ui.fast } }
        Rectangle { anchors.fill: parent; radius: height / 2; color: Ui.line }
        Repeater {
            model: sc.downloaded
            Rectangle {
                required property point modelData
                objectName: "videoDownloaded"
                x: trackBox.width * modelData.x
                width: trackBox.width * (modelData.y - modelData.x)
                height: parent.height; radius: height / 2
                color: Qt.alpha(Ui.strong, 0.3)
            }
        }
        Rectangle {
            width: Math.max(0, sc.xAt(sc.position) - sc.pad)
            height: parent.height; radius: height / 2
            color: Ui.accent
        }
        Repeater { // chapters: a gap at each start but the first
            model: sc.chapters
            Rectangle {
                required property var modelData
                visible: modelData.t > 0
                x: sc.xAt(modelData.t) - sc.pad - 1
                width: 2; height: parent.height
                color: Ui.sidebar
            }
        }
    }
    Repeater { // range notes: their band
        model: sc.notes
        Rectangle {
            required property var modelData
            visible: modelData.to !== null && modelData.to !== undefined && modelData.to > modelData.at
            x: sc.xAt(modelData.at)
            width: Math.max(2, sc.xAt(modelData.to || 0) - x)
            anchors.verticalCenter: parent.verticalCenter
            height: 4; radius: height / 2
            color: Ui.accent
            opacity: 0.8
        }
    }
    Rectangle { // the marked range
        objectName: "videoRangeBand"
        visible: sc.rangeFrom >= 0 && sc.rangeTo > sc.rangeFrom
        x: sc.xAt(sc.rangeFrom)
        width: Math.max(2, sc.xAt(sc.rangeTo) - x)
        anchors.verticalCenter: parent.verticalCenter
        height: 10; radius: height / 2
        color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
    }

    // ---- seeking: click, drag (or marking a range) ----
    MouseArea {
        id: drag
        anchors.fill: parent
        hoverEnabled: false
        cursorShape: Qt.PointingHandCursor
        property bool active: false
        property real anchorT: 0
        onPressed: (e) => {
            active = true
            const t = sc.timeAt(e.x)
            anchorT = t
            if (sc.rangeMode) sc.rangeEdited(t, t)
            else sc.seek(t, false)
        }
        onPositionChanged: (e) => {
            if (!active) return
            const t = sc.timeAt(e.x)
            if (sc.rangeMode) sc.rangeEdited(Math.min(anchorT, t), Math.max(anchorT, t))
            else sc.seek(t, false)
        }
        onReleased: (e) => {
            active = false
            if (sc.rangeMode) sc.rangeMarked()
            else sc.seek(sc.timeAt(e.x), true)
        }
        onCanceled: active = false
    }
    HoverHandler { id: hover }

    Repeater { // the range's handles
        model: sc.rangeFrom >= 0 && sc.rangeTo > sc.rangeFrom ? ["from", "to"] : []
        Rectangle {
            id: handle
            required property string modelData
            objectName: modelData === "from" ? "videoRangeStart" : "videoRangeEnd"
            x: sc.xAt(modelData === "from" ? sc.rangeFrom : sc.rangeTo) - width / 2
            anchors.verticalCenter: parent.verticalCenter
            width: 2; height: 14; radius: width / 2
            color: Ui.accent
            MouseArea {
                anchors.fill: parent
                anchors.margins: -6
                cursorShape: Qt.SizeHorCursor
                onPositionChanged: (e) => {
                    if (!pressed) return
                    const t = sc.timeAt(mapToItem(sc, e.x, e.y).x)
                    if (handle.modelData === "from") sc.rangeEdited(Math.min(t, sc.rangeTo), sc.rangeTo)
                    else sc.rangeEdited(sc.rangeFrom, Math.max(t, sc.rangeFrom))
                }
            }
        }
    }
    Rectangle { // the knob
        objectName: "videoKnob"
        x: sc.xAt(sc.position) - width / 2
        anchors.verticalCenter: parent.verticalCenter
        width: 12; height: 12; radius: height / 2
        color: Ui.accent
        border.color: Qt.rgba(0, 0, 0, 0.25)
        scale: hover.hovered || drag.active ? 1.1 : 1
        Behavior on scale { NumberAnimation { duration: Ui.fast } }
    }
    Repeater { // the notes' dots, over everything (a click seeks to the note)
        model: sc.notes
        Rectangle {
            id: dot
            required property var modelData
            required property int index
            objectName: "videoNoteDot"
            x: sc.xAt(modelData.at) - width / 2
            anchors.verticalCenter: parent.verticalCenter
            width: 10; height: 10; radius: height / 2
            color: Ui.accent
            border.color: Ui.sidebar
            border.width: 1.5
            scale: dotHover.hovered ? 1.3 : 1
            Behavior on scale { NumberAnimation { duration: Ui.fast } }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Note %1 · %2").arg(modelData.n).arg(Ui.videoClock(modelData.at))
            Accessible.onPressAction: sc.noteClicked(dot.index)
            HoverHandler { id: dotHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: sc.noteClicked(dot.index) }
            Tip.shown: dotHover.hovered
            Tip.text: qsTr("Note %1 · %2").arg(modelData.n).arg(Ui.videoClock(modelData.at))
        }
    }
    Rectangle { // the time under the pointer
        objectName: "videoHoverTime"
        visible: hover.hovered && sc.duration > 0
        readonly property real t: sc.timeAt(hover.point.position.x)
        readonly property string chapter: sc.chapterAt(t)
        x: Math.max(0, Math.min(sc.width - width, hover.point.position.x - width / 2))
        y: -height - 6
        width: bubble.implicitWidth + 14
        height: bubble.implicitHeight + 8
        radius: Ui.rowCorner
        color: Ui.raised
        border.color: Ui.line
        Text {
            id: bubble
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: Ui.videoClock(parent.t) + (parent.chapter !== "" ? "  ·  " + parent.chapter : "")
            color: Ui.strong
            font.family: Ui.mono
            font.pixelSize: Ui.fontSmall
        }
    }
}
