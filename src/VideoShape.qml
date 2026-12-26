import QtQuick
import QtQuick.Shapes

// One review note's mark over a video (VideoViewer.qml): a point (a crosshair: a ring with four
// ticks, its middle left open on the spot) or an area (its rectangle), in fractions of the frame;
// this item covers the picture. A mark shows where the note is about, never a shape the agent is
// to draw. Drawn in the accent, 2 px, over a black line at half strength so it reads on any
// picture. Editable, an area gets corner handles and moves when dragged inside, a point moves;
// every change gives edited(mark) with the new fractions. A number shows the note's badge by the
// mark.
Item {
    id: vs
    property var shape: null   // the mark: {mark, area, point}
    property bool editable: false
    property int number: 0
    property real stroke: 2
    property bool small: false // a thumbnail's: thinner, no badge
    signal edited(var mark)
    readonly property string kind: shape ? shape.mark || "" : ""
    readonly property var b: shape && shape.area ? shape.area : [0, 0, 0, 0]
    readonly property real bx: b[0] * width
    readonly property real by: b[1] * height
    readonly property real bw: b[2] * width
    readonly property real bh: b[3] * height
    readonly property var pt: shape && shape.point ? shape.point : [0, 0]
    readonly property real ring: small ? 5 : 8
    readonly property color ink: Ui.accent
    readonly property color under: Qt.rgba(0, 0, 0, 0.5)
    function clamp(v, lo, hi) { return Math.max(lo, Math.min(hi, v)) }
    function r3(v) { return Math.round(v * 1000) / 1000 }
    function setArea(x, y, w, h) {
        const nx = clamp(x, 0, 1), ny = clamp(y, 0, 1)
        edited({ mark: "area", area: [r3(nx), r3(ny), r3(clamp(w, 0.01, 1 - nx)), r3(clamp(h, 0.01, 1 - ny))], point: null })
    }

    Shape {
        anchors.fill: parent
        visible: vs.kind !== ""
        preferredRendererType: Shape.CurveRenderer
        // the black line under, then the accent over it
        ShapePath {
            strokeColor: vs.under; strokeWidth: vs.stroke + 2; fillColor: "transparent"
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            PathMultiline { paths: vs.paths }
        }
        ShapePath {
            strokeColor: vs.ink; strokeWidth: vs.stroke; fillColor: "transparent"
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            PathMultiline { paths: vs.paths }
        }
    }
    // the mark as polylines (a ring in 48 steps), in this item's pixels
    readonly property var paths: {
        const out = []
        if (kind === "area") {
            out.push([Qt.point(bx, by), Qt.point(bx + bw, by), Qt.point(bx + bw, by + bh), Qt.point(bx, by + bh), Qt.point(bx, by)])
        } else if (kind === "point") {
            const cx = pt[0] * width, cy = pt[1] * height, r = ring
            const ring_ = []
            for (let i = 0; i <= 48; i++) {
                const a = i / 48 * Math.PI * 2
                ring_.push(Qt.point(cx + r * Math.cos(a), cy + r * Math.sin(a)))
            }
            out.push(ring_)
            // the ticks, across the ring, the spot itself left clear
            for (const d of [[1, 0], [-1, 0], [0, 1], [0, -1]])
                out.push([Qt.point(cx + d[0] * r * 0.4, cy + d[1] * r * 0.4), Qt.point(cx + d[0] * r * 1.7, cy + d[1] * r * 1.7)])
        }
        return out
    }

    Rectangle { // the note's number
        visible: vs.number > 0 && !vs.small && vs.kind !== ""
        readonly property real ax: vs.kind === "point" ? vs.pt[0] * vs.width + vs.ring * 1.7 : vs.bx
        readonly property real ay: vs.kind === "point" ? vs.pt[1] * vs.height - vs.ring * 1.7 : vs.by
        x: vs.clamp(ax - width / 2, 0, vs.width - width)
        y: vs.clamp(ay - height / 2, 0, vs.height - height)
        width: 20; height: 20; radius: height / 2
        color: Ui.accent
        border.color: Qt.rgba(0, 0, 0, 0.5)
        Text { anchors.centerIn: parent; textFormat: Text.PlainText; text: vs.number; color: Ui.accentText; font.pixelSize: Ui.fontSmall; font.bold: true }
    }

    // ---- editing: an area moves when dragged inside and resizes by its corners; a point moves ----
    Item {
        id: mover
        visible: vs.editable && vs.kind === "area"
        x: vs.bx; y: vs.by; width: vs.bw; height: vs.bh
        property var start: null
        HoverHandler { cursorShape: Qt.SizeAllCursor }
        DragHandler {
            target: null
            onActiveChanged: mover.start = active ? vs.b.slice() : null
            onTranslationChanged: if (mover.start) vs.setArea(vs.clamp(mover.start[0] + translation.x / vs.width, 0, 1 - mover.start[2]),
                                                             vs.clamp(mover.start[1] + translation.y / vs.height, 0, 1 - mover.start[3]),
                                                             mover.start[2], mover.start[3])
        }
    }
    Repeater { // an area's corners
        model: vs.editable && vs.kind === "area" ? 4 : 0
        Rectangle {
            id: corner
            required property int index
            readonly property bool atRight: index === 1 || index === 2
            readonly property bool atBottom: index >= 2
            x: (atRight ? vs.bx + vs.bw : vs.bx) - 4
            y: (atBottom ? vs.by + vs.bh : vs.by) - 4
            width: 8; height: 8; radius: height / 2
            color: "white"
            border.color: Ui.accent
            property var start: null
            HoverHandler { cursorShape: corner.atRight === corner.atBottom ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor }
            DragHandler {
                target: null
                onActiveChanged: corner.start = active ? vs.b.slice() : null
                onTranslationChanged: {
                    const s = corner.start
                    if (!s) return
                    const dx = translation.x / vs.width, dy = translation.y / vs.height
                    let x0 = s[0], y0 = s[1], x1 = s[0] + s[2], y1 = s[1] + s[3]
                    if (corner.atRight) x1 = vs.clamp(x1 + dx, x0 + 0.01, 1); else x0 = vs.clamp(x0 + dx, 0, x1 - 0.01)
                    if (corner.atBottom) y1 = vs.clamp(y1 + dy, y0 + 0.01, 1); else y0 = vs.clamp(y0 + dy, 0, y1 - 0.01)
                    vs.setArea(x0, y0, x1 - x0, y1 - y0)
                }
            }
        }
    }
    Rectangle { // a point: dragged by its ring
        id: end
        visible: vs.editable && vs.kind === "point"
        x: vs.pt[0] * vs.width - width / 2
        y: vs.pt[1] * vs.height - height / 2
        width: vs.ring * 2 + 6; height: width; radius: width / 2
        color: "transparent"
        property var start: null
        HoverHandler { cursorShape: Qt.SizeAllCursor }
        DragHandler {
            target: null
            onActiveChanged: end.start = active ? vs.pt.slice() : null
            onTranslationChanged: {
                if (!end.start) return
                vs.edited({ mark: "point", area: null,
                            point: [vs.r3(vs.clamp(end.start[0] + translation.x / vs.width, 0, 1)), vs.r3(vs.clamp(end.start[1] + translation.y / vs.height, 0, 1))] })
            }
        }
    }
}
