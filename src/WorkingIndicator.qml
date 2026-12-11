import QtQuick

// Shown under the transcript while the agent works: three soft bouncing dots and what it
// is doing (a shell command: "Running <command> · 2m 10s", ticking: CHAT-019). Fades away when
// the turn ends.
Item {
    id: wi
    property bool active: false
    property real columnWidth: 760
    height: active ? 40 : 0
    opacity: active ? 1 : 0
    property bool animated: true // false: changes show at once (a chat being opened)
    property string text: ""     // what it says ("": the running command, the agent's activity, or Working)
    property double now: Date.now()
    readonly property var command: backend.command
    readonly property bool commandShown: wi.text === "" && !!command.id
    // (the command's line, read again each second and when the command changes; "" when none)
    readonly property string commandLine: commandShown && command.since ? backend.commandLine(now) : ""
    // (only while it shows, in a window that isn't hidden or minimized)
    Timer { running: wi.active && wi.commandShown && wi.Window.visibility !== Window.Hidden && wi.Window.visibility !== Window.Minimized; repeat: true; interval: 1000; triggeredOnStart: true; onTriggered: wi.now = Date.now() }
    Behavior on height { enabled: wi.animated; NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    Behavior on opacity { enabled: wi.animated; NumberAnimation { duration: Ui.normal } }
    Row {
        x: (wi.width - Math.min(wi.columnWidth, wi.width - 48)) / 2
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        PulseDots {
            anchors.verticalCenter: parent.verticalCenter
            running: wi.active
        }
        Text {
            textFormat: Text.PlainText
            anchors.verticalCenter: parent.verticalCenter
            objectName: "workingText"
            text: wi.text || wi.commandLine || backend.activity || qsTr("Working")
            font.features: { "tnum": 1 }
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
            font.italic: true
        }
    }
}
