import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// An automation's run history, newest first (the server keeps the last 50): when, what
// started it, how it went, and its chat. A running one has a live lamp and Stop.
Item {
    id: runs
    property string automationId: ""
    required property int edge
    required property int column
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

    function statusText(r) { return schedule.runText(r) }
    function tone(r) {
        return r.status === "done" ? Ui.ok : r.status === "error" || r.status === "stopped" ? Ui.bad
             : r.status === "start_failed" || r.status === "needs_you" ? Ui.warn : r.status === "skipped" ? Ui.muted : Ui.accent
    }

    ListView {
        id: list
        anchors.fill: parent
        anchors.leftMargin: runs.edge - 10 // (a row's own inset: its content lines up with the title)
        clip: true
        model: KeyedModel { key: "id"; rows: runs.items } // (keyed: only a new run animates in)
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 6 }
        spacing: 2
        add: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.normal }
            NumberAnimation { property: "y"; from: -10; duration: Ui.normal; easing.type: Easing.OutCubic }
        }
        // (displaced rows also finish an add that was cut short, or they would stay faded)
        displaced: Transition {
            NumberAnimation { property: "y"; duration: Ui.normal; easing.type: Easing.OutCubic }
            NumberAnimation { property: "opacity"; to: 1; duration: Ui.normal }
        }
        delegate: Rectangle {
            id: rr
            required property var modelData
            readonly property var r: modelData
            readonly property bool live: r.status === "running" || r.status === "starting"
            readonly property bool tight: runs.column < (live ? 520 : 420) // (its buttons need the room: the trigger goes a line down)
            readonly property string trigger: r.trigger === "manual" ? qsTr("run now") : qsTr("scheduled")
            width: runs.column + 20
            implicitHeight: 54
            radius: Ui.rowCorner
            color: rHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            HoverHandler { id: rHover }
            objectName: "automationRun"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 10
                StatusLamp { status: rr.live ? "running" : rr.r.status === "done" ? "done" : rr.r.status === "skipped" ? "stopped" : "error" }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    RowLayout {
                        spacing: 6
                        Text {
                            objectName: "automationRunWhen"
                            Layout.fillWidth: rr.tight
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: schedule.when(rr.r.started || 0)
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                        }
                        Chip {
                            visible: !rr.tight
                            text: rr.trigger
                            icon: rr.r.trigger === "manual" ? "play" : "calendar-clock"
                            implicitHeight: 18
                        }
                    }
                    RowLayout {
                        spacing: 6
                        Text {
                            objectName: "automationRunStatus"
                            Layout.fillWidth: true
                            Layout.maximumWidth: rr.tight ? Math.ceil(implicitWidth) : -1
                            textFormat: Text.PlainText // a server or agent error
                            text: runs.statusText(rr.r)
                            color: runs.tone(rr.r)
                            font.pixelSize: Ui.fontBody
                            elide: Text.ElideRight
                        }
                        Text {
                            objectName: "automationRunTrigger"
                            visible: rr.tight
                            textFormat: Text.PlainText
                            text: "·  " + rr.trigger
                            color: Ui.muted
                            font.pixelSize: Ui.fontBody
                        }
                    }
                }
                PrimaryButton {
                    visible: rr.live && rr.r.thread_id !== ""
                    text: qsTr("Stop")
                    icon: rr.tight ? "" : "square"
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
                    text: rr.tight ? qsTr("Open") : qsTr("Open chat")
                    Accessible.name: qsTr("Open chat")
                    trailingIcon: rr.tight ? "" : "chevron-right"
                    quiet: true; flat: true
                    implicitHeight: 28
                    onClicked: runs.openChat(rr.r.thread_id)
                }
            }
        }
    }
    Column { // nothing yet
        objectName: "automationRunsEmpty"
        anchors.verticalCenter: parent.verticalCenter
        x: runs.edge + (runs.column - width) / 2
        spacing: 8
        visible: !runs.loading && runs.items.length === 0
        Icon { anchors.horizontalCenter: parent.horizontalCenter; name: runs.error ? "circle-alert" : "history"; size: 30; color: runs.error ? Ui.bad : Ui.muted }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            textFormat: Text.PlainText
            width: Math.min(implicitWidth, runs.column)
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            text: runs.error ? runs.error : qsTr("No runs yet")
            color: runs.error ? Ui.bad : Ui.strong
            font.pixelSize: Ui.fontBody
            font.weight: Font.DemiBold
        }
        Text {
            visible: !runs.error
            anchors.horizontalCenter: parent.horizontalCenter
            textFormat: Text.PlainText
            width: Math.min(implicitWidth, runs.column)
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Each run shows here with its chat. Run now (Ctrl+Enter) to try it.")
            color: Ui.muted
            font.pixelSize: Ui.fontBody
        }
    }
    Spinner { anchors.centerIn: parent; size: 18; running: runs.loading && runs.items.length === 0 }
}
