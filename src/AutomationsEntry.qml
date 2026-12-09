import QtQuick
import QtQuick.Controls

// The sidebar's way into Automations, above the projects: how many are on, a lamp while one
// runs, and a red count of those whose last run failed or couldn't start.
Rectangle {
    id: entry
    objectName: "automationsEntry"
    signal open()
    readonly property int on: backend.automations.filter(a => a.enabled).length
    readonly property bool running: backend.automations.some(a => (a.running_thread || "") !== "")
    readonly property int failing: backend.automations.filter(a => a.failing).length
    implicitHeight: 36
    radius: Math.max(Ui.smallRadius, 6)
    color: hover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
    Behavior on color { ColorAnimation { duration: Ui.fast } }

    Icon { id: ic; anchors.left: parent.left; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter; name: "calendar-clock"; size: 16; color: hover.hovered ? Ui.strong : Ui.text }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        // (anchors, not x: they mirror in a right-to-left language, so the label keeps its room)
        anchors.left: ic.right
        anchors.leftMargin: 10
        anchors.right: badges.left
        anchors.rightMargin: 6
        textFormat: Text.PlainText
        text: qsTr("Automations")
        color: Ui.text
        font.pixelSize: Ui.fontBody
        elide: Text.ElideRight
    }
    Row {
        id: badges
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 7
        StatusLamp { anchors.verticalCenter: parent.verticalCenter; visible: entry.running; status: "running" }
        Rectangle { // failed or couldn't start
            visible: entry.failing > 0
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: fr.implicitWidth + 12; implicitHeight: 18; radius: 9
            width: implicitWidth; height: implicitHeight
            color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.18)
            Row {
                id: fr
                anchors.centerIn: parent
                spacing: 3
                Icon { anchors.verticalCenter: parent.verticalCenter; name: "circle-alert"; size: 12; color: Ui.bad }
                Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: entry.failing; color: Ui.bad; font.pixelSize: Ui.fontSmall - 1; font.bold: true }
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: entry.on > 0
            textFormat: Text.PlainText
            text: entry.on
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
        }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: entry.open() }
    ToolTip.visible: hover.hovered
    ToolTip.text: qsTr("Scheduled work across your projects (Ctrl+Shift+T)")
    ToolTip.delay: 600
}
