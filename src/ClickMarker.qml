import QtQuick
import QtQuick.Shapes

// Where the last click on a browser's page landed, centred on it. The agent's: a pointer whose tip
// is the point, with its name; a user's (mine): a ring in the second colour. The stream reports
// clicks only, so nothing moves between two: each one lands where it was, its ring opening once
// (a still ring when the desktop asks for reduced motion).
//   ClickMarker { seq: click.seq; roomRight: 200; roomBelow: 80 }
Item {
    id: marker
    property int seq: 0 // the click's row in the log: another one lands again
    property bool mine: false
    property real roomRight: 1000 // from the point to the picture's edges: the name stays inside
    property real roomBelow: 1000
    property int nameMs: 2600 // the name goes first, then the point (DeviceScreen.lastClick)
    readonly property bool named: !mine && naming
    property bool naming: false
    readonly property alias landing: open.running
    readonly property color tone: mine ? Ui.link : Ui.accent
    width: 26; height: 26

    function land() {
        naming = true
        nameGone.restart()
        if (Ui.still) { open.stop(); ring.scale = 1; tip.scale = 1; ring.opacity = 1 }
        else open.restart()
    }
    onSeqChanged: if (seq > 0) Qt.callLater(land) // (once `mine` is this click's too)
    onVisibleChanged: if (!visible) open.complete()
    Component.onCompleted: if (seq > 0) land()
    Timer { id: nameGone; interval: marker.nameMs; onTriggered: marker.naming = false }

    Rectangle {
        id: ring
        objectName: "clickMarkerRing"
        anchors.fill: parent
        opacity: marker.mine || Ui.still ? 1 : 0
        radius: height / 2
        color: marker.mine ? Qt.alpha(marker.tone, 0.2) : "transparent"
        border.color: Qt.alpha(Ui.pageInk, 0.55) // (dark edges: the tone alone is lost on a light page)
        border.width: 4
        Rectangle { anchors.fill: parent; anchors.margins: 1; radius: height / 2; color: "transparent"; border.color: marker.tone; border.width: 2 }
        Rectangle { visible: marker.mine; anchors.centerIn: parent; width: 6; height: 6; radius: width / 2; color: marker.tone }
    }
    ParallelAnimation {
        id: open
        NumberAnimation { target: ring; property: "scale"; from: 0.3; to: marker.mine ? 1 : 1.85; duration: Ui.slow; easing.type: Easing.OutCubic }
        NumberAnimation { target: ring; property: "opacity"; from: 1; to: marker.mine ? 1 : 0; duration: Ui.slow; easing.type: Easing.InQuad }
        SequentialAnimation {
            NumberAnimation { target: tip; property: "scale"; from: 1; to: 0.82; duration: Ui.fast / 2 }
            NumberAnimation { target: tip; property: "scale"; to: 1; duration: Ui.fast; easing.type: Easing.OutCubic }
        }
    }

    // the pointer, its point on the click
    Item {
        id: tip
        objectName: "clickMarkerTip"
        visible: !marker.mine
        x: marker.width / 2; y: marker.height / 2
        width: 0; height: 0
        Shape {
            x: -1.5; y: -1.6
            width: 32; height: 36
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: Ui.pageHalo; strokeWidth: 4.4; joinStyle: ShapePath.RoundJoin; fillColor: Ui.pageHalo
                PathSvg { path: "M2 2Q1 1 1.3 4L6.1 30Q6.6 33 8.6 31L15 22 26 21Q29 20 26 18Z" }
            }
            ShapePath {
                strokeColor: Ui.pageInk; strokeWidth: 2.2; joinStyle: ShapePath.RoundJoin; fillColor: marker.tone
                PathSvg { path: "M2 2Q1 1 1.3 4L6.1 30Q6.6 33 8.6 31L15 22 26 21Q29 20 26 18Z" }
            }
            ShapePath {
                strokeWidth: -1; fillColor: Ui.pageInk
                PathSvg { path: "M7 11 19 19 13 19 9 24Z" }
            }
        }
    }
    Rectangle {
        objectName: "clickMarkerName"
        readonly property bool leftward: marker.roomRight < width + 20
        readonly property bool above: marker.roomBelow < height + 26
        x: marker.width / 2 + (leftward ? -width - 6 : 15)
        y: marker.height / 2 + (above ? -height - 6 : 22)
        width: name.implicitWidth + 20
        height: 24
        radius: height / 2
        topLeftRadius: leftward || above ? radius : 3
        color: Ui.accent
        border.color: Ui.sidebar
        opacity: marker.named ? 1 : 0
        Behavior on opacity { enabled: !Ui.still; NumberAnimation { duration: Ui.normal } }
        Text {
            id: name
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: qsTr("Agent")
            color: Ui.accentText
            font.pixelSize: Ui.fontSmall
            font.weight: Font.Bold
        }
    }
}
