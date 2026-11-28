import QtQuick

// A tick that draws itself (stroke from the short side up), or a cross.
Canvas {
    id: cm
    property color tint: "white"
    property bool cross: false
    property bool shown: false
    property real progress: shown ? 1 : 0 // how much is drawn
    Behavior on progress { NumberAnimation { duration: 340; easing.type: Easing.OutCubic } }
    width: 12; height: 12
    onProgressChanged: requestPaint()
    onAvailableChanged: requestPaint()
    onTintChanged: requestPaint()
    onPaint: {
        const c = getContext("2d")
        c.reset()
        if (progress <= 0) return
        c.lineWidth = 2
        c.lineCap = "round"
        c.lineJoin = "round"
        c.strokeStyle = tint
        c.beginPath()
        if (cross) {
            const p = progress
            c.moveTo(2, 2); c.lineTo(2 + 8 * Math.min(1, p * 2), 2 + 8 * Math.min(1, p * 2))
            if (p > 0.5) { const q = (p - 0.5) * 2; c.moveTo(10, 2); c.lineTo(10 - 8 * q, 2 + 8 * q) }
        } else {
            // two legs: (1.5,6.5) -> (4.5,9.5) -> (10.5,2.5); the first is shorter
            const a = Math.min(1, progress / 0.35), b = Math.max(0, (progress - 0.35) / 0.65)
            c.moveTo(1.5, 6.5)
            c.lineTo(1.5 + 3 * a, 6.5 + 3 * a)
            if (b > 0) c.lineTo(4.5 + 6 * b, 9.5 - 7 * b)
        }
        c.stroke()
    }
}
