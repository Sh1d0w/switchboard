import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A workflow's editor: the palette, the canvas (WorkflowGraph, blocks drag) and the selected
// block's inspector. Saved at the rev it was read at; a save from anywhere else (the coordinator's
// approved proposal, another window) reloads it, or with unsaved changes says so. Its keys work
// only while it has focus: Delete, Ctrl+Z / Ctrl+Shift+Z, Ctrl+S, Esc.
FocusScope {
    id: ed
    objectName: "workflowEditor"
    property string workflowId: ""
    signal closed()
    signal run(string id)

    property var wf: null      // as loaded
    property var g: ({ blocks: [], edges: [] })
    property string name: ""
    property string description: ""
    property bool dirty: false
    property var problems: []
    property string selected: ""
    property var undoStack: []
    property var redoStack: []
    property int newerRev: 0   // saved elsewhere while this had changes
    property bool saving: false

    readonly property var block: g.blocks.find(b => b.id === selected) || null
    readonly property var usableModels: backend.models.filter(m => !m.caps || m.caps.tools !== false)
    readonly property string projectName: wf ? (backend.projects.find(p => p.id === wf.project_id) || {}).name || "" : ""

    onWorkflowIdChanged: load()
    onVisibleChanged: if (visible) forceActiveFocus()
    function load() {
        if (workflowId === "") { wf = null; return }
        const id = workflowId
        backend.request("GET", "/workflows/" + id, null, (err, d) => {
            if (err || !d || ed.workflowId !== id) return
            ed.wf = d; ed.g = d.graph || { blocks: [], edges: [] }; ed.name = d.name; ed.description = d.description || ""
            ed.problems = d.problems || []; ed.dirty = false; ed.newerRev = 0; ed.undoStack = []; ed.redoStack = []
            if (!ed.g.blocks.some(b => b.id === ed.selected)) ed.selected = ""
            ed.forceActiveFocus()
        })
    }
    function snapshot() { return JSON.stringify({ g: g, name: name, description: description }) }
    function restore(s) { const o = JSON.parse(s); g = o.g; name = o.name; description = o.description; dirty = true; validateSoon.restart() }
    function mutate(fn) {
        undoStack = undoStack.concat([snapshot()]).slice(-100)
        redoStack = []
        const c = JSON.parse(JSON.stringify(g))
        fn(c)
        g = c
        dirty = true
        validateSoon.restart()
    }
    function setMeta(field, value) {
        if (ed[field] === value) return
        undoStack = undoStack.concat([snapshot()]).slice(-100); redoStack = []
        ed[field] = value; dirty = true
    }
    function undo() { if (!undoStack.length) return; redoStack = redoStack.concat([snapshot()]); const s = undoStack[undoStack.length - 1]; undoStack = undoStack.slice(0, -1); restore(s) }
    function redo() { if (!redoStack.length) return; undoStack = undoStack.concat([snapshot()]); const s = redoStack[redoStack.length - 1]; redoStack = redoStack.slice(0, -1); restore(s) }
    function setField(id, field, value) { mutate(c => { const b = c.blocks.find(x => x.id === id); if (b) b[field] = value }) }
    function uid(prefix, list) { let n = 1; while (list.some(x => x.id === prefix + n)) n++; return prefix + n }
    function addBlock(kind, preset) {
        let nid = ""
        mutate(c => {
            const from = c.blocks.find(b => b.id === ed.selected)
            const maxX = c.blocks.reduce((m, b) => Math.max(m, b.x || 0), 0)
            const b = { id: ed.uid(preset ? preset.role : kind, c.blocks), kind: kind, title: preset ? preset.title : ({ agent: qsTr("Agent"), gate: qsTr("Approval"), join: qsTr("Join"), end: qsTr("End") })[kind],
                        x: from ? (from.x || 0) + 190 : maxX + 190, y: from ? (from.y || 0) + (c.blocks.some(o => o.x === (from.x || 0) + 190 && o.y === from.y) ? 120 : 0) : 160 }
            if (kind === "agent") Object.assign(b, { role: preset ? preset.role : "", model: (ed.usableModels[0] || {}).id || "", instructions: preset ? preset.instructions : "",
                                                    outcomes: preset ? preset.outcomes : [{ id: "done", label: qsTr("Done") }], dod: ["headline"],
                                                    outputs: { headline: true, slots: [] }, workspace: preset ? preset.workspace : "read-only", tools: [] })
            if (kind === "gate") Object.assign(b, { prompt: qsTr("Approve, or ask for changes."), outcomes: [{ id: "approve", label: qsTr("Approve") }, { id: "changes", label: qsTr("Ask for changes") }] })
            if (kind === "join") b.join = "all"
            if (kind === "end") b.actions = ["report"]
            c.blocks.push(b)
            if (from && from.kind !== "end") {
                const outs = ed.outcomesOf(from)
                const free = outs.find(o => !c.edges.some(e => e.from === from.id && e.outcome === o.id)) || outs[0]
                if (free) c.edges.push({ id: ed.uid("e", c.edges), from: from.id, outcome: free.id, to: b.id })
            }
            nid = b.id
        })
        selected = nid
    }
    function removeSelected() {
        if (!block || block.kind === "start") return
        const id = selected
        mutate(c => { c.blocks = c.blocks.filter(b => b.id !== id); c.edges = c.edges.filter(e => e.from !== id && e.to !== id) })
        selected = ""
    }
    function outcomesOf(b) {
        if (!b) return []
        if (b.kind === "start") return [{ id: "start", label: qsTr("Start") }]
        if (b.kind === "join") return [{ id: "done", label: qsTr("All in") }]
        if (b.kind === "end") return []
        return b.outcomes || []
    }
    function validate() {
        backend.request("POST", "/workflows/validate", { graph: g }, (err, d) => { if (!err && d) ed.problems = d.problems || [] })
    }
    function save() {
        if (!wf || saving) return
        saving = true
        backend.requestStatus("PUT", "/workflows/" + wf.id, { name: name, description: description, graph: g, rev: wf.rev }, (status, err, d) => {
            ed.saving = false
            if (status === 409) { ed.newerRev = Math.max(ed.newerRev, (ed.wf.rev || 0) + 1); return }
            if (err) { backend.toast(qsTr("Not saved: %1").arg(err)); return }
            ed.wf = d; ed.problems = d.problems || []; ed.dirty = false; ed.newerRev = 0
            backend.toast(d.problems && d.problems.length ? qsTr("Saved rev %1 as a draft: it can't run yet").arg(d.rev) : qsTr("Saved rev %1").arg(d.rev))
        })
    }
    function close() { if (!dirty || leave.armed) { leave.armed = false; closed() } else leave.armed = true }

    Timer { id: validateSoon; interval: 350; onTriggered: ed.validate() }
    Connections {
        target: backend
        function onWorkflowEvent(type, p) {
            if (type !== "workflow" || !ed.wf || p.id !== ed.wf.id) return
            if (p.deleted) { ed.closed(); return }
            if (p.rev <= ed.wf.rev) return
            if (ed.dirty) ed.newerRev = p.rev
            else ed.load()
        }
    }

    Keys.onShortcutOverride: (e) => {
        const ctrl = e.modifiers & Qt.ControlModifier
        e.accepted = e.key === Qt.Key_Escape || (ctrl && (e.key === Qt.Key_S || e.key === Qt.Key_Z))
    }
    Keys.onPressed: (e) => {
        const ctrl = e.modifiers & Qt.ControlModifier
        if (ctrl && e.key === Qt.Key_S) { save(); e.accepted = true }
        else if (ctrl && e.key === Qt.Key_Z) { (e.modifiers & Qt.ShiftModifier) ? redo() : undo(); e.accepted = true }
        else if (e.key === Qt.Key_Delete || e.key === Qt.Key_Backspace) { removeSelected(); e.accepted = true }
        else if (e.key === Qt.Key_Escape) { if (selected !== "") selected = ""; else close(); e.accepted = true }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- header ----
        Item {
            Layout.fillWidth: true
            implicitHeight: 58
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16; anchors.rightMargin: 16
                spacing: 10
                IconButton { icon: "arrow-left"; tip: qsTr("Workflows (Esc)"); onClicked: ed.close() }
                Icon { name: "workflow"; size: 18; color: Ui.accent }
                Field {
                    id: nameField
                    objectName: "wfName"
                    Layout.preferredWidth: 220
                    text: ed.name
                    font.pixelSize: Ui.fontLarge
                    font.weight: Font.DemiBold
                    onEditingFinished: ed.setMeta("name", text.trim() || ed.name)
                }
                Text {
                    textFormat: Text.PlainText
                    color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                    text: ed.wf ? [ed.projectName, qsTr("rev %1").arg(ed.wf.rev), ed.dirty ? qsTr("unsaved changes") : ""].filter(x => !!x).join("  ·  ") : ""
                }
                Item { Layout.fillWidth: true }
                Row {
                    spacing: 6
                    Icon { name: ed.problems.length ? "triangle-alert" : "circle-check"; size: 14; color: ed.problems.length ? Ui.warn : Ui.ok; anchors.verticalCenter: parent.verticalCenter }
                    Text { objectName: "wfProblems"; textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter
                           text: ed.problems.length ? qsTr("%n problem(s)", "", ed.problems.length) : qsTr("Ready to run")
                           color: ed.problems.length ? Ui.warn : Ui.ok; font.pixelSize: Ui.fontSmall + 1 }
                }
                IconButton { icon: "undo-2"; tip: qsTr("Undo (Ctrl+Z)"); enabled: ed.undoStack.length > 0; onClicked: ed.undo() }
                IconButton { icon: "rotate-ccw"; tip: qsTr("Redo (Ctrl+Shift+Z)"); enabled: ed.redoStack.length > 0; onClicked: ed.redo(); transform: Scale { xScale: -1; origin.x: 14 } }
                PrimaryButton { text: qsTr("Run"); icon: "play"; quiet: true; enabled: !!ed.wf && !ed.dirty && ed.problems.length === 0; onClicked: ed.run(ed.wf.id) }
                PrimaryButton {
                    objectName: "wfSave"
                    text: ed.wf ? qsTr("Save rev %1").arg(ed.wf.rev + 1) : qsTr("Save")
                    icon: "check"
                    enabled: ed.dirty && ed.newerRev === 0
                    busy: ed.saving
                    onClicked: ed.save()
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line; opacity: 0.6 }
        }
        Rectangle { // leaving with changes
            visible: leave.armed
            Layout.fillWidth: true
            implicitHeight: 40
            color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.08)
            QtObject { id: leave; property bool armed: false }
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 18; anchors.rightMargin: 18
                spacing: 10
                Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: qsTr("Leave without saving? Your changes go."); color: Ui.strong; font.pixelSize: Ui.fontBody }
                PrimaryButton { text: qsTr("Keep editing"); quiet: true; implicitHeight: 28; onClicked: leave.armed = false }
                PrimaryButton { text: qsTr("Leave"); tone: Ui.bad; implicitHeight: 28; onClicked: ed.close() }
            }
        }
        Rectangle { // saved elsewhere meanwhile: nothing is overwritten
            objectName: "wfNewer"
            visible: ed.newerRev > 0
            Layout.fillWidth: true
            implicitHeight: 40
            color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.08)
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 18; anchors.rightMargin: 18
                spacing: 10
                Icon { name: "refresh-cw"; size: 14; color: Ui.accent }
                Text { Layout.fillWidth: true; textFormat: Text.PlainText; color: Ui.strong; font.pixelSize: Ui.fontBody
                       text: qsTr("This workflow was saved elsewhere (rev %1) while you edited. Load it to go on: your unsaved changes go.").arg(ed.newerRev) }
                PrimaryButton { text: qsTr("Load rev %1").arg(ed.newerRev); implicitHeight: 28; onClicked: ed.load() }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // ---- palette ----
            Rectangle {
                Layout.fillHeight: true
                Layout.preferredWidth: 180
                color: Qt.rgba(Ui.sidebar.r, Ui.sidebar.g, Ui.sidebar.b, 0.5)
                ColumnLayout {
                    x: 12; y: 14; width: parent.width - 24
                    spacing: 4
                    FieldLabel { text: qsTr("Blocks") }
                    Repeater {
                        model: [{ k: "agent", t: qsTr("Agent block"), i: "bot" }, { k: "gate", t: qsTr("Approval gate"), i: "shield-check" },
                                { k: "join", t: qsTr("Join"), i: "git-merge" }, { k: "end", t: qsTr("End"), i: "flag" }]
                        PaletteRow { required property var modelData; objectName: "wfAdd_" + modelData.k; icon: modelData.i; text: modelData.t; onAdd: ed.addBlock(modelData.k, null) }
                    }
                    FieldLabel { text: qsTr("Presets"); Layout.topMargin: 12 }
                    Repeater {
                        model: [
                            { role: "planner", title: qsTr("Planner"), i: "list-todo", workspace: "read-only", outcomes: [{ id: "planned", label: qsTr("Plan ready") }],
                              instructions: qsTr("Read the task and the code; write a plan with tasks, files and risks.") },
                            { role: "implementer", title: qsTr("Implementer"), i: "code", workspace: "write", outcomes: [{ id: "built", label: qsTr("Built"), guard: "tests_passed" }],
                              instructions: qsTr("Implement {{from.planner.plan}} on the run's branch; small commits; run the tests you touch. Report the services you leave running.") },
                            { role: "tester", title: qsTr("Tester"), i: "list-checks", workspace: "read-only", outcomes: [{ id: "pass", label: qsTr("Pass"), guard: "tests_passed" }, { id: "changes", label: qsTr("Needs changes") }],
                              instructions: qsTr("Run the suites and exercise the change on the running stack; report failures with file:line.") },
                            { role: "reviewer", title: qsTr("Reviewer"), i: "git-compare", workspace: "read-only", outcomes: [{ id: "reviewed", label: qsTr("Reviewed") }],
                              instructions: qsTr("Review the run's branch against the whole codebase; list issues with file:line.") },
                            { role: "verifier", title: qsTr("Verifier"), i: "film", workspace: "write", outcomes: [{ id: "verified", label: qsTr("Verified"), guard: "tests_passed" }],
                              instructions: qsTr("Exercise the feature end to end and record it; judge it against the plan.") },
                            { role: "docs", title: qsTr("Docs writer"), i: "book-open", workspace: "write", outcomes: [{ id: "done", label: qsTr("Done") }],
                              instructions: qsTr("Update the docs for the user-facing changes.") }]
                        PaletteRow { required property var modelData; icon: modelData.i; text: modelData.title; onAdd: ed.addBlock("agent", modelData) }
                    }
                    Text {
                        Layout.fillWidth: true; Layout.topMargin: 10
                        textFormat: Text.PlainText; wrapMode: Text.Wrap
                        text: qsTr("Presets only fill a block in: any block takes any model, instructions, outcomes and outputs. A new block follows the selected one.")
                        color: Ui.muted; font.pixelSize: Ui.fontSmall
                    }
                }
                Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Ui.line; opacity: 0.6 }
            }

            // ---- canvas ----
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                WorkflowGraph {
                    id: canvas
                    objectName: "editorGraph"
                    anchors.fill: parent
                    anchors.margins: 20
                    editable: true
                    graph: ed.g
                    selected: ed.selected
                    problemBlocks: ed.problems.map(p => p.block).filter(x => !!x)
                    onPicked: (id) => { ed.selected = id; ed.forceActiveFocus() }
                    onMoved: (id, x, y) => {
                        const b = ed.g.blocks.find(o => o.id === id)
                        if (b && (b.x !== x || b.y !== y)) ed.mutate(c => { const o = c.blocks.find(k => k.id === id); o.x = x; o.y = y })
                        else ed.g = JSON.parse(JSON.stringify(ed.g)) // (snap back to where it is)
                    }
                }
            }

            // ---- inspector ----
            Rectangle {
                Layout.fillHeight: true
                Layout.preferredWidth: 340
                color: Ui.surface
                Rectangle { width: 1; height: parent.height; color: Ui.line; opacity: 0.6 }
                Flickable {
                    id: insp
                    anchors.fill: parent
                    contentHeight: icol.implicitHeight + 40
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    ColumnLayout {
                        id: icol
                        x: 18; y: 16; width: insp.width - 36
                        spacing: 8

                        // nothing selected: the workflow
                        ColumnLayout {
                            visible: !ed.block
                            Layout.fillWidth: true
                            spacing: 8
                            Text { textFormat: Text.PlainText; text: qsTr("Workflow"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
                            Text { textFormat: Text.PlainText; text: ed.wf ? qsTr("Start it with $%1 in a chat of %2").arg(ed.wf.slug).arg(ed.projectName) : ""
                                   color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; Layout.fillWidth: true; wrapMode: Text.Wrap }
                            FieldLabel { text: qsTr("Description") }
                            Field {
                                Layout.fillWidth: true; text: ed.description; onEditingFinished: ed.setMeta("description", text)
                                onTextChanged: if (!activeFocus) cursorPosition = 0 // shows its start, not its end
                                onActiveFocusChanged: if (!activeFocus) cursorPosition = 0
                            }
                            FieldLabel { text: ed.problems.length ? qsTr("What keeps it from running") : qsTr("Checks"); Layout.topMargin: 6 }
                            Text { visible: ed.problems.length === 0; textFormat: Text.PlainText; text: qsTr("No problems: one start, every outcome routed, loops capped."); color: Ui.ok; font.pixelSize: Ui.fontSmall + 1; Layout.fillWidth: true; wrapMode: Text.Wrap }
                            Repeater {
                                model: ed.problems
                                Text {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText; wrapMode: Text.Wrap
                                    text: "•  " + (modelData.block ? (ed.g.blocks.find(b => b.id === modelData.block) || {}).title + ": " : "") + modelData.message
                                    color: Ui.warn; font.pixelSize: Ui.fontSmall + 1
                                    TapHandler { onTapped: if (modelData.block) ed.selected = modelData.block }
                                }
                            }
                            Text { Layout.topMargin: 10; Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: Ui.muted; font.pixelSize: Ui.fontSmall
                                   text: qsTr("Select a block to change it. Drag blocks to arrange them. Delete removes the selected block; Ctrl+Z undoes, Ctrl+S saves.") }
                        }

                        // a block
                        ColumnLayout {
                            id: bcol
                            visible: !!ed.block
                            Layout.fillWidth: true
                            spacing: 8
                            readonly property var b: ed.block || ({})
                            RowLayout {
                                Layout.fillWidth: true
                                Icon { name: canvas.iconOf(bcol.b); size: 16; color: Ui.accent }
                                Text { Layout.fillWidth: true; textFormat: Text.PlainText; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                                       text: ({ start: qsTr("Start"), agent: qsTr("Agent block"), gate: qsTr("Approval gate"), join: qsTr("Join"), end: qsTr("End") })[bcol.b.kind] + "  ·  " + bcol.b.id }
                                IconButton { visible: bcol.b.kind !== "start"; icon: "trash-2"; hoverTint: Ui.bad; tip: qsTr("Remove block (Delete)"); onClicked: ed.removeSelected() }
                            }
                            FieldLabel { text: qsTr("Title") }
                            Field { objectName: "wfTitle"; Layout.fillWidth: true; text: bcol.b.title || ""; onEditingFinished: if (text !== (bcol.b.title || "")) ed.setField(bcol.b.id, "title", text) }

                            // agent
                            FieldLabel { visible: bcol.b.kind === "agent"; text: qsTr("Model") }
                            Select {
                                objectName: "wfModel"
                                visible: bcol.b.kind === "agent"
                                Layout.fillWidth: true
                                readonly property bool missing: (bcol.b.model || "") !== "" && !ed.usableModels.some(m => m.id === bcol.b.model)
                                readonly property var models: missing ? ed.usableModels.concat([{ id: bcol.b.model, missing: true }]) : ed.usableModels
                                model: [qsTr("Choose a model")].concat(models.map(m => m.missing ? qsTr("%1 (not available)").arg(m.id) : backend.modelLabel(m.id)))
                                currentIndex: models.findIndex(m => m.id === bcol.b.model) + 1
                                onActivated: (i) => ed.setField(bcol.b.id, "model", i === 0 ? "" : models[i - 1].id)
                            }
                            FieldLabel { visible: bcol.b.kind === "agent"; text: qsTr("Role (a label)") }
                            Field { visible: bcol.b.kind === "agent"; Layout.fillWidth: true; text: bcol.b.role || ""; placeholderText: qsTr("planner, tester, …")
                                    onEditingFinished: if (text !== (bcol.b.role || "")) ed.setField(bcol.b.id, "role", text) }
                            FieldLabel { visible: bcol.b.kind === "agent"; text: qsTr("Instructions") }
                            CodeArea {
                                id: instr
                                objectName: "wfInstructions"
                                visible: bcol.b.kind === "agent"
                                Layout.fillWidth: true
                                rows: 6
                                wrapMode: TextEdit.Wrap
                                text: bcol.b.instructions || ""
                                placeholder: qsTr("What this block does. {{from.<block>.<slot>}} brings in an earlier block's output.")
                                onTextChanged: commitInstr.restart()
                                Timer { id: commitInstr; interval: 600; onTriggered: if (bcol.b.kind === "agent" && instr.text !== (bcol.b.instructions || "")) ed.setField(bcol.b.id, "instructions", instr.text) }
                            }
                            FieldLabel { visible: bcol.b.kind === "agent"; text: qsTr("Workspace") }
                            Segmented {
                                visible: bcol.b.kind === "agent"
                                Layout.fillWidth: true
                                small: true
                                options: [{ key: "write", label: qsTr("Writes") }, { key: "read-only", label: qsTr("Reads") }, { key: "none", label: qsTr("None") }]
                                current: bcol.b.workspace || "read-only"
                                onPicked: k => ed.setField(bcol.b.id, "workspace", k)
                            }
                            FieldLabel { visible: bcol.b.kind === "agent"; text: qsTr("Done when") }
                            Flow {
                                visible: bcol.b.kind === "agent"
                                Layout.fillWidth: true
                                spacing: 6
                                Repeater {
                                    model: [["headline", qsTr("a headline")], ["outputs", qsTr("its outputs")], ["tests_passed", qsTr("tests after the last edit")], ["committed", qsTr("committed")]]
                                    Chip {
                                        required property var modelData
                                        readonly property bool on: (bcol.b.dod || []).indexOf(modelData[0]) >= 0
                                        text: modelData[1]; icon: on ? "check" : ""
                                        clickable: true; filled: on; tint: on ? Ui.accent : Ui.muted
                                        onClicked: { const d = (bcol.b.dod || []).filter(x => x !== modelData[0]); if (!on) d.push(modelData[0]); ed.setField(bcol.b.id, "dod", d) }
                                    }
                                }
                            }
                            FieldLabel { visible: bcol.b.kind === "agent"; text: qsTr("Outputs (what later blocks can use)") }
                            Repeater {
                                model: bcol.b.kind === "agent" ? ((bcol.b.outputs || {}).slots || []) : []
                                RowLayout {
                                    required property var modelData
                                    required property int index
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Text { textFormat: Text.PlainText; text: "{{from." + bcol.b.id + "." + modelData.id + "}}"; color: Ui.accent; font.family: Ui.mono; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; elide: Text.ElideRight }
                                    IconButton { icon: "x"; iconSize: 13; tip: qsTr("Remove output"); onClicked: { const i = index; ed.mutate(c => { c.blocks.find(x => x.id === bcol.b.id).outputs.slots.splice(i, 1) }) } }
                                }
                            }
                            RowLayout {
                                visible: bcol.b.kind === "agent"
                                Layout.fillWidth: true
                                Field { id: slotName; Layout.fillWidth: true; placeholderText: qsTr("new output, e.g. plan") }
                                PrimaryButton {
                                    text: qsTr("Add"); quiet: true; implicitHeight: 30
                                    enabled: /^[a-z][a-z0-9_]*$/.test(slotName.text.trim())
                                    onClicked: {
                                        const id = slotName.text.trim()
                                        ed.mutate(c => { const o = c.blocks.find(x => x.id === bcol.b.id); o.outputs = o.outputs || { headline: true, slots: [] }; o.outputs.slots = o.outputs.slots || []
                                                         if (!o.outputs.slots.some(s => s.id === id)) o.outputs.slots.push({ id: id, label: id, kind: "text", required: true }) })
                                        slotName.text = ""
                                    }
                                }
                            }

                            // gate
                            FieldLabel { visible: bcol.b.kind === "gate"; text: qsTr("What you're asked") }
                            Field { visible: bcol.b.kind === "gate"; Layout.fillWidth: true; text: bcol.b.prompt || ""
                                    onEditingFinished: if (text !== (bcol.b.prompt || "")) ed.setField(bcol.b.id, "prompt", text) }
                            // join
                            FieldLabel { visible: bcol.b.kind === "join"; text: qsTr("Goes on when") }
                            Segmented {
                                visible: bcol.b.kind === "join"
                                Layout.fillWidth: true
                                small: true
                                options: [{ key: "all", label: qsTr("Every branch is in") }, { key: "any", label: qsTr("The first is in") }]
                                current: bcol.b.join || "all"
                                onPicked: k => ed.setField(bcol.b.id, "join", k)
                            }
                            // end
                            FieldLabel { visible: bcol.b.kind === "end"; text: qsTr("At the end") }
                            Flow {
                                visible: bcol.b.kind === "end"
                                Layout.fillWidth: true
                                spacing: 6
                                Repeater {
                                    model: [["pr", qsTr("a draft pull request")], ["report", qsTr("a report")]]
                                    Chip {
                                        required property var modelData
                                        readonly property bool on: (bcol.b.actions || []).indexOf(modelData[0]) >= 0
                                        text: modelData[1]; icon: on ? "check" : ""
                                        clickable: true; filled: on; tint: on ? Ui.accent : Ui.muted
                                        onClicked: { const d = (bcol.b.actions || []).filter(x => x !== modelData[0]); if (!on) d.push(modelData[0]); ed.setField(bcol.b.id, "actions", d) }
                                    }
                                }
                            }

                            // outcomes and where each goes
                            FieldLabel { visible: bcol.b.kind !== "end"; text: bcol.b.kind === "agent" || bcol.b.kind === "gate" ? qsTr("Outcomes and where they go") : qsTr("Goes to"); Layout.topMargin: 6 }
                            Repeater {
                                model: ed.outcomesOf(ed.block)
                                Rectangle {
                                    id: oc
                                    required property var modelData
                                    required property int index
                                    readonly property bool own: bcol.b.kind === "agent" || bcol.b.kind === "gate"
                                    readonly property var routes: ed.g.edges.filter(e => e.from === bcol.b.id && e.outcome === modelData.id)
                                    readonly property var targets: ed.g.blocks.filter(x => x.id !== bcol.b.id && x.kind !== "start")
                                    Layout.fillWidth: true
                                    implicitHeight: ocol.implicitHeight + 16
                                    radius: Ui.smallRadius + 2
                                    color: Ui.sidebar
                                    border.color: oc.routes.length ? Ui.line : Ui.warn
                                    ColumnLayout {
                                        id: ocol
                                        x: 10; y: 8; width: parent.width - 20
                                        spacing: 6
                                        RowLayout {
                                            visible: oc.own
                                            Layout.fillWidth: true
                                            spacing: 6
                                            Field { Layout.fillWidth: true; text: oc.modelData.label || oc.modelData.id
                                                    onEditingFinished: { const i = oc.index, t = text; if (t !== oc.modelData.label) ed.mutate(c => { c.blocks.find(x => x.id === bcol.b.id).outcomes[i].label = t }) } }
                                            Text { textFormat: Text.PlainText; text: oc.modelData.id; color: Ui.muted; font.family: Ui.mono; font.pixelSize: Ui.fontSmall }
                                            IconButton { icon: "x"; iconSize: 13; tip: qsTr("Remove outcome"); visible: (bcol.b.outcomes || []).length > 1
                                                         onClicked: { const id = oc.modelData.id; ed.mutate(c => { const o = c.blocks.find(x => x.id === bcol.b.id); o.outcomes = o.outcomes.filter(u => u.id !== id); c.edges = c.edges.filter(e => !(e.from === o.id && e.outcome === id)) }) } }
                                        }
                                        Repeater {
                                            model: oc.routes
                                            RowLayout {
                                                required property var modelData
                                                Layout.fillWidth: true
                                                spacing: 6
                                                Icon { name: modelData.back ? "refresh-cw" : "arrow-right"; size: 13; color: modelData.back ? Ui.warn : Ui.muted }
                                                Select {
                                                    Layout.fillWidth: true
                                                    model: oc.targets.map(x => x.title || x.id)
                                                    currentIndex: oc.targets.findIndex(x => x.id === modelData.to)
                                                    onActivated: (i) => { const eid = modelData.id, to = oc.targets[i].id; ed.mutate(c => { c.edges.find(e => e.id === eid).to = to }) }
                                                }
                                                Chip {
                                                    text: modelData.back ? qsTr("loop ≤%1").arg(modelData.max || 3) : qsTr("loop")
                                                    clickable: true; filled: !!modelData.back; tint: modelData.back ? Ui.warn : Ui.muted
                                                    tip: qsTr("A loop back: a new pass of the blocks it goes back over. Click again to raise its cap (1–10).")
                                                    onClicked: { const eid = modelData.id; ed.mutate(c => { const e = c.edges.find(x => x.id === eid)
                                                        if (!e.back) { e.back = true; e.max = 3 } else if ((e.max || 3) < 10) e.max = (e.max || 3) + 1; else { e.back = false; delete e.max } }) }
                                                }
                                                IconButton { icon: "x"; iconSize: 13; tip: qsTr("Remove route"); onClicked: { const eid = modelData.id; ed.mutate(c => { c.edges = c.edges.filter(e => e.id !== eid) }) } }
                                            }
                                        }
                                        PrimaryButton {
                                            objectName: "wfRoute_" + oc.modelData.id
                                            text: oc.routes.length ? qsTr("Also to…") : qsTr("Route it"); icon: "plus"; flat: true; quiet: true; implicitHeight: 26
                                            enabled: oc.targets.length > 0
                                            onClicked: {
                                                const from = bcol.b.id, out = oc.modelData.id
                                                const to = (oc.targets.find(x => !oc.routes.some(r => r.to === x.id) && (x.x || 0) > (bcol.b.x || 0)) || oc.targets[0]).id
                                                ed.mutate(c => c.edges.push({ id: ed.uid("e", c.edges), from: from, outcome: out, to: to }))
                                            }
                                        }
                                    }
                                }
                            }
                            PrimaryButton {
                                visible: bcol.b.kind === "agent" || bcol.b.kind === "gate"
                                text: qsTr("Add an outcome"); icon: "plus"; quiet: true; implicitHeight: 28
                                onClicked: ed.mutate(c => { const o = c.blocks.find(x => x.id === bcol.b.id); o.outcomes = o.outcomes || []; const id = ed.uid("outcome", o.outcomes); o.outcomes.push({ id: id, label: id }) })
                            }
                            Repeater { // this block's problems
                                model: ed.problems.filter(p => p.block === bcol.b.id)
                                Text { required property var modelData; Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap
                                       text: "•  " + modelData.message; color: Ui.warn; font.pixelSize: Ui.fontSmall + 1 }
                            }
                        }
                    }
                }
            }
        }
    }

    component PaletteRow: Rectangle {
        id: pr
        property string icon: ""
        property string text: ""
        signal add()
        Layout.fillWidth: true
        implicitHeight: 32
        radius: Ui.smallRadius + 2
        color: ph.hovered ? Ui.selection : "transparent"
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8
            spacing: 8
            Icon { name: pr.icon; size: 14; color: Ui.accent }
            Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: pr.text; color: Ui.strong; font.pixelSize: Ui.fontBody; elide: Text.ElideRight }
            Icon { name: "plus"; size: 12; color: Ui.muted; visible: ph.hovered }
        }
        HoverHandler { id: ph; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: pr.add() }
    }
}
