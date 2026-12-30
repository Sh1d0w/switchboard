import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// What runs beside the open chat (switchboard-core: docs/site/reference/client-contract.md,
// "Chat resources"), as a list under the header's Resources chip or the ••• menu: its totals,
// each resource's row (ResourceRow) with Stop and Free disk, and the way to the project's list.
// A coordinator's (tree) lists its agents' too, under each agent's title, with Stop all. Stopped
// ones stay listed: this is where a kept disk is freed.
Popup {
    id: list
    objectName: "resourcesList"
    property string threadId: backend.threadId
    property bool tree: false
    readonly property var rows: (backend.resources, backend.threads, backend.chatResources(threadId, tree))
    readonly property var live: rows.filter(r => Res.live(r) && !r.stale) // (a machine that stopped reporting: no actions, Stop all leaves its rows)
    property double now: Date.now()
    // the chats, in the list's order, each with its resources
    readonly property var groups: {
        const out = []
        for (const r of rows) {
            const g = out.length > 0 && out[out.length - 1].thread === r.thread_id ? out[out.length - 1] : null
            if (g) g.rows.push(r)
            else out.push({ thread: r.thread_id, rows: [r] })
        }
        return out
    }
    property bool stoppingAll: false

    width: 380
    padding: 6
    margins: 8
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Glass {}

    Timer { interval: 1000; repeat: true; running: list.visible; triggeredOnStart: true; onTriggered: list.now = Date.now() }
    onRowsChanged: if (rows.length === 0) close()
    Connections {
        target: backend
        function onThreadSelected() { list.close() }
        // Watch opens the screen beside the chat: the list would cover it
        function onBrowserWatchRequested() { list.close() }
        function onDeviceWatchRequested() { list.close() }
    }

    // Stop all (a coordinator's): each running one of the tree, one by one
    function stopAll() {
        const todo = live.slice()
        if (todo.length === 0) return
        stoppingAll = true
        let left = todo.length
        for (const r of todo)
            backend.request("POST", "/threads/" + r.thread_id + "/resources/" + r.kind + "/stop", null, (e) => {
                if (e) backend.toast(e)
                if (--left === 0) list.stoppingAll = false
            })
    }

    contentItem: ColumnLayout {
        spacing: 2
        RowLayout { // the head: what it is and its totals (a coordinator's: and Stop all, the totals under it)
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.rightMargin: 4
            Layout.topMargin: 4
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: list.tree ? qsTr("Running beside this chat's agents") : qsTr("Running beside this chat")
                    font.pixelSize: Ui.fontSmall
                    font.bold: true
                    color: Ui.muted
                    elide: Text.ElideRight
                }
                Text {
                    objectName: list.tree ? "resourcesTotals" : ""
                    visible: list.tree && text !== ""
                    textFormat: Text.PlainText
                    text: Res.totalsLine(list.rows)
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.family: Ui.mono
                }
            }
            Text {
                objectName: list.tree ? "" : "resourcesTotals"
                visible: !list.tree
                textFormat: Text.PlainText
                text: Res.totalsLine(list.rows)
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                font.family: Ui.mono
            }
            ConfirmButton {
                objectName: "resourcesStopAll"
                visible: list.tree && list.live.length > 0
                implicitHeight: 28
                text: qsTr("Stop all")
                icon: armed ? "" : "square"
                confirmText: qsTr("Stop all %1?").arg(list.live.length)
                busy: list.stoppingAll
                enabled: !list.stoppingAll
                onConfirmed: list.stopAll()
            }
        }
        Flickable {
            id: flick
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(body.implicitHeight, 460)
            contentHeight: body.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: flick.contentHeight > flick.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff; width: 6 }
            ColumnLayout {
                id: body
                width: flick.width
                spacing: 0
                Repeater { // (keyed: a reading every 10 s updates the rows in place, so an armed Stop or Free disk stays armed)
                    model: KeyedModel { key: "thread"; rows: list.groups }
                    ColumnLayout {
                        id: group
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 0
                        Rectangle { visible: group.index > 0; Layout.fillWidth: true; Layout.leftMargin: 10; Layout.rightMargin: 10; implicitHeight: 1; color: Ui.line }
                        Text { // the agent (a coordinator's list): opens its chat
                            objectName: "resourcesGroup"
                            visible: list.tree
                            Layout.fillWidth: true
                            Layout.leftMargin: 10
                            Layout.topMargin: 8
                            textFormat: Text.PlainText
                            text: group.modelData.thread === list.threadId ? qsTr("This chat") : (backend.chatTitle(group.modelData.thread) || qsTr("An agent"))
                            color: gHover.hovered ? Ui.accentInk : Ui.text
                            font.pixelSize: Ui.fontSmall
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            HoverHandler { id: gHover; cursorShape: Qt.PointingHandCursor }
                            Item { // (a Text takes the press back from a handler of its own)
                                anchors.fill: parent
                                TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: { list.close(); backend.selectThread(group.modelData.thread) } }
                            }
                        }
                        Repeater {
                            model: KeyedModel { key: "id"; rows: group.modelData.rows }
                            ColumnLayout {
                                id: one
                                required property var modelData
                                required property int index
                                Layout.fillWidth: true
                                spacing: 0
                                Rectangle { visible: one.index > 0; Layout.fillWidth: true; Layout.leftMargin: 34; Layout.rightMargin: 10; implicitHeight: 1; color: Ui.line; opacity: 0.6 }
                                ResourceRow {
                                    Layout.fillWidth: true
                                    Layout.leftMargin: 10
                                    Layout.rightMargin: 6
                                    r: one.modelData
                                    now: list.now
                                }
                            }
                        }
                    }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.leftMargin: 10; Layout.rightMargin: 10; implicitHeight: 1; color: Ui.line }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.rightMargin: 10
            Layout.topMargin: 4
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: qsTr("Stops with the chat. Freed when the chat is done or deleted, or after a day stopped.")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
        }
        Row { // the project's list
            objectName: "resourcesAllLink"
            Layout.alignment: Qt.AlignRight
            Layout.rightMargin: 10
            Layout.bottomMargin: 4
            spacing: 4
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("All in this project")
                color: allHover.hovered ? Ui.accentInk : Ui.link
                font.pixelSize: Ui.fontSmall
            }
            Icon { anchors.verticalCenter: parent.verticalCenter; name: "arrow-right"; size: 12; color: allHover.hovered ? Ui.accentInk : Ui.link }
            HoverHandler { id: allHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: { list.close(); backend.openProjectSettings(backend.projectId, "resources") } }
        }
    }
}
