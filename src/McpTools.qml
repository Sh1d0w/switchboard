import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// Choose tools: a server's tools in one project, each Allow / Ask / Off (applied at once),
// grouped into what only reads and what changes things; and Activity, the calls this
// project's chats made to it. Tool names and descriptions are the server's words: plain text.
ModalFrame {
    id: dlg
    title: qsTr("Choose tools")
    note: server ? server.name : ""
    holdHeight: true // (its search, its tabs)
    initialFocus: query
    property string projectId: ""
    property string serverId: ""
    property var server: null
    property bool activity: false
    property var calls: []
    property string err: ""
    signal changed()
    readonly property var tools: server ? server.tools.filter(t => query.text === "" || (t.name + " " + t.title + " " + t.description).toLowerCase().indexOf(query.text.toLowerCase()) >= 0) : []
    readonly property var reading: tools.filter(t => t.read_only)
    readonly property var changing: tools.filter(t => !t.read_only)

    function openFor(pid, sid) {
        projectId = pid
        serverId = sid
        server = null
        activity = false
        err = ""
        query.text = ""
        load()
        open()
    }
    function load() {
        backend.request("GET", "/projects/" + projectId + "/mcp", null, (e, r) => {
            if (e) { dlg.err = e; return }
            dlg.server = (r.servers || []).find(s => s.id === dlg.serverId) || null
        })
    }
    function loadCalls() {
        backend.request("GET", "/projects/" + projectId + "/mcp/calls?limit=200", null, (e, r) => {
            if (!e) dlg.calls = (r || []).filter(c => c.server_id === dlg.serverId)
        })
    }
    function setPolicy(map) {
        err = ""
        backend.request("PUT", "/projects/" + projectId + "/mcp/" + serverId, { tools: map }, (e) => { // (its switch stays as it is)
            dlg.err = e || ""
            dlg.load()
            dlg.changed()
        })
    }
    function setAll(list, p) {
        const m = {}
        for (const t of list) if (!t.too_large) m[t.name] = p
        setPolicy(m)
    }
    Connections {
        target: backend
        function onProjectMcpChanged(pid) { if (dlg.visible && pid === dlg.projectId) dlg.load() }
    }

    headerActions: Segmented {
        options: [{ key: "tools", label: qsTr("Tools") }, { key: "activity", label: qsTr("Activity") }]
        current: dlg.activity ? "activity" : "tools"
        onPicked: (k) => { dlg.activity = k === "activity"; if (dlg.activity) dlg.loadCalls() }
    }
    Field {
        id: query
        Layout.fillWidth: true
        visible: !dlg.activity
        placeholderText: qsTr("Search tools")
        leftPadding: 32
        Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 14; color: Ui.muted }
    }
    Text {
        visible: !dlg.activity
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("Allow runs at once; Ask waits for your approval; Off hides the tool from agents.")
        color: Ui.secondary; font.pixelSize: Ui.fontBody
    }

    // ---- the tools, in two groups ----
    Repeater {
        // (the two groups and their rows stay while the tools are read again, as they are after
        //  each choice: a row remade under the pointer would lose its light and fade back in)
        model: dlg.activity ? [] : ["read", "write"]
        delegate: ColumnLayout {
            id: group
            required property string modelData
            readonly property string title: modelData === "read" ? qsTr("Reading") : qsTr("Changing things")
            readonly property var list: modelData === "read" ? dlg.reading : dlg.changing
            Layout.fillWidth: true
            visible: list.length > 0
            spacing: 4
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                Text { textFormat: Text.PlainText; text: group.title; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                Text { textFormat: Text.PlainText; text: "(" + group.list.length + ")"; color: Ui.secondary; font.pixelSize: Ui.fontSmall }
                Item { Layout.fillWidth: true }
                PrimaryButton { text: qsTr("Allow all"); quiet: true; flat: true; onClicked: dlg.setAll(group.list, "allow") }
                PrimaryButton { text: qsTr("Ask all"); quiet: true; flat: true; onClicked: dlg.setAll(group.list, "ask") }
            }
            Repeater {
                model: KeyedModel { key: "name"; rows: group.list }
                delegate: Rectangle {
                    id: trow
                    objectName: "mcpToolRow"
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.leftMargin: -20 // (the row runs to the modal's edges, its text on the 20 px line)
                    Layout.rightMargin: -20
                    implicitHeight: tcol.implicitHeight + 16
                    color: th.hovered ? Ui.surface : "transparent"
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    HoverHandler { id: th }
                    RowLayout {
                        id: tcol
                        x: 20; y: 8
                        width: parent.width - 40
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            RowLayout {
                                spacing: 6
                                Text { textFormat: Text.PlainText; text: trow.modelData.name; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono; elide: Text.ElideRight; Layout.maximumWidth: 260 }
                                Chip { visible: !!trow.modelData.destructive; text: qsTr("destructive"); icon: "triangle-alert"; tint: Ui.bad }
                                Chip { visible: !!trow.modelData.new; text: qsTr("new"); tint: Ui.accent; filled: true }
                                Chip { visible: !!trow.modelData.changed; text: qsTr("changed"); icon: "refresh-cw"; tint: Ui.warn; tip: qsTr("Its definition changed since you chose: look again, then choose") }
                                Chip { visible: !!trow.modelData.too_large; text: qsTr("schema too large"); tint: Ui.muted }
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText // the server's words
                                text: trow.modelData.title || trow.modelData.description.split("\n")[0]
                                color: Ui.secondary; font.pixelSize: Ui.fontSmall
                                elide: Text.ElideRight
                            }
                        }
                        Segmented {
                            small: true
                            enabled: !trow.modelData.too_large
                            options: [{ key: "allow", label: qsTr("Allow") }, { key: "ask", label: qsTr("Ask") }, { key: "off", label: qsTr("Off") }]
                            tints: ({ allow: Ui.ok, ask: Ui.warn, off: Ui.muted })
                            current: trow.modelData.policy
                            repick: !!trow.modelData.changed || !!trow.modelData.new // (choosing Ask again acknowledges it)
                            onPicked: (k) => { const m = {}; m[trow.modelData.name] = k; dlg.setPolicy(m) }
                        }
                    }
                }
            }
        }
    }
    Text {
        visible: !dlg.activity && !!dlg.server && dlg.tools.length === 0
        Layout.fillWidth: true
        textFormat: Text.PlainText
        text: query.text !== "" ? qsTr("No tool matches.") : qsTr("This server lists no tools yet. Read its tools again in Settings → Connections.")
        color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
        wrapMode: Text.Wrap
    }

    // ---- activity ----
    Repeater {
        model: dlg.activity ? dlg.calls : []
        delegate: RowLayout {
            required property var modelData
            Layout.fillWidth: true
            spacing: 12
            Text { textFormat: Text.PlainText; text: new Date(modelData.ts).toLocaleString(Qt.locale(), "d MMM HH:mm"); color: Ui.secondary; font.pixelSize: Ui.fontSmall; Layout.preferredWidth: 82 }
            Text { textFormat: Text.PlainText; text: (backend.threads, backend.chatLabel(modelData.thread_id)); color: Ui.text; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight; Layout.preferredWidth: 150 }
            Text { textFormat: Text.PlainText; text: modelData.tool; color: Ui.strong; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; elide: Text.ElideRight; Layout.fillWidth: true }
            Text {
                textFormat: Text.PlainText
                text: ({ allow: qsTr("allowed"), ask: qsTr("approved"), automation: qsTr("automation"), off: qsTr("off") })[modelData.policy] || modelData.policy
                color: modelData.policy === "automation" ? Ui.agent : Ui.secondary; font.pixelSize: Ui.fontSmall; Layout.preferredWidth: 72
            }
            Row {
                Layout.preferredWidth: 80
                spacing: 4
                Icon { anchors.verticalCenter: parent.verticalCenter; name: modelData.outcome === "ok" ? "circle-check" : modelData.outcome === "declined" || modelData.outcome === "refused" ? "circle-x" : "triangle-alert"; size: 12
                       color: modelData.outcome === "ok" ? Ui.ok : Ui.muted }
                Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: modelData.outcome; color: Ui.secondary; font.pixelSize: Ui.fontSmall }
            }
            Text { textFormat: Text.PlainText; text: qsTr("%1 ms").arg(modelData.ms); color: Ui.secondary; font.pixelSize: Ui.fontSmall; Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight }
        }
    }
    Text {
        visible: dlg.activity && dlg.calls.length === 0
        Layout.fillWidth: true
        textFormat: Text.PlainText
        text: qsTr("No calls yet. The log follows each chat: it goes when its chat is deleted.")
        color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
        wrapMode: Text.Wrap
    }
    Text { visible: dlg.err !== ""; Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: dlg.err; color: Ui.bad; font.pixelSize: Ui.fontSmall }
}
