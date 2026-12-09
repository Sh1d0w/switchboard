import QtQuick
import QtQuick.Controls

// The chat's state as a small pill, in the sidebar's words: a breathing dot and what it's
// doing while it works; needs you, queued, idle, done, stopped or error otherwise.
// It keeps one width whatever it says (sized for the longest of its words, measured in the
// font, so translations count; longer text, such as a machine's or a tool's name, elides and
// shows whole on hover), its dot and words start at its left edge and figures are tabular:
// nothing beside it in the header moves as the state or the activity changes.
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
    readonly property string label: working ? (status === "starting" ? Ui.startLabel(start) : activity || qsTr("Working"))
        : ({ needs: qsTr("Needs you"), queued: qsTr("Queued"), idle: qsTr("Idle"), done: qsTr("Done"),
             stopped: qsTr("Stopped"), error: qsTr("Error") })[shown] || qsTr("Idle")
    // the words it may say (the states, the start's steps, what a working chat does: the
    // stages of ChatModel::stage), the widest of which sets the text's room
    readonly property var sizedFor: [
        qsTr("Needs you"), qsTr("Queued"), qsTr("Idle"), qsTr("Done"), qsTr("Stopped"), qsTr("Error"), qsTr("Working"),
        Ui.startLabel({ phase: "machine" }), Ui.startLabel({ phase: "image", built: true }), Ui.startLabel({ phase: "repos" }),
        Ui.startLabel({ phase: "pulling", done: 88, total: 88 }), Ui.startLabel({ phase: "workspace" }),
        qsTr("Starting an agent"), qsTr("Waiting for agents"), qsTr("Messaging an agent"), qsTr("Checking on agents"),
        qsTr("Reporting back"), qsTr("Searching the web"), qsTr("Checking connected tools"), qsTr("Using a connected tool"),
        qsTr("Pushing the branch"), qsTr("Opening a pull request"), qsTr("Using project memory"), qsTr("Looking through artifacts"),
        qsTr("Writing an artifact"), qsTr("Updating the plan"), qsTr("Searching the code"), qsTr("Browsing the web")
    ]
    readonly property real textRoom: {
        let w = 0
        for (const t of sizedFor) w = Math.max(w, metrics.advanceWidth(t))
        return Math.ceil(Math.min(w, Ui.fontSmall * 22)) + 2
    }
    FontMetrics { id: metrics; font.pixelSize: Ui.fontSmall; font.features: { "tnum": 1 } }
    implicitWidth: 9 + 12 + 6 + textRoom + 9 // padding, the dot's (or icon's) room, the gap, the words, padding
    implicitHeight: 20
    radius: 10
    color: Qt.rgba(tint.r, tint.g, tint.b, working || shown === "needs" ? 0.16 : 0.1)
    Behavior on color { ColorAnimation { duration: Ui.normal } }
    clip: true
    HoverHandler { id: hover }
    ToolTip.visible: hover.hovered && words.truncated
    ToolTip.text: pill.label
    ToolTip.delay: 400
    Row {
        id: row
        anchors.left: parent.left // (mirrored: the right)
        anchors.leftMargin: 9
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        Item { // the dot or the icon, in the same room
            width: 12
            height: 12
            anchors.verticalCenter: parent.verticalCenter
            StatusLamp {
                visible: pill.shown !== "needs" && pill.shown !== "queued"
                status: pill.working ? "running" : pill.shown
                anchors.centerIn: parent
            }
            Icon { // as in the sidebar
                visible: pill.shown === "needs" || pill.shown === "queued"
                name: pill.shown === "needs" ? "circle-alert" : "clock"
                size: 12
                color: pill.tint
                anchors.centerIn: parent
            }
        }
        Text {
            id: words
            textFormat: Text.PlainText
            text: pill.label
            color: Qt.lighter(pill.tint, 1.1)
            font.pixelSize: Ui.fontSmall
            font.features: { "tnum": 1 }
            elide: Text.ElideRight
            width: pill.textRoom
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
