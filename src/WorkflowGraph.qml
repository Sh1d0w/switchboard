import QtQuick
import QtQuick.Controls

// A workflow's graph (switchboard-core: docs/site/reference/workflows.md): blocks at their x, y,
// outcome edges between them, loops back drawn under the row. With a run's steps each block takes
// its latest pass's colour; editable, blocks drag and a tap selects one.
Flickable {
    id: g
    objectName: "workflowGraph"
    property var graph: ({ blocks: [], edges: [] })
    property var steps: []
    property var loops: ({})
    property bool editable: false
    property string selected: ""
    property var problemBlocks: [] // ids a problem names: outlined
    signal picked(string id)
    signal moved(string id, real x, real y)
    signal openStep(var step)

    readonly property int bw: 156
    function bh(b) { return b.kind === "agent" ? 78 : 46 }
    readonly property var blocks: (graph && graph.blocks) || []
    readonly property var edges: (graph && graph.edges) || []
    // each block's latest pass: the highest generation, then pass
    readonly property var latest: {
        const out = {}
        for (const s of steps || []) {
            const o = out[s.block_id]
            if (!o || s.generation > o.generation || (s.generation === o.generation && s.pass > o.pass))
                out[s.block_id] = s
        }
        return out
    }
    function stateOf(id) {
        const s = latest[id]
        if (!s) return ""
        if (s.stale_by) return "outdated"
        return s.status
    }
    function tint(state) {
        return ({ running: Ui.accent, waiting: Ui.accent, done: Ui.ok, needs_you: Ui.warn, failed: Ui.bad })[state] || Ui.muted
    }
    function iconOf(b) {
        if (b.kind === "start") return "play"
        if (b.kind === "gate") return "shield-check"
        if (b.kind === "join") return "git-merge"
        if (b.kind === "end") return "flag"
        return ({ planner: "list-todo", implementer: "code", tester: "list-checks", reviewer: "git-compare",
                  verifier: "film", docs: "book-open", researcher: "search" })[b.role] || "bot"
    }
    function itemOf(id) {
        for (let i = 0; i < rep.count; i++) {
            const it = rep.itemAt(i)
            if (it && it.block.id === id) return it
        }
        return null
    }

    clip: true
    boundsBehavior: Flickable.StopAtBounds
    contentWidth: Math.max(width, plane.extent.w)
    contentHeight: Math.max(height, plane.extent.h)
    ScrollBar.horizontal: ScrollBar { // shown while blocks are off to the side
        policy: g.contentWidth > g.width ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
        contentItem: Rectangle { implicitHeight: 5; radius: 2.5; color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.45) }
        background: Item {}
    }
    ScrollBar.vertical: ScrollBar {}
    interactive: !drags.dragging

    // scrolled to the graph once it has blocks: they often sit well below and right of 0, 0
    property bool framed: false
    onBlocksChanged: if (blocks.length === 0) framed = false; else if (!framed) Qt.callLater(frame)
    onHeightChanged: if (blocks.length > 0 && !framed) Qt.callLater(frame)
    function frame() {
        if (height <= 0 || blocks.length === 0) return
        let x0 = Infinity, y0 = Infinity
        for (const b of blocks) { x0 = Math.min(x0, b.x || 0); y0 = Math.min(y0, b.y || 0) }
        const top = plane.extent.h - y0 // the graph's height, its loops included
        contentX = Math.max(0, Math.min(x0 - 24, contentWidth - width))
        contentY = Math.max(0, Math.min(y0 - Math.max(24, (height - top) / 2), contentHeight - height))
        framed = true
    }

    Item {
        id: plane
        width: g.contentWidth
        height: g.contentHeight
        readonly property var extent: {
            let w = 0, h = 0
            for (const b of g.blocks) { w = Math.max(w, (b.x || 0) + g.bw); h = Math.max(h, (b.y || 0) + g.bh(b)) }
            return { w: w + 80, h: h + 110 }
        }
        TapHandler { // (a block's own tap reaches this one too)
            enabled: g.editable
            onTapped: (pt) => {
                const p = pt.position
                if (!g.blocks.some(b => p.x >= (b.x || 0) && p.x <= (b.x || 0) + g.bw && p.y >= (b.y || 0) && p.y <= (b.y || 0) + g.bh(b)))
                    g.picked("")
            }
        }

        Canvas {
            id: wires
            anchors.fill: parent
            renderStrategy: Canvas.Cooperative
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.font = "11px sans-serif"
                for (const e of g.edges) {
                    const a = g.itemOf(e.from), b = g.itemOf(e.to)
                    if (!a || !b) continue
                    const taken = (g.loops || {})[e.id] || 0
                    const from = g.blocks.find(x => x.id === e.from) || {}
                    const many = ((from.outcomes || []).length > 1)
                    ctx.beginPath()
                    let lx, ly
                    if (e.back) {
                        const x1 = a.x + a.width / 2, y1 = a.y + a.height, x2 = b.x + b.width / 2, y2 = b.y + b.height
                        const dip = Math.max(y1, y2) + 46
                        ctx.setLineDash([5, 4])
                        ctx.strokeStyle = taken > 0 ? Ui.warn : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.8)
                        ctx.moveTo(x1, y1)
                        ctx.bezierCurveTo(x1, dip, x2, dip, x2, y2 + 2)
                        ctx.lineWidth = 1.4
                        ctx.stroke()
                        ctx.setLineDash([])
                        ctx.beginPath() // the arrow, up into the target
                        ctx.fillStyle = ctx.strokeStyle
                        ctx.moveTo(x2, y2 + 1); ctx.lineTo(x2 - 4, y2 + 8); ctx.lineTo(x2 + 4, y2 + 8); ctx.closePath(); ctx.fill()
                        lx = (x1 + x2) / 2; ly = dip - 8
                        const label = (e.outcome || "") + " · " + taken + "/" + (e.max || 3)
                        const w = ctx.measureText(label).width
                        ctx.fillStyle = Ui.bg
                        ctx.fillRect(lx - w / 2 - 4, ly - 9, w + 8, 14)
                        ctx.fillStyle = taken > 0 ? Ui.warn : Ui.muted
                        ctx.fillText(label, lx - w / 2, ly + 2)
                    } else {
                        const x1 = a.x + a.width, y1 = a.y + a.height / 2, x2 = b.x, y2 = b.y + b.height / 2
                        const dx = Math.max(24, (x2 - x1) / 2)
                        const lit = g.stateOf(e.to) !== "" && g.stateOf(e.from) === "done"
                        ctx.strokeStyle = lit ? Qt.rgba(Ui.ok.r, Ui.ok.g, Ui.ok.b, 0.8) : Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 1)
                        ctx.lineWidth = 1.4
                        ctx.moveTo(x1, y1)
                        ctx.bezierCurveTo(x1 + dx, y1, x2 - dx, y2, x2 - 3, y2)
                        ctx.stroke()
                        ctx.beginPath()
                        ctx.fillStyle = ctx.strokeStyle
                        ctx.moveTo(x2, y2); ctx.lineTo(x2 - 7, y2 - 4); ctx.lineTo(x2 - 7, y2 + 4); ctx.closePath(); ctx.fill()
                        if (many) {
                            lx = (x1 + x2) / 2; ly = (y1 + y2) / 2
                            const w = ctx.measureText(e.outcome).width
                            ctx.fillStyle = Ui.bg
                            ctx.fillRect(lx - w / 2 - 4, ly - 9, w + 8, 14)
                            ctx.fillStyle = Ui.muted
                            ctx.fillText(e.outcome, lx - w / 2, ly + 2)
                        }
                    }
                }
            }
            Connections {
                target: g
                function onGraphChanged() { Qt.callLater(wires.requestPaint) }
                function onStepsChanged() { wires.requestPaint() }
                function onLoopsChanged() { wires.requestPaint() }
                function onWidthChanged() { wires.requestPaint() }
            }
            Connections { target: theme; function onChanged() { wires.requestPaint() } ignoreUnknownSignals: true }
        }

        QtObject { id: drags; property bool dragging: false }

        Repeater {
            id: rep
            model: g.blocks
            onItemAdded: Qt.callLater(wires.requestPaint)
            Rectangle {
                id: node
                objectName: "wfBlock_" + block.id
                required property var modelData
                readonly property var block: modelData
                readonly property string state_: g.stateOf(block.id)
                readonly property var step: g.latest[block.id] || null
                readonly property bool agent: block.kind === "agent"
                readonly property bool on: g.selected === block.id
                readonly property bool bad: g.problemBlocks.indexOf(block.id) >= 0
                x: block.x || 0
                y: block.y || 0
                width: g.bw
                height: g.bh(block)
                radius: agent ? Ui.blockRadius : height / 2
                color: state_ === "running" ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.10)
                     : state_ === "needs_you" ? Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.10) : Ui.surface
                border.width: on ? 2 : 1
                border.color: on ? Ui.accent : bad ? Ui.warn : state_ !== "" && state_ !== "outdated" ? Qt.rgba(g.tint(state_).r, g.tint(state_).g, g.tint(state_).b, 0.7) : Ui.line
                opacity: state_ === "outdated" || state_ === "cancelled" ? 0.55 : 1
                onXChanged: if (drag.active) wires.requestPaint()
                onYChanged: if (drag.active) wires.requestPaint()

                Column {
                    x: 12; y: node.agent ? 10 : 0
                    width: parent.width - 24
                    height: node.agent ? implicitHeight : parent.height
                    spacing: 3
                    Row {
                        width: parent.width
                        height: node.agent ? implicitHeight : parent.height
                        spacing: 6
                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: g.iconOf(node.block); size: 14
                            color: node.state_ !== "" ? g.tint(node.state_) : node.block.kind === "gate" ? Ui.ok : node.block.kind === "join" ? Ui.warn : node.agent ? Ui.accent : Ui.muted
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 20 - (spin.visible ? 18 : 0)
                            textFormat: Text.PlainText
                            text: node.block.title || node.block.id
                            elide: Text.ElideRight
                            color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                        }
                        Spinner { id: spin; visible: node.state_ === "running"; size: 12; anchors.verticalCenter: parent.verticalCenter }
                    }
                    Text {
                        visible: node.agent
                        width: parent.width
                        textFormat: Text.PlainText
                        text: node.block.model ? backend.modelLabel(node.block.model) : qsTr("no model")
                        elide: Text.ElideRight
                        color: node.block.model ? Ui.muted : Ui.warn; font.pixelSize: Ui.fontSmall
                    }
                    Text {
                        visible: node.agent
                        width: parent.width
                        textFormat: Text.PlainText // agent-written
                        text: node.step ? (node.step.headline || ({ running: qsTr("Working · pass %1").arg(node.step.pass), waiting: qsTr("Waits for the writer"), needs_you: qsTr("Needs you"),
                                                                    failed: qsTr("Failed"), cancelled: qsTr("Cancelled") })[node.step.status] || node.step.outcome || "")
                                        : (node.block.outcomes || []).map(o => o.label || o.id).join(" · ")
                        elide: Text.ElideRight
                        color: node.step ? Ui.text : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.8)
                        font.pixelSize: Ui.fontSmall
                    }
                }
                Rectangle { // passes so far
                    visible: !!node.step && node.step.pass > 1
                    anchors.right: parent.right; anchors.top: parent.top; anchors.margins: -7
                    width: passT.implicitWidth + 10; height: 16; radius: 8
                    color: Ui.warn
                    Text { id: passT; anchors.centerIn: parent; textFormat: Text.PlainText; text: node.step ? "×" + node.step.pass : ""; color: Ui.bg; font.pixelSize: 10; font.weight: Font.Bold }
                }
                HoverHandler { cursorShape: g.editable ? Qt.OpenHandCursor : node.step && node.step.thread_id ? Qt.PointingHandCursor : Qt.ArrowCursor }
                TapHandler {
                    onTapped: {
                        if (g.editable) g.picked(node.block.id)
                        else if (node.step) g.openStep(node.step)
                    }
                }
                DragHandler {
                    id: drag
                    enabled: g.editable
                    xAxis.minimum: 0; yAxis.minimum: 0
                    onActiveChanged: {
                        drags.dragging = active
                        if (active) g.picked(node.block.id)
                        else g.moved(node.block.id, Math.round(node.x / 10) * 10, Math.round(node.y / 10) * 10)
                    }
                }
            }
        }
    }
}
