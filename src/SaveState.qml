import QtQuick

// What a Download button shows: its icon is a ring with a Stop while the file comes, then a
// check for 2 s. Put it in the button, over its icon:
//   IconButton { icon: save.icon; tip: save.tip; onClicked: save.click(() => …)
//                SaveState { id: save; file: … } }
DownloadInfo {
    id: save
    kind: "Save"
    property color tint: Ui.accent
    property color track: Ui.fillHot
    property int size: 22
    property bool ended: false
    readonly property string icon: showing ? "x" : ended ? "check" : "download"
    readonly property string tip: showing ? [qsTr("Stop the download"), sizes].filter((s) => s !== "").join(" · ")
                                : phase === "stopped" || (phase === "failed" && info.received > 0) ? qsTr("Resume the download · %1").arg(sizes) : qsTr("Download")
    // a click: stops one under way (what came is kept), else begins one
    function click(begin) {
        if (active)
            stop()
        else
            begin()
    }
    anchors.centerIn: parent
    width: size; height: size
    onPhaseChanged: { ended = phase === "done" && info.recent && info.opened; if (ended) over.restart() }
    Timer { id: over; interval: 2000; onTriggered: save.ended = false }
    ProgressRing {
        anchors.fill: parent
        visible: save.showing
        value: save.fraction
        tint: save.phase === "waiting" ? Ui.warn : save.tint
        track: save.track
    }
}
