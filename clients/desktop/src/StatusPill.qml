import QtQuick

// The chat's state as a small pill, in the sidebar's words: a breathing dot and what it's
// doing while it works; needs you, queued, idle, done, stopped or error otherwise.
Rectangle {
    id: pill
    property string status: "idle"   // the chat's own status
    property string agentState: ""    // Backend::stateOf: needs > working > queued > status ("" uses status)
    property string activity: ""      // what a working chat is doing now
    property var start: null          // a start under way: its step (Ui.startLabel)
    readonly property string shown: agentState !== "" ? agentState
                                  : status === "running" || status === "starting" ? "working" : (status || "idle")
    readonly property bool working: shown === "working"
    readonly property color tint: ({ working: Ui.accent, needs: Ui.bad, queued: Ui.warn, done: Ui.ok, error: Ui.bad })[shown] || Ui.muted
    implicitWidth: row.implicitWidth + 18
    implicitHeight: 20
    radius: 10
    color: Qt.rgba(tint.r, tint.g, tint.b, working || shown === "needs" ? 0.16 : 0.1)
    Behavior on color { ColorAnimation { duration: Ui.normal } }
    Behavior on implicitWidth { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    clip: true
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        StatusLamp {
            visible: pill.shown !== "needs" && pill.shown !== "queued"
            status: pill.working ? "running" : pill.shown
            anchors.verticalCenter: parent.verticalCenter
        }
        Icon { // as in the sidebar
            visible: pill.shown === "needs" || pill.shown === "queued"
            name: pill.shown === "needs" ? "circle-alert" : "clock"
            size: 12
            color: pill.tint
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            textFormat: Text.PlainText
            text: pill.working ? (pill.status === "starting" ? Ui.startLabel(pill.start) : pill.activity || qsTr("Working"))
                : ({ needs: qsTr("Needs you"), queued: qsTr("Queued"), idle: qsTr("Idle"), done: qsTr("Done"),
                     stopped: qsTr("Stopped"), error: qsTr("Error") })[pill.shown] || qsTr("Idle")
            color: Qt.lighter(pill.tint, 1.1)
            font.pixelSize: Ui.fontSmall
            elide: Text.ElideRight
            width: Math.min(implicitWidth, 360)
        }
    }
}
