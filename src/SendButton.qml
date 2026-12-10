import QtQuick
import QtQuick.Controls

// One round button: an arrow when there's something to send, a stop square while the agent
// works (with a turning ring), dimmed when there's nothing to do.
Item {
    id: sb
    property bool hasText: false
    property bool working: false
    property bool queued: false // sent, waiting for its files to finish uploading
    signal send()
    signal stop()
    readonly property bool stopMode: working && !hasText
    readonly property bool enabledState: hasText || working
    implicitWidth: 36
    implicitHeight: 36

    Rectangle {
        id: disc
        anchors.fill: parent
        radius: width / 2
        color: sb.stopMode ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.18) : sb.hasText ? Ui.accent : Ui.selection
        scale: tap.pressed ? 0.9 : hover.hovered && sb.enabledState ? 1.06 : 1
        Behavior on color { ColorAnimation { duration: Ui.normal } }
        Behavior on scale { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutBack } }
    }
    Spinner { anchors.centerIn: parent; size: 32; running: sb.stopMode && !sb.queued; tint: Ui.bad }
    Spinner { anchors.centerIn: parent; size: 32; running: sb.queued; tint: Ui.accent }
    Icon { // arrow
        anchors.centerIn: parent
        name: "arrow-up"
        size: 18
        color: sb.hasText ? Ui.accentText : Ui.muted
        opacity: sb.stopMode ? 0 : 1
        rotation: sb.stopMode ? -90 : 0
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    }
    Rectangle { // stop square
        anchors.centerIn: parent
        width: 10; height: 10; radius: 2
        color: Ui.bad
        opacity: sb.stopMode ? 1 : 0
        scale: sb.stopMode ? 1 : 0.3
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
    }
    HoverHandler { id: hover; cursorShape: sb.enabledState ? Qt.PointingHandCursor : Qt.ArrowCursor }
    ToolTip.visible: sb.queued && hover.hovered
    ToolTip.text: qsTr("Sends when the upload finishes")
    ToolTip.delay: 300
    TapHandler { id: tap; onTapped: sb.stopMode ? sb.stop() : sb.hasText ? sb.send() : undefined }
}
