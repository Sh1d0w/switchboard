import QtQuick
import QtQuick.Shapes

// One review note's shape over a video (VideoViewer.qml): a box, a circle (the ellipse inside its
// box), an arrow (tail to tip) or a point (a 14 px ring), in fractions of the frame; this item
// covers the picture. Drawn in the accent, 2 px, over a black line at half strength so it reads
// on any picture. Editable, a box and a circle get corner handles and move when dragged inside,
// an arrow's ends drag, a point moves; every change gives edited(shape) with the new fractions.
// A number shows the note's badge at the shape's top left.
Item {
    id: vs
    property var shape: null   // {shape, box, tail, tip, point}
    property bool editable: false
    property int number: 0
    property real stroke: 2
    property bool small: false // a thumbnail's: thinner, no badge
    signal edited(var shape)
    readonly property string kind: shape ? shape.shape || "" : ""
    readonly property var b: shape && shape.box ? shape.box : [0, 0, 0, 0]
    readonly property real bx: b[0] * width
    readonly property real by: b[1] * height
    readonly property real bw: b[2] * width
    readonly property real bh: b[3] * height
    readonly property var tl: shape && shape.tail ? shape.tail : [0, 0]
    readonly property var tp: shape && shape.tip ? shape.tip : [0, 0]
    readonly property var pt: shape && shape.point ? shape.point : [0, 0]
    readonly property real ring: small ? 5 : 7
    readonly property color ink: Ui.accent
    readonly property color under: Qt.rgba(0, 0, 0, 0.5)
    // the arrowhead's two strokes at the tip, 14 px long at 28 degrees off the shaft
    readonly property var head: {
        const x1 = tl[0] * width, y1 = tl[1] * height, x2 = tp[0] * width, y2 = tp[1] * height
        const a = Math.atan2(y2 - y1, x2 - x1), len = small ? 7 : 14, off = 28 * Math.PI / 180
        return [x2 - len * Math.cos(a - off), y2 - len * Math.sin(a - off), x2 - len * Math.cos(a + off), y2 - len * Math.sin(a + off)]
    }
    function clamp(v, lo, hi) { return Math.max(lo, Math.min(hi, v)) }
    function r3(v) { return Math.round(v * 1000) / 1000 }
    function setBox(x, y, w, h) {
        const nx = clamp(x, 0, 1), ny = clamp(y, 0, 1)
        edited({ shape: kind, box: [r3(nx), r3(ny), r3(clamp(w, 0.01, 1 - nx)), r3(clamp(h, 0.01, 1 - ny))], tail: null, tip: null, point: null })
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
    // the shape as polylines (an ellipse in 48 steps), in this item's pixels
    readonly property var paths: {
        const out = []
        if (kind === "box") {
            out.push([Qt.point(bx, by), Qt.point(bx + bw, by), Qt.point(bx + bw, by + bh), Qt.point(bx, by + bh), Qt.point(bx, by)])
        } else if (kind === "circle" || kind === "point") {
            const cx = kind === "point" ? pt[0] * width : bx + bw / 2, cy = kind === "point" ? pt[1] * height : by + bh / 2
            const rx = kind === "point" ? ring : bw / 2, ry = kind === "point" ? ring : bh / 2
            const ring_ = []
            for (let i = 0; i <= 48; i++) {
                const a = i / 48 * Math.PI * 2
                ring_.push(Qt.point(cx + rx * Math.cos(a), cy + ry * Math.sin(a)))
            }
            out.push(ring_)
        } else if (kind === "arrow") {
            const x2 = tp[0] * width, y2 = tp[1] * height
            out.push([Qt.point(tl[0] * width, tl[1] * height), Qt.point(x2, y2)])
            out.push([Qt.point(head[0], head[1]), Qt.point(x2, y2), Qt.point(head[2], head[3])])
        }
        return out
    }

    Rectangle { // the note's number
        visible: vs.number > 0 && !vs.small && vs.kind !== ""
        readonly property real ax: vs.kind === "arrow" ? vs.tl[0] * vs.width : vs.kind === "point" ? vs.pt[0] * vs.width + vs.ring : vs.bx
        readonly property real ay: vs.kind === "arrow" ? vs.tl[1] * vs.height : vs.kind === "point" ? vs.pt[1] * vs.height - vs.ring : vs.by
        x: vs.clamp(ax - width / 2, 0, vs.width - width)
        y: vs.clamp(ay - height / 2, 0, vs.height - height)
        width: 20; height: 20; radius: 10
        color: Ui.accent
        border.color: Qt.rgba(0, 0, 0, 0.5)
        Text { anchors.centerIn: parent; textFormat: Text.PlainText; text: vs.number; color: Ui.accentText; font.pixelSize: Ui.fontSmall; font.bold: true }
    }

    // ---- editing: drag inside to move, the handles to resize (an arrow: its ends) ----
    Item {
        id: mover
        visible: vs.editable && (vs.kind === "box" || vs.kind === "circle")
        x: vs.bx; y: vs.by; width: vs.bw; height: vs.bh
        property var start: null
        HoverHandler { cursorShape: Qt.SizeAllCursor }
        DragHandler {
            target: null
            onActiveChanged: mover.start = active ? vs.b.slice() : null
            onTranslationChanged: if (mover.start) vs.setBox(vs.clamp(mover.start[0] + translation.x / vs.width, 0, 1 - mover.start[2]),
                                                             vs.clamp(mover.start[1] + translation.y / vs.height, 0, 1 - mover.start[3]),
                                                             mover.start[2], mover.start[3])
        }
    }
    Repeater { // a box's and a circle's corners
        model: vs.editable && (vs.kind === "box" || vs.kind === "circle") ? 4 : 0
        Rectangle {
            id: corner
            required property int index
            readonly property bool atRight: index === 1 || index === 2
            readonly property bool atBottom: index >= 2
            x: (atRight ? vs.bx + vs.bw : vs.bx) - 4
            y: (atBottom ? vs.by + vs.bh : vs.by) - 4
            width: 8; height: 8; radius: 2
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
                    vs.setBox(x0, y0, x1 - x0, y1 - y0)
                }
            }
        }
    }
    Repeater { // an arrow's ends, a point
        model: !vs.editable ? [] : vs.kind === "arrow" ? ["tail", "tip"] : vs.kind === "point" ? ["point"] : []
        Rectangle {
            id: end
            required property string modelData
            readonly property var at: modelData === "tail" ? vs.tl : modelData === "tip" ? vs.tp : vs.pt
            x: at[0] * vs.width - width / 2
            y: at[1] * vs.height - height / 2
            width: modelData === "point" ? 18 : 10; height: width; radius: width / 2
            color: modelData === "point" ? "transparent" : "white"
            border.color: modelData === "point" ? "transparent" : Ui.accent
            property var start: null
            HoverHandler { cursorShape: Qt.SizeAllCursor }
            DragHandler {
                target: null
                onActiveChanged: end.start = active ? end.at.slice() : null
                onTranslationChanged: {
                    if (!end.start) return
                    const p = [vs.r3(vs.clamp(end.start[0] + translation.x / vs.width, 0, 1)), vs.r3(vs.clamp(end.start[1] + translation.y / vs.height, 0, 1))]
                    const s = { shape: vs.kind, box: null, tail: vs.shape.tail || null, tip: vs.shape.tip || null, point: vs.shape.point || null }
                    s[end.modelData] = p
                    vs.edited(s)
                }
            }
        }
    }
}
