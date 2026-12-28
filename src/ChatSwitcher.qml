import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Ctrl+E: go to any project's coordinator or one of its agents at work (working, needs you,
// queued, waiting on its agents). One group per project, the open one first; the filter matches a chat's title and
// role, and a project's name lists that whole project. Enter opens the chat.
PaletteFrame {
    id: sw
    objectName: "chatSwitcher"
    placeholder: qsTr("Go to a coordinator or agent")
    keyHint: "Ctrl+E"
    enterLabel: qsTr("Open chat")
    emptyTitle: qsTr("No coordinator or agent matches “%1”").arg(query)
    emptyText: qsTr("This list has each project's coordinator and the agents at work. Finished and idle agents are under their project in the sidebar, and archived ones in Settings.")

    // every row, the open project's first (the sidebar's order otherwise)
    readonly property var all: {
        const rs = backend.switchRows
        const cur = backend.projectId
        return rs.filter(r => r.projectId === cur).concat(rs.filter(r => r.projectId !== cur))
    }
    readonly property var projects: { // id -> {name, working, attention, total}
        const m = {}
        for (const r of all) {
            if (!m[r.projectId]) m[r.projectId] = { name: r.project, working: 0, attention: 0, total: 0 }
            m[r.projectId].total++
            if (r.type === "coordinator") { m[r.projectId].working = r.working; m[r.projectId].attention = r.attention }
        }
        return m
    }
    rows: {
        const q = query.trim().toLowerCase()
        return all.filter(r => {
            if (q === "" || String(r.project || "").toLowerCase().includes(q)) return true
            if (r.type === "coordinator") return qsTr("Coordinator").toLowerCase().includes(q)
            return (String(r.title || "") + " " + String(r.role || "")).toLowerCase().includes(q)
        }).map(r => Object.assign({ group: r.projectId }, r))
    }
    readonly property int shownIn: rows.length
    function count(n, one, many) { return n === 1 ? one : many.arg(n) }
    countText: query.trim() === ""
               ? count(all.filter(r => r.type === "coordinator").length, qsTr("1 coordinator"), qsTr("%1 coordinators")) + " · " + count(all.filter(r => r.type === "agent").length, qsTr("1 agent at work"), qsTr("%1 agents at work"))
               : qsTr("%1 of %2 match").arg(rows.length).arg(all.length)
    // the row after the open chat (the chat you're in is a keypress away already)
    startIndex: {
        const i = rows.findIndex(r => r.threadId === backend.threadId)
        return i < 0 ? 0 : (i + 1) % rows.length
    }
    onChosen: (r) => backend.selectThread(r.threadId)

    sectionDelegate: RowLayout {
        required property string section
        readonly property var p: sw.projects[section] || ({ name: "", working: 0, attention: 0, total: 0 })
        readonly property bool filtered: sw.query.trim() !== ""
        width: ListView.view ? ListView.view.width : 0
        height: 34
        spacing: 8
        Rectangle { // monogram
            Layout.leftMargin: 12
            Layout.topMargin: 8
            implicitWidth: 20; implicitHeight: 20
            radius: Ui.thumbCorner
            readonly property bool current: section === backend.projectId
            color: current ? Ui.fillHot : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.18)
            Text { anchors.centerIn: parent; textFormat: Text.PlainText; text: (p.name || "?").charAt(0).toUpperCase(); color: parent.current ? Ui.strong : Ui.text; font.pixelSize: Ui.fontSmall; font.weight: Font.Bold }
        }
        Text {
            objectName: "switcherProject"
            Layout.topMargin: 8
            Layout.fillWidth: true
            textFormat: Text.StyledText
            text: sw.mark(String(p.name || ""), sw.query.trim())
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        Text {
            visible: parent.filtered
            Layout.topMargin: 8
            Layout.rightMargin: 12
            textFormat: Text.PlainText
            text: qsTr("%1 of %2").arg(sw.rows.filter(r => r.projectId === section).length).arg(p.total)
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
        }
        Rectangle { // needs you
            visible: !parent.filtered && p.attention > 0
            Layout.topMargin: 8
            Layout.rightMargin: p.working > 0 ? 0 : 12
            implicitWidth: na.implicitWidth + 12; implicitHeight: 18; radius: height / 2
            color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.18)
            Row {
                id: na
                anchors.centerIn: parent
                spacing: 3
                Icon { anchors.verticalCenter: parent.verticalCenter; name: "circle-alert"; size: 12; color: Ui.bad }
                Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: p.attention; color: Ui.bad; font.pixelSize: Ui.fontSmall; font.bold: true }
            }
        }
        Rectangle { // working
            visible: !parent.filtered && p.working > 0
            Layout.topMargin: 8
            Layout.rightMargin: 12
            implicitWidth: wk.implicitWidth + 22; implicitHeight: 18; radius: height / 2
            color: Ui.fill
            StatusLamp { x: 6; anchors.verticalCenter: parent.verticalCenter; status: "running" }
            Text { id: wk; x: 18; anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: p.working; color: Ui.text; font.pixelSize: Ui.fontSmall; font.bold: true }
        }
    }

    delegate: Item {
        id: row
        required property var modelData
        required property int index
        readonly property bool coord: modelData.type === "coordinator"
        readonly property bool here: modelData.threadId === backend.threadId
        readonly property bool selected: ListView.isCurrentItem
        readonly property int indent: coord ? 12 : 34 + 16 * Math.max(0, Math.min(2, (modelData.depth || 1) - 1))
        objectName: "switcherRow"
        width: ListView.view.width
        height: 38
        Accessible.role: Accessible.ListItem
        Accessible.name: coord ? qsTr("%1 coordinator").arg(modelData.project) : modelData.title
        Rectangle { // the thread line, as in the sidebar
            visible: !row.coord
            x: 21; width: 1; height: parent.height
            color: Ui.line
        }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: row.indent
            anchors.rightMargin: 12
            spacing: 8
            Item {
                implicitWidth: 16; implicitHeight: 16
                Icon { anchors.centerIn: parent; visible: row.coord; name: "workflow"; size: 14; color: Ui.mutedOn(row.selected) }
                AgentState { anchors.centerIn: parent; visible: !row.coord; agentState: row.modelData.agentState; compact: true }
            }
            Text {
                objectName: "switcherTitle"
                Layout.maximumWidth: row.width * 0.55
                textFormat: Text.StyledText
                text: sw.mark(row.coord ? qsTr("Coordinator") : row.modelData.title, sw.query.trim())
                color: Ui.strong
                font.pixelSize: Ui.fontBody
                elide: Text.ElideRight
            }
            Rectangle { // the chat that shows
                visible: row.here
                implicitWidth: curT.implicitWidth + 12; implicitHeight: 18
                radius: Ui.thumbCorner
                color: row.selected ? "transparent" : Ui.fill
                Text { id: curT; anchors.centerIn: parent; textFormat: Text.PlainText; text: qsTr("current"); color: Ui.mutedOn(row.selected); font.pixelSize: Ui.fontSmall }
            }
            Icon { // (a consult agent: @model in its parent's chat)
                visible: !row.coord && (row.modelData.consult || "") !== ""
                name: "messages-square"; size: 13; color: Ui.mutedOn(row.selected)
            }
            Icon { // a chat an automation started
                visible: !row.coord && (backend.threads, backend.threadAutomation(row.modelData.threadId)) !== ""
                name: "calendar-clock"; size: 13; color: Ui.mutedOn(row.selected)
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.StyledText
                text: {
                    const m = row.modelData
                    if (row.coord) return ""
                    const role = sw.mark(m.role || "", sw.query.trim())
                    return m.under ? qsTr("%1 · under %2").arg(role).arg(sw.mark(m.under, "")) : role
                }
                color: Ui.mutedOn(row.selected)
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
            }
            Text { // the coordinator's model
                visible: row.coord
                textFormat: Text.PlainText
                text: (backend.models, backend.modelLabel(row.modelData.modelId || ""))
                color: Ui.mutedOn(row.selected)
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
                Layout.maximumWidth: 200
            }
            AgentState {
                visible: !row.coord || ["working", "needs", "queued"].indexOf(row.modelData.agentState) >= 0
                agentState: row.modelData.agentState
                wordOnly: true
            }
            KeyCap { visible: row.selected; text: ""; icon: "corner-down-left"; tint: Ui.strong; pixelSize: Ui.fontSmall }
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) row.ListView.view.currentIndex = row.index }
        TapHandler { onTapped: sw.choose(row.index) }
    }
}
