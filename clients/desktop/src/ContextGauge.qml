import QtQuick
import QtQuick.Controls

// How full the chat's context is, and how fast the model decodes (over its recent answers),
// e.g. a short bar, then "42k / 128k · 58 tok/s". The agent compacts the conversation before it's full.
Row {
    id: g
    property var stats: ({})
    readonly property real used: stats.limit ? Math.min(1, stats.context / stats.limit) : 0
    readonly property color tint: used > 0.85 ? Ui.bad : used > 0.6 ? Ui.warn : Ui.accent
    visible: stats.limit !== undefined
    spacing: 6

    function k(n) { return n >= 1e6 ? (n / 1e6).toLocaleString(Qt.locale(), 'f', n >= 1e7 ? 0 : 1) + "M" : n >= 1000 ? Math.round(n / 1000) + "k" : String(n || 0) }

    Rectangle { // the gauge
        anchors.verticalCenter: parent.verticalCenter
        width: 46; height: 6; radius: 3
        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.25)
        Rectangle {
            width: Math.max(parent.height, parent.width * g.used)
            height: parent.height
            radius: 3
            color: g.tint
            Behavior on width { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
            Behavior on color { ColorAnimation { duration: Ui.normal } }
        }
    }
    Text {
        textFormat: Text.PlainText
        anchors.verticalCenter: parent.verticalCenter
        text: g.k(g.stats.context) + " / " + g.k(g.stats.limit) + (g.stats.known ? "" : "?")
              + (g.stats.tps > 0 ? "  ·  " + qsTr("%1 tok/s").arg(Math.round(g.stats.tps)) : "")
        color: Ui.muted
        font.pixelSize: Ui.fontSmall
        font.family: Ui.mono
    }
    HoverHandler { id: gh }
    ToolTip.visible: gh.hovered
    ToolTip.delay: 300
    ToolTip.text: qsTr("Context: %1 of %2 tokens (%3%)").arg(Number(g.stats.context || 0).toLocaleString(Qt.locale(), 'f', 0))
                      .arg(Number(g.stats.limit || 0).toLocaleString(Qt.locale(), 'f', 0)).arg(Math.round(g.used * 100))
                  + (g.stats.known ? "" : "\n" + qsTr("The model's context size isn't known: set it in Settings → Models."))
                  + "\n" + qsTr("Last answer: %1 tokens").arg(g.stats.output || 0)
                  + (g.stats.ttft_ms > 0 ? ", " + qsTr("first token after %1 s").arg((g.stats.ttft_ms / 1000).toLocaleString(Qt.locale(), 'f', 1)) : "")
                  + (g.stats.tps > 0 ? "\n" + qsTr("Decoding: %1 tok/s over the recent answers").arg(Math.round(g.stats.tps)) : "")
                  + "\n" + qsTr("The conversation is summarised automatically before the context is full.")
                  + (g.stats.compactions ? " " + qsTr("Summarised so far: %1").arg(g.stats.compactions) : "")
}
