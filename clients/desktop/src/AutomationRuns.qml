import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// An automation's run history, newest first (the server keeps the last 50): when, what
// started it, how it went, and its chat. A running one has a live lamp and Stop.
Item {
    id: runs
    property string automationId: ""
    property real now: Date.now()
    property bool active: false // the tab shows: load, and follow changes
    property var items: []
    property bool loading: false
    property string error: ""
    property int seq: 0
    signal openChat(string threadId)
    readonly property int count: items.length

    function reload() {
        if (automationId === "" || !active) return
        const s = ++seq, id = automationId
        loading = true
        backend.request("GET", "/automations/" + id + "/runs?limit=50", null, (err, data) => {
            if (s !== runs.seq) return
            runs.loading = false
            runs.error = err || ""
            if (!err) runs.items = data || []
        })
    }
    onAutomationIdChanged: { items = []; error = ""; reload() }
    onActiveChanged: if (active) reload()
    Timer { id: soon; interval: 200; onTriggered: runs.reload() }
    Connections {
        target: backend
        function onAutomationEvent(id, action) { if (id === runs.automationId && runs.active) soon.restart() }
    }

    function statusText(r) {
        const took = r.ended && r.started ? schedule.duration(r.ended - r.started) : ""
        switch (r.status) {
        case "starting": return qsTr("Starting")
        case "running": return qsTr("Running")
        case "done": return took ? qsTr("Finished · %1").arg(took) : qsTr("Finished")
        case "needs_you": return r.answered ? qsTr("Needed you · answered") : qsTr("Needs you")
        case "error": return r.error ? qsTr("Failed: %1").arg(r.error) : qsTr("Failed")
        case "stopped": return qsTr("Stopped")
        case "skipped": return qsTr("Skipped: the previous run was still going")
        case "start_failed": return (r.attempts > 1 ? qsTr("Couldn't start: %1 (tried %2×)").arg(r.error).arg(r.attempts) : qsTr("Couldn't start: %1").arg(r.error))
        }
        return r.status
    }
    function tone(r) {
        return r.status === "done" ? Ui.ok : r.status === "error" || r.status === "stopped" ? Ui.bad
             : r.status === "start_failed" || r.status === "needs_you" ? Ui.warn : r.status === "skipped" ? Ui.muted : Ui.accent
    }

    ListView {
        id: list
        anchors.fill: parent
        clip: true
        model: runs.items
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        spacing: 2
        add: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.normal }
            NumberAnimation { property: "y"; from: -10; duration: Ui.normal; easing.type: Easing.OutCubic }
        }
        displaced: Transition { NumberAnimation { property: "y"; duration: Ui.normal; easing.type: Easing.OutCubic } }
        delegate: Rectangle {
            id: rr
            required property var modelData
            readonly property var r: modelData
            readonly property bool live: r.status === "running" || r.status === "starting"
            width: list.width
            implicitHeight: 54
            radius: Math.max(Ui.smallRadius, 6)
            color: rHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            HoverHandler { id: rHover }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 8
                spacing: 10
                StatusLamp { status: rr.live ? "running" : rr.r.status === "done" ? "done" : rr.r.status === "skipped" ? "stopped" : "error" }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    RowLayout {
                        spacing: 6
                        Text {
                            textFormat: Text.PlainText
                            text: schedule.when(rr.r.started || 0)
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                        }
                        Chip {
                            text: rr.r.trigger === "manual" ? qsTr("run now") : qsTr("scheduled")
                            icon: rr.r.trigger === "manual" ? "play" : "calendar-clock"
                            implicitHeight: 18
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText // a server or agent error
                        text: runs.statusText(rr.r)
                        color: runs.tone(rr.r)
                        font.pixelSize: Ui.fontSmall + 1
                        elide: Text.ElideRight
                    }
                }
                PrimaryButton {
                    visible: rr.live && rr.r.thread_id !== ""
                    text: qsTr("Stop")
                    icon: "square"
                    quiet: true; flat: true
                    implicitHeight: 28
                    onClicked: backend.request("POST", "/threads/" + rr.r.thread_id + "/stop", null, (err) => { if (err) backend.toast(err) })
                }
                Text {
                    visible: !!rr.r.thread_id && rr.r.thread_gone
                    textFormat: Text.PlainText
                    text: qsTr("chat deleted")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
                PrimaryButton {
                    visible: !!rr.r.thread_id && !rr.r.thread_gone
                    text: qsTr("Open chat")
                    trailingIcon: "chevron-right"
                    quiet: true; flat: true
                    implicitHeight: 28
                    onClicked: runs.openChat(rr.r.thread_id)
                }
            }
        }
    }
    Column { // nothing yet
        anchors.centerIn: parent
        spacing: 8
        visible: !runs.loading && runs.items.length === 0
        Icon { anchors.horizontalCenter: parent.horizontalCenter; name: runs.error ? "circle-alert" : "history"; size: 30; color: runs.error ? Ui.bad : Ui.muted }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            textFormat: Text.PlainText
            text: runs.error ? runs.error : qsTr("No runs yet")
            color: runs.error ? Ui.bad : Ui.strong
            font.pixelSize: Ui.fontBody
            font.weight: Font.DemiBold
        }
        Text {
            visible: !runs.error
            anchors.horizontalCenter: parent.horizontalCenter
            textFormat: Text.PlainText
            text: qsTr("Each run shows here with its chat. Run now (Ctrl+Enter) to try it.")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
        }
    }
    Spinner { anchors.centerIn: parent; size: 18; running: runs.loading && runs.items.length === 0 }
}
