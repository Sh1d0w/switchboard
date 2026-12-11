import QtQuick
import QtQuick.Controls

// The chat's state as a small pill, in the sidebar's words: a breathing dot and what it's
// doing while it works; needs you, queued, idle, done, stopped, error or waiting for the model
// (muted, an unplug icon: it carries on by itself when the model answers) otherwise.
// It keeps one width whatever it says (sized for the longest of its words, measured in the
// font, so translations count; longer text, such as a machine's or a tool's name, elides and
// shows whole on hover), its dot and words start at its left edge and figures are tabular:
// nothing beside it in the header moves as the state or the activity changes.
//   compact: the chat header's slim form — the state word only, sized to its text (the words
//   a working chat does or a start's steps stay in the tooltip, which then always shows).
Rectangle {
    id: pill
    property string status: "idle"   // the chat's own status
    property string agentState: ""    // Backend::stateOf: needs > working > queued > status ("" uses status)
    property string activity: ""      // what a working chat is doing now
    property var start: null          // a start under way: its step (Ui.startLabel)
    property bool compact: false
    readonly property string shown: agentState !== "" ? agentState
                                  : status === "running" || status === "starting" ? "working" : (status || "idle")
    readonly property bool working: shown === "working"
    readonly property color tint: ({ working: Ui.accent, needs: Ui.bad, queued: Ui.warn, done: Ui.ok, error: Ui.bad })[shown] || Ui.muted
    readonly property string label: working ? (status === "starting" ? Ui.startLabel(start) : activity || qsTr("Working"))
        : ({ needs: qsTr("Needs you"), queued: qsTr("Queued"), idle: qsTr("Idle"), done: qsTr("Done"),
             stopped: qsTr("Stopped"), error: qsTr("Error"), waiting: qsTr("Waiting for the model") })[shown] || qsTr("Idle")
    // the compact pill's word: the state alone, never the activity or a start's step
    readonly property string shortLabel: ({ working: qsTr("Working"), needs: qsTr("Needs you"), queued: qsTr("Queued"),
                                           idle: qsTr("Idle"), done: qsTr("Done"), stopped: qsTr("Stopped"),
                                           error: qsTr("Error"), waiting: qsTr("Waiting") })[shown] || qsTr("Idle")
    // The words it may say, the widest of which sets the text's room: its states, every step
    // of a start (Ui.startWords) and everything a working chat does (activityWords: the chat
    // header gives backend.activityWords(), the one list ChatModel::stage answers from). They
    // are read where they're defined, in the language showing, never copied here.
    property var activityWords: []
    // (Array.from: a list from C++ is no JS array, and concat would add it as one element)
    readonly property var sizedFor: [qsTr("Needs you"), qsTr("Queued"), qsTr("Idle"), qsTr("Done"), qsTr("Stopped"), qsTr("Error"), qsTr("Working"),
                                     qsTr("Waiting for the model")]
                                        .concat(Ui.startWords(), Array.from(activityWords || []))
    readonly property bool truncated: words.truncated // (the words don't fit: the tooltip has them whole)
    readonly property real textRoom: {
        if (compact)
            return Math.ceil(metrics.advanceWidth(shortLabel)) + 2 // (sized to the state word alone)
        let w = 0
        for (const t of sizedFor) w = Math.max(w, metrics.advanceWidth(t))
        return Math.ceil(Math.min(w, Ui.fontSmall * 22)) + 2
    }
    FontMetrics { id: metrics; font.pixelSize: Ui.fontSmall; font.features: { "tnum": 1 } }
    implicitWidth: 9 + 12 + 6 + textRoom + 9 // padding, the dot's (or icon's) room, the gap, the words, padding
    // The compact pill's width with the narrowest word it may say (Idle, in English): the chat
    // header measures its form with this, never with the word showing, so a state changing
    // (Idle, then Stopped) never flips the form. A wider word takes its few pixels from the
    // model chip's name (the row's other giving item), never from the title's stub.
    readonly property real compactNarrowest: {
        let w = Infinity
        for (const t of [qsTr("Working"), qsTr("Needs you"), qsTr("Queued"), qsTr("Idle"), qsTr("Done"), qsTr("Stopped"), qsTr("Error"), qsTr("Waiting")])
            w = Math.min(w, metrics.advanceWidth(t))
        return 9 + 12 + 6 + Math.ceil(w) + 2 + 9
    }
    implicitHeight: 20
    radius: 10
    color: Qt.rgba(tint.r, tint.g, tint.b, working || shown === "needs" ? 0.16 : 0.1)
    Behavior on color { ColorAnimation { duration: Ui.normal } }
    clip: true
    HoverHandler { id: hover }
    // (compact: the tooltip carries what the pill doesn't show — the activity, a start's step)
    ToolTip.visible: hover.hovered && (words.truncated || (compact && label !== shortLabel))
    ToolTip.text: pill.label
    ToolTip.delay: 400
    // (a screen reader hears the whole state, cut off or not)
    Accessible.role: Accessible.StaticText
    Accessible.name: pill.label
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
                visible: pill.shown !== "needs" && pill.shown !== "queued" && pill.shown !== "waiting"
                status: pill.working ? "running" : pill.shown
                anchors.centerIn: parent
            }
            Icon { // as in the sidebar
                visible: pill.shown === "needs" || pill.shown === "queued" || pill.shown === "waiting"
                name: pill.shown === "needs" ? "circle-alert" : pill.shown === "waiting" ? "unplug" : "clock"
                size: 12
                color: pill.tint
                anchors.centerIn: parent
            }
        }
        Text {
            id: words
            textFormat: Text.PlainText
            text: pill.compact ? pill.shortLabel : pill.label
            color: Qt.lighter(pill.tint, 1.1)
            font.pixelSize: Ui.fontSmall
            font.features: { "tnum": 1 }
            elide: Text.ElideRight
            width: pill.textRoom
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
