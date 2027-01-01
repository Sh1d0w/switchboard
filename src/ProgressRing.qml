import QtQuick

// A ring that fills with value (0 to 1).
Canvas {
    id: ring
    property real value: 0
    property color tint: Ui.accent
    property color track: Ui.fillHot
    property real line: 2
    property real drawn: value
    Behavior on drawn { enabled: !Ui.still; NumberAnimation { duration: 400; easing.type: Easing.OutCubic } }
    onDrawnChanged: requestPaint()
    onTintChanged: requestPaint()
    onTrackChanged: requestPaint()
    onVisibleChanged: if (visible) requestPaint()
    onPaint: {
        const c = getContext("2d")
        c.reset()
        const r = (width - line) / 2
        c.lineWidth = line
        c.strokeStyle = track
        c.beginPath(); c.arc(width / 2, height / 2, r, 0, Math.PI * 2); c.stroke()
        c.strokeStyle = tint
        c.lineCap = "round"
        c.beginPath(); c.arc(width / 2, height / 2, r, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * Math.max(0.02, Math.min(1, drawn))); c.stroke()
    }
}
