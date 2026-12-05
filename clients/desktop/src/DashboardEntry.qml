import QtQuick
import QtQuick.Controls

// The sidebar's way into the Dashboard, above Automations: how many agents are working (a
// lamp while any is) and how many chats need you. Selected while the page shows.
Rectangle {
    id: entry
    objectName: "dashboardEntry"
    signal open()
    property bool on: false

    // The sidebar's order of states (Backend::stateOf), for the counts here.
    function stateOf(t) {
        const att = backend.inbox.filter(i => i.thread_id === t.id).length
        const s = t.status || ""
        if (att > 0) return "needs"
        if (s === "running" || s === "starting") return "working"
        if ((t.pending || 0) > 0 && (s === "idle" || s === "stopped" || s === "")) return "queued"
        return s === "" ? "idle" : s
    }
    readonly property var chats: backend.rawThreads.filter(t => t.id && !t.archived)
    readonly property int working: chats.filter(t => stateOf(t) === "working").length
    readonly property int needs: chats.filter(t => stateOf(t) === "needs").length

    implicitHeight: 36
    radius: Math.max(Ui.smallRadius, 6)
    color: on ? Ui.selection : hover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
    Behavior on color { ColorAnimation { duration: Ui.fast } }

    Rectangle { // the selected edge, as a project row's
        visible: entry.on
        x: 1; y: 8; width: 3; height: parent.height - 16; radius: 1.5
        color: Ui.accent
    }
    Icon { id: ic; x: 10; anchors.verticalCenter: parent.verticalCenter; name: "layout-dashboard"; size: 16;
           color: entry.on ? Ui.accent : hover.hovered ? Ui.strong : Ui.text }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        x: ic.x + ic.width + 10
        width: right.x - x - 6
        textFormat: Text.PlainText
        text: qsTr("Dashboard")
        color: entry.on ? Ui.strong : Ui.text
        font.pixelSize: Ui.fontBody
        font.weight: entry.on ? Font.DemiBold : Font.Normal
        elide: Text.ElideRight
    }
    Row {
        id: right
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 7
        StatusLamp { anchors.verticalCenter: parent.verticalCenter; visible: entry.working > 0; status: "running" }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: entry.working > 0
            textFormat: Text.PlainText
            text: entry.working
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
        }
        Rectangle { // needs you
            visible: entry.needs > 0
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: fr.implicitWidth + 12; implicitHeight: 18; radius: 9
            width: implicitWidth; height: implicitHeight
            color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.18)
            Row {
                id: fr
                anchors.centerIn: parent
                spacing: 3
                Icon { anchors.verticalCenter: parent.verticalCenter; name: "circle-alert"; size: 12; color: Ui.bad }
                Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: entry.needs; color: Ui.bad; font.pixelSize: Ui.fontSmall - 1; font.bold: true }
            }
        }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: entry.open() }
    ToolTip.visible: hover.hovered
    ToolTip.text: qsTr("Overview of every project, agent and task (Ctrl+Shift+H)")
    ToolTip.delay: 600
}