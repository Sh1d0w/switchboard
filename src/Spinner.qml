import QtQuick

// A thin rotating arc; used for running tools and busy buttons. still: the arc without its turn.
Item {
    id: sp
    property bool running: true
    property bool still: false
    property int size: 12
    property color tint: Ui.accentInk
    width: size
    height: size
    visible: running
    Canvas {
        id: arc
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            ctx.lineWidth = Math.max(1.5, sp.size / 8);
            ctx.strokeStyle = sp.tint;
            ctx.lineCap = "round";
            ctx.beginPath();
            ctx.arc(width / 2, height / 2, width / 2 - ctx.lineWidth, 0, Math.PI * 1.4);
            ctx.stroke();
        }
        RotationAnimation on rotation { running: sp.running && sp.visible && !sp.still; from: 0; to: 360; duration: 900; loops: Animation.Infinite }
    }
    onTintChanged: arc.requestPaint()
}
