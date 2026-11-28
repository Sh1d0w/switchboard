import QtQuick

// An agent's state at a glance, like herdr: a symbol and a word, coloured by urgency.
//   working ● (pulsing)   needs you ◆   queued ◌   idle ○   done ✓   stopped ■   error ✕
Row {
    id: s
    property string agentState: "idle"
    property bool compact: false // symbol only
    property bool wordOnly: false
    spacing: 5
    readonly property color tint: ({ working: Ui.accent, needs: Ui.bad, queued: Ui.warn, done: Ui.ok, error: Ui.bad })[agentState] || Ui.muted
    readonly property string word: ({ working: qsTr("working"), needs: qsTr("needs you"), queued: qsTr("queued"), idle: qsTr("idle"),
                                       done: qsTr("done"), stopped: qsTr("stopped"), error: qsTr("error"), starting: qsTr("starting") })[agentState] || agentState

    Item {
        visible: !s.wordOnly
        width: 12; height: 12
        anchors.verticalCenter: parent.verticalCenter
        StatusLamp {
            anchors.centerIn: parent
            visible: s.agentState === "working" || s.agentState === "starting"
            status: "running"
        }
        Text {
            textFormat: Text.PlainText
            anchors.centerIn: parent
            visible: !(s.agentState === "working" || s.agentState === "starting")
            text: ({ needs: "◆", queued: "◌", idle: "○", done: "✓", stopped: "■", error: "✕" })[s.agentState] || "○"
            color: s.tint
            font.pixelSize: s.agentState === "stopped" ? 8 : 11
            font.bold: s.agentState === "needs" || s.agentState === "done"
            SequentialAnimation on opacity { // needs-you gently blinks until handled
                running: s.agentState === "needs"
                loops: Animation.Infinite
                NumberAnimation { to: 0.35; duration: 700; easing.type: Easing.InOutQuad }
                NumberAnimation { to: 1; duration: 700; easing.type: Easing.InOutQuad }
            }
        }
    }
    Text {
        textFormat: Text.PlainText
        visible: !s.compact
        anchors.verticalCenter: parent.verticalCenter
        text: s.word
        color: s.tint
        font.pixelSize: Ui.fontSmall - 1
        font.weight: s.agentState === "needs" || s.agentState === "working" ? Font.DemiBold : Font.Normal
    }
}
