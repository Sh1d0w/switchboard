import QtQuick

// A download's ring with its percentage in it.
ProgressRing {
    id: ring
    property DownloadInfo download
    property real size: 52
    width: size; height: size
    line: size / 14
    value: download.fraction
    tint: download.phase === "waiting" ? Ui.warn : download.phase === "failed" ? Ui.bad : download.phase === "stopped" ? Ui.muted : Ui.accent
    Text {
        objectName: "ringPercent"
        anchors.centerIn: parent
        textFormat: Text.PlainText
        text: qsTr("%1%").arg(Math.floor(ring.download.fraction * 100))
        color: Ui.strong
        font.pixelSize: Ui.fontSmall
        font.weight: Font.DemiBold
        font.features: ({ "tnum": 1 })
    }
}
