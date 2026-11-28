import QtQuick

// An agent's state at a glance, like herdr: a symbol and a word, coloured by urgency.
//   working ● (pulsing)   needs you ◆   queued ◌   idle ○   done ✓   stopped ■   error ✕
Row {
    id: s
    property string state: "idle"
    property bool compact: false // symbol only
    property bool wordOnly: false
    spacing: 5
    readonly property color tint: ({ working: Ui.accent, needs: Ui.bad, queued: Ui.warn, done: Ui.ok, error: Ui.bad })[state] || Ui.muted
    readonly property string word: ({ working: qsTr("working"), needs: qsTr("needs you"), queued: qsTr("queued"), idle: qsTr("idle"),
                                       done: qsTr("done"), stopped: qsTr("stopped"), error: qsTr("error"), starting: qsTr("starting") })[state] || state

    Item {
        visible: !s.wordOnly
        width: 12; height: 12
        anchors.verticalCenter: parent.verticalCenter
        StatusLamp {
            anchors.centerIn: parent
            visible: s.state === "working" || s.state === "starting"
            status: "running"
        }
        Text {
            anchors.centerIn: parent
            visible: !(s.state === "working" || s.state === "starting")
            text: ({ needs: "◆", queued: "◌", idle: "○", done: "✓", stopped: "■", error: "✕" })[s.state] || "○"
            color: s.tint
            font.pixelSize: s.state === "stopped" ? 8 : 11
            font.bold: s.state === "needs" || s.state === "done"
            SequentialAnimation on opacity { // needs-you gently blinks until handled
                running: s.state === "needs"
                loops: Animation.Infinite
                NumberAnimation { to: 0.35; duration: 700; easing.type: Easing.InOutQuad }
                NumberAnimation { to: 1; duration: 700; easing.type: Easing.InOutQuad }
            }
        }
    }
    Text {
        visible: !s.compact
        anchors.verticalCenter: parent.verticalCenter
        text: s.word
        color: s.tint
        font.pixelSize: Ui.fontSmall - 1
        font.weight: s.state === "needs" || s.state === "working" ? Font.DemiBold : Font.Normal
    }
}
