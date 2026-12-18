import QtQuick
import QtQuick.Controls

// The sidebar's way into Operator (the server's own assistant), between the Dashboard and
// Automations: a lamp while a conversation runs, and how many of its proposals wait for an
// answer (all conversations'). Shown only while the server has Operator. Selected while its
// page shows.
Rectangle {
    id: entry
    objectName: "operatorEntry"
    signal open()
    property bool on: false

    readonly property int waiting: backend.operatorWaiting
    readonly property bool running: backend.operatorConversations.some(c => c.running)

    implicitHeight: 36
    radius: Math.max(Ui.smallRadius, 6)
    color: on ? Ui.selection : hover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
    Behavior on color { ColorAnimation { duration: Ui.fast } }

    Rectangle { // the selected edge, as a project row's
        visible: entry.on
        x: 1; y: 8; width: 3; height: parent.height - 16; radius: 1.5
        color: Ui.accent
    }
    Icon { id: ic; anchors.left: parent.left; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter; name: "headset"; size: 16;
           color: entry.on ? Ui.accent : hover.hovered ? Ui.strong : Ui.text }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: ic.right
        anchors.leftMargin: 10
        anchors.right: badges.left
        anchors.rightMargin: 6
        textFormat: Text.PlainText
        text: qsTr("Operator")
        color: entry.on ? Ui.strong : Ui.text
        font.pixelSize: Ui.fontBody
        font.weight: entry.on ? Font.DemiBold : Font.Normal
        elide: Text.ElideRight
    }
    Row {
        id: badges
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 7
        StatusLamp { anchors.verticalCenter: parent.verticalCenter; visible: entry.running; status: "running" }
        Rectangle { // proposals waiting for an answer
            objectName: "operatorBadge"
            readonly property int count: entry.waiting
            visible: entry.waiting > 0
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: wr.implicitWidth + 12; implicitHeight: 18; radius: 9
            width: implicitWidth; height: implicitHeight
            color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.18)
            Row {
                id: wr
                anchors.centerIn: parent
                spacing: 3
                Icon { anchors.verticalCenter: parent.verticalCenter; name: "circle-alert"; size: 12; color: Ui.bad }
                Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: entry.waiting; color: Ui.bad; font.pixelSize: Ui.fontSmall - 1; font.bold: true }
            }
        }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: entry.open() }
    ToolTip.visible: hover.hovered
    ToolTip.text: entry.waiting > 0 ? qsTr("Ask the server's assistant · %n change(s) wait for you (Ctrl+Shift+O)", "", entry.waiting)
                                    : qsTr("Ask the server's assistant about agents, models and machines (Ctrl+Shift+O)")
    ToolTip.delay: 600
}
