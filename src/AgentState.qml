import QtQuick

// An agent's state at a glance, like herdr: an icon and a word, coloured by urgency.
//   working: a pulsing lamp; needs you: circle-alert (blinking); queued: clock; idle: circle;
//   done: circle-check; stopped: square; error: circle-x; waiting for the model (it couldn't be
//   reached: the chat carries on by itself, nothing to do): unplug, muted
Row {
    id: s
    property string agentState: "idle"
    property bool compact: false // symbol only
    property bool wordOnly: false
    spacing: 5
    readonly property color tint: ({ working: Ui.accentInk, starting: Ui.accentInk, needs: Ui.bad, queued: Ui.warn, done: Ui.ok, error: Ui.bad })[agentState] || Ui.muted
    readonly property string word: ({ working: qsTr("working"), needs: qsTr("needs you"), queued: qsTr("queued"), idle: qsTr("idle"),
                                       done: qsTr("done"), stopped: qsTr("stopped"), error: qsTr("error"), starting: qsTr("starting"),
                                       waiting: qsTr("waiting for the model") })[agentState] || agentState

    Item {
        visible: !s.wordOnly
        width: 14; height: 14
        anchors.verticalCenter: parent.verticalCenter
        StatusLamp {
            anchors.centerIn: parent
            visible: s.agentState === "working" || s.agentState === "starting"
            status: "running"
        }
        Icon {
            id: symbol
            anchors.centerIn: parent
            visible: !(s.agentState === "working" || s.agentState === "starting")
            name: ({ needs: "circle-alert", queued: "clock", idle: "circle", done: "circle-check", stopped: "square", error: "circle-x", waiting: "unplug" })[s.agentState] || "circle"
            size: s.agentState === "idle" || s.agentState === "stopped" ? 12 : 14
            color: s.tint
            SequentialAnimation on opacity { // needs-you gently blinks until handled
                running: s.agentState === "needs" && symbol.visible
                loops: Animation.Infinite
                NumberAnimation { to: 0.35; duration: 700; easing.type: Easing.InOutQuad }
                NumberAnimation { to: 1; duration: 700; easing.type: Easing.InOutQuad }
                onStopped: symbol.opacity = 1 // handled mid-blink: back to full
            }
        }
    }
    Text {
        textFormat: Text.PlainText
        visible: !s.compact
        anchors.verticalCenter: parent.verticalCenter
        text: s.word
        color: s.tint
        font.pixelSize: Ui.fontSmall
        font.weight: s.agentState === "needs" || s.agentState === "working" ? Font.DemiBold : Font.Normal
    }
}
