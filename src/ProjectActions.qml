import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Ctrl+P: the open project's views and the open chat's actions, filterable (the ••• menu's
// rows, by their names). Enter runs one: Main.qml's runAction does what the menu's row does.
PaletteFrame {
    id: pa
    objectName: "projectActions"
    placeholder: qsTr("Search actions in %1").arg(backend.project.name || qsTr("this project"))
    keyHint: "Ctrl+P"
    enterLabel: qsTr("Run")
    emptyTitle: qsTr("No action matches “%1”").arg(query)
    emptyText: qsTr("Ctrl+E goes to another coordinator or agent.")
    signal act(string what)

    readonly property var t: backend.thread
    readonly property bool hasChat: (t.id || "") !== ""
    readonly property bool helper: (t.parent_id || "") !== ""
    readonly property bool lean: !helper && t.kind === "orchestrator"
    readonly property bool working: t.status === "running" || t.status === "starting"
    readonly property string chatName: !hasChat ? "" : helper ? (t.title || Ui.roleName(t.role)) : lean ? qsTr("Coordinator") : (t.title || qsTr("Chat"))

    readonly property var all: {
        const p = qsTr("This project"), c = qsTr("This chat")
        const rs = [
            { group: p, key: "pulls", icon: "git-pull-request", label: qsTr("Pull requests"), on: hasChat },
            { group: p, key: "artifacts", icon: "layers", label: qsTr("Artifacts"), on: hasChat },
            { group: p, key: "memory", icon: "book-open", label: qsTr("Memory"), on: hasChat },
            { group: p, key: "skills", icon: "wand-sparkles", label: qsTr("Skills"), on: hasChat },
            { group: p, key: "tools", icon: "plug", label: qsTr("Connected tools"), on: true },
            { group: p, key: "project", icon: "settings", label: qsTr("Project settings…"), on: true },
            { group: p, key: "coordinator", icon: "workflow", label: qsTr("Ask coordinator"), detail: qsTr("write in its chat"), on: true },
            { group: c, key: "changes", icon: "git-compare", label: qsTr("Changes"), detail: qsTr("on the chat's branch"), on: hasChat && !lean },
            { group: c, key: "model", icon: "sparkles", label: qsTr("Switch model…"), on: hasChat && !(t.consult || "") },
            { group: c, key: "timers", icon: "alarm-clock", label: qsTr("Timers"), detail: String(backend.timers.length), on: hasChat && backend.timers.length > 0 },
            { group: c, key: "operator", icon: "headset", label: qsTr("Ask Operator about this chat"), on: hasChat && backend.operatorSupported },
            { group: c, key: "stop", icon: "square", danger: true, label: helper ? qsTr("Stop") : qsTr("Stop chat and its agents"), on: hasChat && working && t.consult !== "ended" }
        ]
        return rs.filter(r => r.on)
    }
    rows: {
        const q = query.trim().toLowerCase()
        return q === "" ? all : all.filter(r => r.label.toLowerCase().includes(q))
    }
    countText: query.trim() === "" ? "" : qsTr("%1 of %2").arg(rows.length).arg(all.length)
    onChosen: (r) => act(r.key)

    header: RowLayout { // the scope: what the actions work on
        spacing: 8
        Text { textFormat: Text.PlainText; text: qsTr("In"); color: Ui.muted; font.pixelSize: Ui.fontSmall }
        Rectangle {
            implicitWidth: 18; implicitHeight: 18
            radius: Math.max(Ui.smallRadius, 5)
            color: Ui.accentSoft
            Text { anchors.centerIn: parent; textFormat: Text.PlainText; text: (backend.project.name || "?").charAt(0).toUpperCase(); color: Ui.accent; font.pixelSize: 10; font.weight: Font.Bold }
        }
        Text { objectName: "actionsScope"; textFormat: Text.PlainText; text: backend.project.name || ""; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold }
        Icon { visible: pa.chatName !== ""; name: "chevron-right"; size: 13; color: Ui.muted }
        Text { visible: pa.chatName !== ""; Layout.fillWidth: true; textFormat: Text.PlainText; text: pa.chatName; color: Ui.text; font.pixelSize: Ui.fontSmall + 1; elide: Text.ElideRight }
        Item { visible: pa.chatName === ""; Layout.fillWidth: true }
    }

    sectionDelegate: Text {
        required property string section
        width: ListView.view ? ListView.view.width : 0
        leftPadding: 12
        topPadding: 10
        bottomPadding: 4
        textFormat: Text.PlainText
        text: section
        font.capitalization: Font.AllUppercase
        font.pixelSize: Ui.fontSmall - 1
        font.bold: true
        font.letterSpacing: 1.1
        color: Ui.muted
    }

    delegate: Item {
        id: row
        required property var modelData
        required property int index
        objectName: "actionRow"
        width: ListView.view.width
        height: 36
        Accessible.role: Accessible.MenuItem
        Accessible.name: modelData.label
        Accessible.onPressAction: pa.choose(index)
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 10
            Icon { name: row.modelData.icon; size: 15; color: row.modelData.danger ? Ui.bad : Ui.muted }
            Text {
                objectName: "actionLabel"
                textFormat: Text.StyledText
                text: pa.mark(row.modelData.label, pa.query.trim())
                color: row.modelData.danger ? Ui.bad : Ui.strong
                font.pixelSize: Ui.fontBody
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                visible: (row.modelData.detail || "") !== ""
                textFormat: Text.PlainText
                text: row.modelData.detail || ""
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
            }
            Item { visible: (row.modelData.detail || "") === ""; Layout.fillWidth: true }
            KeyCap { visible: row.ListView.isCurrentItem; text: ""; icon: "corner-down-left"; tint: Ui.strong; pixelSize: Ui.fontSmall - 1 }
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) row.ListView.view.currentIndex = row.index }
        TapHandler { onTapped: pa.choose(row.index) }
    }
}
