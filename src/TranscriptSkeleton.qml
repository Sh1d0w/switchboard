import QtQuick

// What a chat looks like while its history is on its way: the shapes of a few messages and
// a run of steps at the transcript's end, breathing in a wave from the newest up. Laid out
// with anchors, so it mirrors with the rest of the app.
Item {
    id: sk
    property bool running: visible
    property real columnWidth: 760
    Accessible.role: Accessible.Animation
    Accessible.name: qsTr("Loading the chat")

    readonly property color shade: Qt.rgba(Ui.text.r, Ui.text.g, Ui.text.b, 0.09)
    // from the bottom up: the agent's answer, its steps, the message it answered, the turn before…
    readonly property var blocks: [
        { kind: "text", lines: [0.94, 0.88, 0.62] },
        { kind: "work", w: 0.30 },
        { kind: "user", w: 0.42 },
        { kind: "text", lines: [0.9, 0.97, 0.8, 0.44] },
        { kind: "work", w: 0.24 },
        { kind: "user", w: 0.56 },
        { kind: "text", lines: [0.86, 0.5] }
    ]

    Column {
        id: col
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 18
        width: Math.min(sk.columnWidth, sk.width - 48)
        spacing: 18
        Repeater {
            model: sk.blocks.length
            delegate: Item {
                id: block
                required property int index
                readonly property var b: sk.blocks[sk.blocks.length - 1 - index] // (the list is newest first)
                readonly property int wave: sk.blocks.length - 1 - index // 0: the newest, at the bottom
                width: col.width
                height: b.kind === "user" ? 40 : b.kind === "work" ? 26 : b.lines.length * 22 - 10
                opacity: 0.5
                SequentialAnimation on opacity {
                    running: sk.running
                    loops: Animation.Infinite
                    PauseAnimation { duration: block.wave * 110 }
                    NumberAnimation { to: 1; duration: 650; easing.type: Easing.InOutSine }
                    NumberAnimation { to: 0.5; duration: 650; easing.type: Easing.InOutSine }
                    PauseAnimation { duration: (sk.blocks.length - 1 - block.wave) * 110 }
                }
                Rectangle { // the user's bubble, at the far side
                    objectName: "skeletonBubble"
                    visible: block.b.kind === "user"
                    anchors.right: parent.right
                    width: parent.width * (block.b.w || 0)
                    height: parent.height
                    radius: Ui.windowCorner
                    color: Ui.accentSoft
                }
                Rectangle { // a run of the agent's steps: a pill
                    visible: block.b.kind === "work"
                    anchors.left: parent.left
                    width: parent.width * (block.b.w || 0)
                    height: parent.height
                    radius: height / 2
                    color: sk.shade
                }
                Column { // the agent's answer: lines of text
                    visible: block.b.kind === "text"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    spacing: 10
                    Repeater {
                        model: block.b.lines || []
                        delegate: Rectangle {
                            required property var modelData
                            anchors.left: parent.left
                            width: parent.width * modelData
                            height: 12
                            radius: height / 2
                            color: sk.shade
                        }
                    }
                }
            }
        }
    }
}
