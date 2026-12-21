import QtQuick
import QtQuick.Controls

// The sidebar's way into the Control Room, under Operator: a lamp while a run works, and how many
// of the runs' questions wait for you. Shown only while the server has workflows.
Rectangle {
    id: entry
    objectName: "controlRoomEntry"
    signal open()
    property bool on: false
    property int waiting: 0
    property int running: 0
    function reload() {
        if (!backend.workflowsSupported) return
        backend.request("GET", "/control-room", null, (err, d) => {
            if (err || !d) return
            entry.waiting = (d.questions || []).length
            entry.running = (d.live || []).filter(r => r.status === "running").length
        })
    }
    Component.onCompleted: reload()
    Timer { id: soon; interval: 400; onTriggered: entry.reload() }
    Connections {
        target: backend
        function onWorkflowEvent(type, p) { if (type !== "workflow") soon.restart() }
        function onServerChanged() { soon.restart() }
    }

    implicitHeight: 34
    radius: Math.max(Ui.smallRadius, 6)
    color: on ? Ui.selection : hover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Rectangle { visible: entry.on; x: 1; y: 8; width: 3; height: parent.height - 16; radius: 1.5; color: Ui.accent }
    Icon { id: ic; anchors.left: parent.left; anchors.leftMargin: 26; anchors.verticalCenter: parent.verticalCenter; name: "workflow"; size: 15
           color: entry.on ? Ui.accent : hover.hovered ? Ui.strong : Ui.text }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: ic.right; anchors.leftMargin: 10
        anchors.right: badges.left; anchors.rightMargin: 6
        textFormat: Text.PlainText
        text: qsTr("Control Room")
        color: entry.on ? Ui.strong : Ui.text
        font.pixelSize: Ui.fontBody
        font.weight: entry.on ? Font.DemiBold : Font.Normal
        elide: Text.ElideRight
    }
    Row {
        id: badges
        anchors.right: parent.right; anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 7
        StatusLamp { anchors.verticalCenter: parent.verticalCenter; visible: entry.running > 0; status: "running" }
        Rectangle {
            objectName: "controlRoomBadge"
            visible: entry.waiting > 0
            anchors.verticalCenter: parent.verticalCenter
            width: wt.implicitWidth + 12; height: 18; radius: 9
            color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.2)
            Text { id: wt; anchors.centerIn: parent; textFormat: Text.PlainText; text: entry.waiting; color: Ui.warn; font.pixelSize: 11; font.weight: Font.DemiBold }
        }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: entry.open() }
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Control Room")
}
