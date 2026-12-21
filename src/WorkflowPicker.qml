import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// "$" at the start of a message lists the project's workflows that can run
// (switchboard-core: docs/site/reference/workflows.md, Rendering). Choosing one puts "$<slug> " in;
// sending then starts a run with the rest as its task instead of sending a message (takeTyped).
Item {
    id: wp
    required property Item input
    required property Item card
    property bool locked: false
    z: 10
    readonly property point cardAt: (width, height, card.width, card.height, card.parent.y, card.x, card.mapToItem(wp, 0, 0))

    property var workflows: []
    function reload() {
        if (!backend.workflowsSupported) { workflows = []; return }
        backend.request("GET", "/workflows", null, (err, d) => { if (!err && d) wp.workflows = d.workflows || [] })
    }
    Component.onCompleted: reload()
    Connections {
        target: backend
        function onWorkflowEvent(type) { if (type === "workflow") wp.reload() }
        function onServerChanged() { wp.reload() }
    }
    readonly property var runnable: workflows.filter(w => w.project_id === backend.projectId && (w.problems || []).length === 0)

    // the "$" being typed: only at the start, its query the slug's letters up to the cursor
    property var q: ({ at: -1, query: "" })
    function reread() {
        const t = input.text, c = input.cursorPosition
        const m = /^\$([a-z0-9-]*)$/i.exec(t.slice(0, c))
        q = m && backend.workflowsSupported ? { at: 0, query: m[1].toLowerCase() } : { at: -1, query: "" }
    }
    Connections {
        target: wp.input
        function onTextChanged() { Qt.callLater(wp.reread); if (wp.input.text === "") wp.dismissed = false }
        function onCursorPositionChanged() { Qt.callLater(wp.reread) }
    }
    property bool dismissed: false
    readonly property var rows: q.at < 0 || locked ? [] : runnable.filter(w => w.slug.indexOf(q.query) >= 0 || w.name.toLowerCase().indexOf(q.query) >= 0)
        .sort((a, b) => (b.slug.indexOf(q.query) === 0) - (a.slug.indexOf(q.query) === 0))
    readonly property bool shown: rows.length > 0 && !dismissed && input.activeFocus && input.preeditText === ""
    onShownChanged: if (shown) list.currentIndex = 0

    function choose(w) {
        if (!w) return
        const rest = input.text.slice(input.cursorPosition).replace(/^\s+/, "")
        input.text = "$" + w.slug + " " + rest
        input.cursorPosition = w.slug.length + 2
        dismissed = true
        input.forceActiveFocus()
    }
    // the message names a runnable workflow first: it starts a run, nothing is sent
    function takeTyped(text) {
        const m = /^\$([a-z0-9-]+)(?:\s+([\s\S]*))?$/.exec(text)
        if (!m) return false
        const w = runnable.find(x => x.slug === m[1])
        if (!w) return false
        const task = (m[2] || "").trim()
        if (task === "") { backend.toast(qsTr("Write the task after $%1").arg(w.slug)); return true }
        const keep = input.text
        input.text = ""
        backend.request("POST", "/workflows/" + w.id + "/runs", { task: task }, (err, d) => {
            if (err) { input.text = keep; backend.toast(qsTr("The run didn't start: %1").arg(err)); return }
            backend.toast(qsTr("%1 started").arg(w.name))
            backend.openControlRoom("run", d.id)
        })
        return true
    }

    function handleKey(e) {
        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Tab) reread()
        if (!shown) return false
        const n = rows.length
        switch (e.key) {
        case Qt.Key_Up: list.currentIndex = (list.currentIndex - 1 + n) % n; e.accepted = true; return true
        case Qt.Key_Down: list.currentIndex = (list.currentIndex + 1) % n; e.accepted = true; return true
        case Qt.Key_Tab:
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (e.modifiers & Qt.ShiftModifier) return false
            choose(rows[list.currentIndex]); e.accepted = true; return true
        case Qt.Key_Escape: dismissed = true; e.accepted = true; return true
        }
        return false
    }

    Item {
        objectName: "workflowPickerPanel"
        x: wp.cardAt.x
        width: Math.min(wp.card.width, 560)
        height: panel.height
        y: wp.cardAt.y - height - 10
        opacity: wp.shown ? 1 : 0
        visible: opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        SoftShadow { anchors.fill: panel; radius: panel.radius; offsetY: 8; blur: 30; color: Qt.rgba(0, 0, 0, 0.45) }
        Rectangle {
            id: panel
            width: parent.width
            height: foot.y + foot.height
            radius: Math.max(Ui.radius, 14)
            color: Ui.raised
            border.color: Ui.line
            clip: true
            RowLayout {
                id: head
                x: 14; y: 10; width: parent.width - 28; height: 22
                spacing: 6
                Icon { name: "workflow"; size: 13; color: Ui.accent }
                Text { textFormat: Text.PlainText; text: qsTr("Run a workflow"); color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold }
                Item { Layout.fillWidth: true }
                KeyCap { text: qsTr("Enter"); tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
                Text { textFormat: Text.PlainText; text: qsTr("choose"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1; Layout.rightMargin: 6 }
                KeyCap { text: qsTr("Esc"); tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
                Text { textFormat: Text.PlainText; text: qsTr("close"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1 }
            }
            ListView {
                id: list
                objectName: "workflowPickerList"
                x: 6; y: head.y + head.height + 6; width: parent.width - 12
                height: Math.min(contentHeight, 5 * 52)
                clip: true
                model: wp.rows
                boundsBehavior: Flickable.StopAtBounds
                highlightMoveDuration: 140
                highlight: Rectangle { radius: Math.max(Ui.smallRadius, 9); color: Ui.selection; border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35) }
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    width: list.width
                    height: 52
                    readonly property var agents: ((modelData.graph || {}).blocks || []).filter(b => b.kind === "agent")
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 12
                        spacing: 10
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            RowLayout {
                                spacing: 8
                                Text { textFormat: Text.PlainText; text: "$" + row.modelData.slug; color: Ui.accent; font.family: Ui.mono; font.pixelSize: Ui.fontBody }
                                Text { textFormat: Text.PlainText; text: row.modelData.name; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium }
                            }
                            Text { Layout.fillWidth: true; textFormat: Text.PlainText; elide: Text.ElideRight
                                   text: row.agents.map(b => b.title).join("  →  "); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                        }
                        Text { textFormat: Text.PlainText; text: qsTr("rev %1").arg(row.modelData.rev); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) list.currentIndex = row.index }
                    TapHandler { onTapped: wp.choose(row.modelData) }
                }
            }
            Item {
                id: foot
                y: list.y + list.height + 6
                width: parent.width
                height: footText.implicitHeight + 18
                Rectangle { x: 1; width: parent.width - 2; height: 1; color: Ui.line }
                Text {
                    id: footText
                    x: 14; y: 9; width: parent.width - 28
                    textFormat: Text.PlainText; wrapMode: Text.Wrap
                    text: qsTr("Your message becomes the run's task: it starts in its own chat and shows in the Control Room.")
                    color: Ui.muted; font.pixelSize: Ui.fontSmall
                }
            }
        }
    }
}
