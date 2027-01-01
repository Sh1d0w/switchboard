import QtQuick

// A short message that rises in at the bottom and fades away; it can carry one action (a
// link-like word after it: "Saved Plan.html · Show in folder"), which stays a little longer.
// stay: until the next message (one on something still going on).
Rectangle {
    id: toast
    property string message: ""
    property bool shown: false
    property string actionText: ""
    property var onAction: null
    function show(msg, action, run, stay) {
        message = msg
        actionText = action || ""
        onAction = run || null
        shown = true
        hide.interval = actionText ? 6000 : 3600
        if (stay)
            hide.stop()
        else
            hide.restart()
    }
    anchors.horizontalCenter: parent.horizontalCenter
    y: parent.height - (shown ? height + 28 : 0)
    opacity: shown ? 1 : 0
    visible: opacity > 0
    width: Math.min(row.implicitWidth + 32, parent.width - 40)
    height: row.implicitHeight + 18
    radius: Ui.cardCorner
    color: Ui.raised
    border.color: Ui.line
    z: 100
    Behavior on y { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
    // a click on one with an action never reaches what is under it (over the picture viewer, whose
    // background closes it, "Show in folder" would close the viewer too); a plain one is in no one's way
    MouseArea { anchors.fill: parent; enabled: toast.actionText !== "" }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 10
        Text {
            textFormat: Text.PlainText
            id: label
            width: Math.min(implicitWidth, toast.parent.width - 72 - (act.visible ? act.implicitWidth + 10 : 0))
            text: toast.message
            color: Ui.strong
            font.pixelSize: Ui.fontBody
            wrapMode: Text.Wrap
        }
        Text {
            id: act
            objectName: "toastAction"
            visible: toast.actionText !== ""
            textFormat: Text.PlainText
            text: toast.actionText
            color: Ui.accentInk
            font.pixelSize: Ui.fontBody
            font.underline: actHover.hovered
            HoverHandler { id: actHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: toast.act() }
        }
    }
    function act() {
        const run = onAction
        shown = false
        if (typeof run === "function")
            run()
    }
    Timer { id: hide; interval: 3600; onTriggered: toast.shown = false }
}
