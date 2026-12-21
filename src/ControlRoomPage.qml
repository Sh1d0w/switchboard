import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The Control Room (switchboard-core: docs/site/reference/workflows.md): every project's workflow
// runs, the questions they wait on and the workflows themselves, with the editor. An Operator tab
// and the sidebar's entry under Operator. Shown only while the server has workflows.
Item {
    id: room
    objectName: "controlRoomPage"
    signal openThread(string id)
    signal openOperator()

    property string section: "runs" // runs, questions, workflows
    property string runId: ""       // the open run
    property string editId: ""      // the workflow open in the editor
    property string projectFilter: "" // a project's id ("": every project)
    property bool allChats: false   // the questions: the chats' own too
    property var cr: ({ live: [], recent: [], questions: [], counts: {} })
    property var workflows: []
    property var run: null
    property string error: ""
    property bool keyed: false      // the keys lead: the cursor's card is lit

    readonly property var runs: (cr.live || []).concat(cr.recent || []).filter(r => projectFilter === "" || r.project_id === projectFilter)
    readonly property var questions: (cr.questions || []).filter(q => projectFilter === "" || runs.some(r => r.id === q.run_id))
    // a run question's inbox card (ask.workflow_question) is left out: its question is listed above
    readonly property var chatQuestions: backend.inbox.filter(i => i.kind === "question" && !(i.ask && i.ask.workflow_question) && (projectFilter === "" || i.project_id === projectFilter))
    readonly property var shownWorkflows: workflows.filter(w => projectFilter === "" || w.project_id === projectFilter)

    function newestFirst(qs) { return qs.slice().sort((a, b) => (b.created || 0) - (a.created || 0) || (a.id < b.id ? 1 : -1)) }
    function projectName(id) { return (backend.projects.find(p => p.id === id) || {}).name || "" }
    function reload() {
        backend.request("GET", "/control-room", null, (err, d) => { if (!err && d) { room.cr = d; room.error = "" } else if (err) room.error = err })
        backend.request("GET", "/workflows", null, (err, d) => { if (!err && d) room.workflows = d.workflows || [] })
        if (runId !== "") loadRun()
    }
    function loadRun() {
        const id = runId
        backend.request("GET", "/workflow-runs/" + id, null, (err, d) => { if (!err && d && room.runId === id) room.run = d })
    }
    function open(what, id) {
        if (what === "run") { if (runId === "") backTo = editId !== "" ? "workflows" : section; section = "runs"; editId = ""; run = null; runId = id; loadRun() }
        else if (what === "workflow") { section = "workflows"; runId = ""; editId = id }
        else { section = what || "runs"; runId = ""; editId = "" }
        keyed = false; cursorId = ""
        Qt.callLater(takeKeys)
    }
    property string backTo: "runs" // (where a run's Esc and back arrow return: the list it was opened from)
    function back() { open(backTo, "") }
    property bool popupOpen: false
    function takeKeys() { if (visible && editId === "" && !popupOpen) forceActiveFocus() }

    // Up/Down move through the section's cards, Enter opens one, Esc goes back
    readonly property var keyList: runId !== "" || editId !== "" ? [] : section === "runs" ? runs : section === "questions" ? newestFirst(questions) : shownWorkflows
    readonly property var keyCards: section === "runs" ? runCards : section === "questions" ? questionCards : workflowRows
    property string cursorId: "" // (by id: live reloads reorder the lists)
    readonly property int cursor: keyed && cursorId !== "" ? keyList.findIndex(x => x.id === cursorId) : -1
    function step(d) {
        if (keyList.length === 0) return
        const i = cursor < 0 ? (d > 0 ? 0 : keyList.length - 1) : Math.max(0, Math.min(keyList.length - 1, cursor + d))
        cursorId = keyList[i].id
        keyed = true
        const it = keyCards.itemAt(i)
        if (!it) return
        const y = it.mapToItem(body, 0, 0).y + body.y
        if (i === 0) scroller.contentY = 0
        else if (y < scroller.contentY || it.height > scroller.height) scroller.contentY = Math.max(0, y - 12)
        else if (y + it.height > scroller.contentY + scroller.height) scroller.contentY = y + it.height - scroller.height + 12
    }
    function openCursor() {
        const x = keyList[cursor]
        if (!keyed || !x) return
        if (section === "workflows") open("workflow", x.id)
        else open("run", section === "runs" ? x.id : x.run_id)
    }
    Keys.onUpPressed: (e) => { if (activeFocus) step(-1); else e.accepted = false }
    Keys.onDownPressed: (e) => { if (activeFocus) step(1); else e.accepted = false }
    Keys.onReturnPressed: (e) => { if (activeFocus) openCursor(); else e.accepted = false }
    Keys.onEnterPressed: (e) => { if (activeFocus) openCursor(); else e.accepted = false }
    readonly property bool runOpen: visible && runId !== "" && editId === "" // (the window's Esc: back to the runs)
    function startRun(wf, task) {
        backend.request("POST", "/workflows/" + wf + "/runs", { task: task }, (err, d) => {
            if (err) { backend.toast(qsTr("The run didn't start: %1").arg(err)); return }
            room.reload()
            room.open("run", d.id)
        })
    }
    function answer(q, option, note) {
        backend.request("POST", "/workflow-questions/" + q.id + "/answer", { answer: option, note: note }, (err) => {
            if (err) backend.toast(qsTr("Not answered: %1").arg(err))
            room.reload()
        })
    }
    function statusLook(s) {
        return ({ running: { t: qsTr("Running"), c: Ui.accent }, needs_you: { t: qsTr("Needs you"), c: Ui.warn }, done: { t: qsTr("Done"), c: Ui.ok },
                  failed: { t: qsTr("Failed"), c: Ui.bad }, cancelled: { t: qsTr("Cancelled"), c: Ui.muted } })[s] || { t: s, c: Ui.muted }
    }
    function ago(ms) {
        if (!ms) return ""
        const d = new Date(ms)
        return d.toLocaleTimeString(Qt.locale(), "HH:mm")
    }

    onVisibleChanged: if (visible) { reload(); Qt.callLater(takeKeys) }
    Component.onCompleted: if (visible) reload()
    Timer { id: soon; interval: 250; onTriggered: room.reload() }
    Connections {
        target: backend
        function onWorkflowEvent(type, p) {
            if (!room.visible) return
            if (type === "workflow_step" && room.run && p.run_id === room.runId) { // the step in place, then the rest
                const steps = (room.run.steps || []).slice()
                const i = steps.findIndex(s => s.id === p.id)
                if (i >= 0) steps[i] = p; else steps.push(p)
                room.run = Object.assign({}, room.run, { steps: steps })
            }
            soon.restart()
        }
        function onControlRoomRequested(what, id) { room.open(what, id) }
    }

    Item { // the Operator's tabs
        id: head
        width: parent.width
        height: room.editId === "" ? 56 : 0
        visible: height > 0
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 22
            anchors.rightMargin: 18
            spacing: 10
            Icon { name: "headset"; size: 18; color: Ui.accent }
            Text { textFormat: Text.PlainText; text: qsTr("Operator"); color: Ui.strong; font.pixelSize: Ui.fontBody + 3; font.weight: Font.DemiBold }
            Segmented {
                objectName: "controlRoomTabs"
                cellMin: 112
                small: true
                options: [{ key: "conv", label: qsTr("Conversations") }, { key: "cr", label: qsTr("Control Room") }]
                current: "cr"
                onPicked: k => { if (k === "conv") room.openOperator() }
            }
            Item { Layout.fillWidth: true }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line; opacity: 0.6 }
    }

    RowLayout {
        anchors.fill: parent
        anchors.topMargin: head.height
        spacing: 0

        // ---- the rail: sections, the project, run one ----
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 216
            color: Qt.rgba(Ui.sidebar.r, Ui.sidebar.g, Ui.sidebar.b, 0.5)
            visible: room.editId === ""
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 4
                Select {
                    objectName: "crProject"
                    Layout.fillWidth: true
                    Layout.bottomMargin: 8
                    model: [qsTr("All projects")].concat(backend.projects.map(p => p.name))
                    currentIndex: room.projectFilter === "" ? 0 : backend.projects.findIndex(p => p.id === room.projectFilter) + 1
                    onActivated: (i) => room.projectFilter = i === 0 ? "" : backend.projects[i - 1].id
                }
                Repeater {
                    model: [{ k: "runs", t: qsTr("Runs"), i: "activity", n: room.runs.filter(r => r.status === "running" || r.status === "needs_you").length },
                            { k: "questions", t: qsTr("Questions"), i: "inbox", n: room.questions.length },
                            { k: "workflows", t: qsTr("Workflows"), i: "workflow", n: room.shownWorkflows.length }]
                    Rectangle {
                        required property var modelData
                        objectName: "crSection_" + modelData.k
                        Layout.fillWidth: true
                        implicitHeight: 34
                        radius: Ui.smallRadius + 2
                        readonly property bool on: room.section === modelData.k
                        color: on ? Ui.selection : sh.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                        RowLayout {
                            anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                            spacing: 8
                            Icon { name: modelData.i; size: 15; color: parent.parent.on ? Ui.accent : Ui.text }
                            Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: modelData.t; color: Ui.strong; font.pixelSize: Ui.fontBody }
                            Rectangle {
                                visible: modelData.n > 0
                                implicitWidth: Math.max(18, nT.implicitWidth + 10); implicitHeight: 18; radius: 9
                                color: modelData.k === "questions" ? Ui.warn : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.25)
                                Text { id: nT; anchors.centerIn: parent; textFormat: Text.PlainText; text: modelData.n; font.pixelSize: 11; font.weight: Font.DemiBold
                                       color: modelData.k === "questions" ? Ui.bg : Ui.text }
                            }
                        }
                        HoverHandler { id: sh; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: room.open(modelData.k, "") }
                    }
                }
                Item { Layout.fillHeight: true }
                PrimaryButton {
                    objectName: "crRunWorkflow"
                    Layout.fillWidth: true
                    icon: "play"
                    text: qsTr("Run a workflow")
                    enabled: room.shownWorkflows.some(w => (w.problems || []).length === 0)
                    onClicked: startPop.openFor("")
                }
                Text {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("Or type $ in a chat's message box.")
                    color: Ui.muted; font.pixelSize: Ui.fontSmall
                }
            }
            Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Ui.line; opacity: 0.6 }
        }

        // ---- the section ----
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            WorkflowEditor {
                id: editor
                anchors.fill: parent
                visible: room.editId !== ""
                workflowId: room.editId
                onClosed: { room.open("workflows", ""); room.reload() }
                onRun: (id) => startPop.openFor(id)
            }

            Flickable {
                id: scroller
                anchors.fill: parent
                visible: room.editId === ""
                contentHeight: body.implicitHeight + 48
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                ColumnLayout {
                    id: body
                    x: 28; y: 22
                    width: Math.min(scroller.width - 56, 1100)
                    spacing: 12

                    ErrorBanner { Layout.fillWidth: true; visible: room.error !== ""; text: room.error }

                    // ---- runs ----
                    RowLayout {
                        visible: room.section === "runs" && room.runId === ""
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: qsTr("Runs"); color: Ui.strong; font.pixelSize: Ui.fontTitle; font.weight: Font.DemiBold }
                        Repeater {
                            model: [["running", qsTr("Running")], ["needs_you", qsTr("Needs you")], ["done", qsTr("Done today")]]
                            Text {
                                required property var modelData
                                textFormat: Text.PlainText
                                text: modelData[1] + " " + ((room.cr.counts || {})[modelData[0]] || 0)
                                color: modelData[0] === "needs_you" && (room.cr.counts || {}).needs_you ? Ui.warn : Ui.muted
                                font.pixelSize: Ui.fontSmall + 1
                                Layout.leftMargin: 10
                            }
                        }
                    }
                    EmptyState {
                        visible: room.section === "runs" && room.runId === "" && room.runs.length === 0
                        Layout.fillWidth: true
                        icon: "workflow"
                        title: qsTr("No runs in the last day")
                        text: qsTr("Start one with Run a workflow, or type $ in a chat's message box and pick a workflow: your message is its task.")
                    }
                    Repeater {
                        id: runCards
                        model: room.section === "runs" && room.runId === "" ? room.runs : []
                        RunCard { required property var modelData; required property int index; run: modelData; lit: room.keyed && room.cursor === index
                                  Layout.fillWidth: true; onOpen: room.open("run", modelData.id) }
                    }

                    // ---- one run ----
                    RunView {
                        visible: room.section === "runs" && room.runId !== ""
                        Layout.fillWidth: true
                        run: room.run
                        questions: room.run ? room.newestFirst(room.questions.filter(q => q.run_id === room.run.id)) : []
                        onBack: room.back()
                        onOpenThread: (id) => room.openThread(id)
                        onAnswer: (q, o, n) => room.answer(q, o, n)
                        onCancel: backend.request("POST", "/workflow-runs/" + room.runId + "/cancel", {}, (err) => { if (err) backend.toast(err); room.reload() })
                    }

                    // ---- questions ----
                    RowLayout {
                        visible: room.section === "questions"
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: qsTr("Questions"); color: Ui.strong; font.pixelSize: Ui.fontTitle; font.weight: Font.DemiBold }
                        Segmented {
                            objectName: "crQuestionsFilter"
                            small: true
                            cellMin: 96
                            options: [{ key: "wf", label: qsTr("Workflows") }, { key: "all", label: qsTr("All chats") }]
                            current: room.allChats ? "all" : "wf"
                            onPicked: k => room.allChats = k === "all"
                        }
                    }
                    EmptyState {
                        visible: room.section === "questions" && room.questions.length === 0 && (!room.allChats || room.chatQuestions.length === 0)
                        Layout.fillWidth: true
                        icon: "inbox"
                        title: qsTr("Nothing waits for you")
                        text: qsTr("Approvals, loops that reached their cap and blocks that need a hand show here.")
                    }
                    Repeater {
                        id: questionCards
                        model: room.section === "questions" ? room.newestFirst(room.questions) : []
                        QuestionCard {
                            required property var modelData
                            required property int index
                            lit: room.keyed && room.cursor === index
                            objectName: "controlRoomQuestion"
                            Layout.fillWidth: true
                            q: modelData
                            onAnswer: (o, n) => room.answer(modelData, o, n)
                            onOpenRun: room.open("run", modelData.run_id)
                            onOpenThread: (id) => room.openThread(id)
                        }
                    }
                    Repeater { // the chats' own questions: answered in their chat
                        model: room.section === "questions" && room.allChats ? room.chatQuestions : []
                        Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: cq.implicitHeight + 24
                            radius: Ui.cardRadius
                            color: Ui.surface
                            border.color: Ui.line
                            RowLayout {
                                id: cq
                                x: 16; y: 12; width: parent.width - 32
                                spacing: 10
                                Icon { name: "message-square-text"; size: 15; color: Ui.muted; Layout.alignment: Qt.AlignTop }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3
                                    Text { Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                                           text: (modelData.body || "").split("\n")[0]; color: Ui.strong; font.pixelSize: Ui.fontBody }
                                    Text { textFormat: Text.PlainText; text: (backend.threads, backend.chatLabel(modelData.thread_id)) + " · " + room.projectName(modelData.project_id)
                                           color: Ui.muted; font.pixelSize: Ui.fontSmall }
                                }
                                PrimaryButton { text: qsTr("Open chat"); quiet: true; onClicked: { backend.selectProject(modelData.project_id); room.openThread(modelData.thread_id) } }
                            }
                        }
                    }

                    // ---- workflows ----
                    RowLayout {
                        visible: room.section === "workflows"
                        Layout.fillWidth: true
                        spacing: 8
                        Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: qsTr("Workflows"); color: Ui.strong; font.pixelSize: Ui.fontTitle; font.weight: Font.DemiBold }
                        PrimaryButton {
                            objectName: "crNewWorkflow"
                            icon: "plus"
                            text: qsTr("New from Feature dev")
                            quiet: true
                            enabled: (room.projectFilter || backend.projectId) !== ""
                            onClicked: {
                                const pid = room.projectFilter || backend.projectId
                                backend.request("POST", "/workflows", { project_id: pid, preset: "feature-dev" }, (err, d) => {
                                    if (err) { backend.toast(err); return }
                                    room.reload(); room.open("workflow", d.id)
                                })
                            }
                        }
                        PrimaryButton {
                            icon: "plus"
                            text: qsTr("Blank")
                            quiet: true
                            enabled: (room.projectFilter || backend.projectId) !== ""
                            onClicked: {
                                const pid = room.projectFilter || backend.projectId
                                const n = room.workflows.filter(w => w.project_id === pid).length + 1
                                backend.request("POST", "/workflows", { project_id: pid, name: qsTr("Workflow %1").arg(n), description: "",
                                                  graph: { blocks: [{ id: "start", kind: "start", title: "Start", x: 40, y: 160 },
                                                                    { id: "end", kind: "end", title: "End", x: 420, y: 160, actions: ["report"] }],
                                                           edges: [] } }, (err, d) => {
                                    if (err) { backend.toast(err); return }
                                    room.reload(); room.open("workflow", d.id)
                                })
                            }
                        }
                    }
                    EmptyState {
                        visible: room.section === "workflows" && room.shownWorkflows.length === 0
                        Layout.fillWidth: true
                        icon: "workflow"
                        title: qsTr("No workflows yet")
                        text: qsTr("Start from Feature dev (plan, approve, build, test and review in parallel, verify), or ask your coordinator to draft one.")
                    }
                    Repeater {
                        id: workflowRows
                        model: room.section === "workflows" ? room.shownWorkflows : []
                        WorkflowRow {
                            required property var modelData
                            required property int index
                            lit: room.keyed && room.cursor === index
                            Layout.fillWidth: true
                            wf: modelData
                            project: room.projectName(modelData.project_id)
                            onEdit: room.open("workflow", modelData.id)
                            onRun: startPop.openFor(modelData.id)
                        }
                    }
                }
            }
        }
    }

    // ---- run a workflow: which, and the task ----
    Popup {
        id: startPop
        objectName: "crStartPopup"
        parent: Overlay.overlay
        modal: true
        anchors.centerIn: parent
        width: 520
        padding: 20
        property string wfId: ""
        readonly property var runnable: room.shownWorkflows.filter(w => (w.problems || []).length === 0)
        function openFor(id) { wfId = id || (runnable[0] || {}).id || ""; task.text = ""; open(); task.forceActiveFocus() }
        background: Rectangle { radius: Ui.cardRadius; color: Ui.surface; border.color: Ui.line }
        contentItem: ColumnLayout {
            spacing: 10
            Text { textFormat: Text.PlainText; text: qsTr("Run a workflow"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
            Select {
                Layout.fillWidth: true
                model: startPop.runnable.map(w => w.name + "  ·  " + room.projectName(w.project_id))
                currentIndex: startPop.runnable.findIndex(w => w.id === startPop.wfId)
                onActivated: (i) => startPop.wfId = startPop.runnable[i].id
            }
            CodeArea { id: task; Layout.fillWidth: true; rows: 5; wrapMode: TextEdit.Wrap; placeholder: qsTr("The task: what to build, fix or check") }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8
                PrimaryButton { text: qsTr("Cancel"); quiet: true; onClicked: startPop.close() }
                PrimaryButton {
                    objectName: "crStart"
                    icon: "play"; text: qsTr("Start")
                    enabled: startPop.wfId !== "" && task.text.trim() !== ""
                    onClicked: { room.startRun(startPop.wfId, task.text.trim()); startPop.close() }
                }
            }
        }
    }

    // ---- pieces ----
    component RunCard: Rectangle {
        id: rc
        property var run: ({})
        property bool lit: false
        signal open()
        readonly property var look: room.statusLook(run.status)
        readonly property var agents: ((run.graph || {}).blocks || []).filter(b => b.kind === "agent")
        readonly property var doneBlocks: {
            const s = {}
            const ids = agents.map(b => b.id)
            for (const st of run.steps || []) if (st.status === "done" && !st.stale_by && ids.includes(st.block_id)) s[st.block_id] = true
            return Object.keys(s).length
        }
        readonly property var current: (run.steps || []).filter(s => s.status === "running" || s.status === "needs_you" || s.status === "waiting").map(s => {
            const b = ((run.graph || {}).blocks || []).find(x => x.id === s.block_id); return (b && b.title) || s.block_id })
        objectName: "runCard"
        implicitHeight: rcol.implicitHeight + 26
        radius: Ui.cardRadius
        color: rh.hovered ? Qt.lighter(Ui.surface, 1.04) : Ui.surface
        border.color: lit ? Ui.accent : run.status === "needs_you" ? Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.5) : Ui.line
        Rectangle { x: 0; y: 10; width: 3; height: parent.height - 20; radius: 1.5; color: rc.look.c }
        RowLayout {
            id: rcol
            x: 18; y: 13; width: parent.width - 36
            spacing: 14
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: rc.run.task || ""; elide: Text.ElideRight; maximumLineCount: 1
                       color: Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold }
                Text { Layout.fillWidth: true; textFormat: Text.PlainText; elide: Text.ElideRight
                       text: [rc.run.name, rc.run.project, rc.current.length ? qsTr("now: %1").arg(rc.current.join(", ")) : "", room.ago(rc.run.ended || rc.run.created)].filter(x => !!x).join("  ·  ")
                       color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
            }
            Text { textFormat: Text.PlainText; visible: rc.run.gen > 0; text: qsTr("Pass %1").arg(rc.run.gen + 1); color: Ui.warn; font.pixelSize: Ui.fontSmall + 1 }
            Text { textFormat: Text.PlainText; visible: rc.agents.length > 0; text: rc.doneBlocks + "/" + rc.agents.length; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono }
            Tag { text: rc.look.t; tone: rc.look.c }
        }
        HoverHandler { id: rh; cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) room.keyed = false }
        TapHandler { onTapped: rc.open() }
    }

    component QuestionCard: Rectangle {
        id: qc
        property var q: ({})
        property bool compact: false
        property bool lit: false
        signal answer(string option, string note)
        signal openRun()
        signal openThread(string id)
        objectName: "questionCard"
        implicitHeight: qcol.implicitHeight + 28
        radius: Ui.cardRadius
        color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.05)
        border.color: lit ? Ui.accent : Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.4)
        ColumnLayout {
            id: qcol
            x: 16; y: 14; width: parent.width - 32
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Icon { name: qc.q.kind === "gate" ? "shield-check" : "circle-alert"; size: 15; color: Ui.warn }
                Text { Layout.fillWidth: true; textFormat: Text.PlainText; elide: Text.ElideRight
                       text: [qc.q.block, qc.q.run_name, qc.q.project].filter(x => !!x).join("  ·  ")
                       color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                PrimaryButton { visible: !qc.compact; text: qsTr("Open run"); flat: true; quiet: true; implicitHeight: 26; onClicked: qc.openRun() }
                PrimaryButton { visible: !!qc.q.thread_id; text: qsTr("Open chat"); flat: true; quiet: true; implicitHeight: 26; onClicked: qc.openThread(qc.q.thread_id) }
            }
            Text { visible: !qc.compact && !!qc.q.run_task; Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                   text: qc.q.run_task || ""; color: Ui.text; font.pixelSize: Ui.fontSmall + 1 }
            Text { Layout.fillWidth: true; textFormat: Text.PlainText /* agent-written */; wrapMode: Text.Wrap
                   text: qc.q.prompt || ""; color: Ui.strong; font.pixelSize: Ui.fontBody }
            Field { id: note; Layout.fillWidth: true; placeholderText: qsTr("A note for the next pass (optional)") }
            Flow {
                Layout.fillWidth: true
                spacing: 8
                Repeater {
                    model: qc.q.options || []
                    PrimaryButton {
                        required property var modelData
                        required property int index
                        objectName: "qOption_" + modelData.id
                        text: modelData.label || modelData.id
                        quiet: index > 0
                        onClicked: qc.answer(modelData.id, note.text)
                    }
                }
            }
        }
    }

    component RunView: ColumnLayout {
        id: rv
        property var run: null
        property var questions: []
        signal back()
        signal openThread(string id)
        signal answer(var q, string option, string note)
        signal cancel()
        readonly property var look: room.statusLook(run ? run.status : "")
        readonly property var blocks: run && run.graph ? run.graph.blocks || [] : []
        function titleOf(id) { const b = blocks.find(x => x.id === id); return (b && b.title) || id }
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            IconButton { icon: "arrow-left"; tip: qsTr("All runs"); onClicked: rv.back() }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: rv.run ? rv.run.task : ""; elide: Text.ElideRight
                       color: Ui.strong; font.pixelSize: Ui.fontLarge + 1; font.weight: Font.DemiBold }
                Text { textFormat: Text.PlainText; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                       text: rv.run ? [rv.run.name + " rev " + rv.run.rev, rv.run.project, rv.run.gen > 0 ? qsTr("pass %1").arg(rv.run.gen + 1) : "", rv.run.error].filter(x => !!x).join("  ·  ") : "" }
            }
            Tag { text: rv.look.t; tone: rv.look.c }
            PrimaryButton { visible: !!rv.run && !!rv.run.host_thread; icon: "message-square"; text: qsTr("Run chat"); quiet: true; onClicked: rv.openThread(rv.run.host_thread) }
            ConfirmButton { objectName: "crStopRun"; visible: !!rv.run && (rv.run.status === "running" || rv.run.status === "needs_you"); icon: "square"
                            text: qsTr("Stop run"); confirmText: qsTr("Stop every block?"); flat: false; onConfirmed: rv.cancel() }
        }
        Repeater {
            model: rv.questions
            QuestionCard {
                required property var modelData
                Layout.fillWidth: true
                compact: true
                q: modelData
                onAnswer: (o, n) => rv.answer(modelData, o, n)
                onOpenThread: (id) => rv.openThread(id)
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 330
            radius: Ui.cardRadius
            color: Qt.rgba(Ui.sidebar.r, Ui.sidebar.g, Ui.sidebar.b, 0.6)
            border.color: Ui.line
            WorkflowGraph {
                objectName: "runGraph"
                anchors.fill: parent
                anchors.margins: 14
                graph: rv.run ? rv.run.graph : ({ blocks: [], edges: [] })
                steps: rv.run ? rv.run.steps || [] : []
                loops: rv.run ? rv.run.loops || {} : {}
                onOpenStep: (s) => { if (s.thread_id) rv.openThread(s.thread_id) }
            }
        }
        Text { textFormat: Text.PlainText; text: qsTr("Steps"); color: Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold; Layout.topMargin: 4 }
        Repeater {
            model: rv.run ? (rv.run.steps || []).slice().reverse() : []
            Rectangle {
                id: sc
                required property var modelData
                objectName: "stepCard"
                readonly property var look: room.statusLook(modelData.stale_by ? "cancelled" : modelData.status === "waiting" ? "running" : modelData.status)
                Layout.fillWidth: true
                implicitHeight: scol.implicitHeight + 22
                radius: Ui.cardRadius
                color: Ui.surface
                border.color: Ui.line
                opacity: modelData.stale_by ? 0.6 : 1
                ColumnLayout {
                    id: scol
                    x: 16; y: 11; width: parent.width - 32
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Text { textFormat: Text.PlainText; text: rv.titleOf(sc.modelData.block_id); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                        Text { textFormat: Text.PlainText; text: qsTr("pass %1").arg(sc.modelData.pass) + (sc.modelData.generation > 0 ? " · " + qsTr("loop %1").arg(sc.modelData.generation) : "")
                               color: Ui.muted; font.pixelSize: Ui.fontSmall }
                        Icon { visible: !!sc.modelData.outcome && sc.modelData.block_id !== "start"; name: "arrow-right"; size: 12; color: Ui.muted }
                        Text { visible: !!sc.modelData.outcome && sc.modelData.block_id !== "start"; textFormat: Text.PlainText; text: sc.modelData.outcome || ""; color: Ui.text; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                        Item { Layout.fillWidth: true }
                        Tag { text: sc.modelData.stale_by ? qsTr("Outdated") : sc.modelData.status === "waiting" ? qsTr("Waiting") : sc.look.t; tone: sc.look.c }
                        PrimaryButton { visible: !!sc.modelData.thread_id; text: qsTr("Open chat"); flat: true; quiet: true; implicitHeight: 26; onClicked: rv.openThread(sc.modelData.thread_id) }
                    }
                    Text { visible: !!sc.modelData.headline; Layout.fillWidth: true; textFormat: Text.PlainText /* agent-written */; wrapMode: Text.Wrap
                           text: sc.modelData.headline || ""; color: Ui.text; font.pixelSize: Ui.fontBody }
                    Repeater {
                        model: sc.modelData.issues || []
                        RowLayout {
                            required property string modelData
                            Layout.fillWidth: true; spacing: 6
                            Icon { name: "triangle-alert"; size: 13; color: Ui.warn; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                            Text { Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: parent.modelData; color: Ui.warn; font.pixelSize: Ui.fontSmall + 1 }
                        }
                    }
                    Text { visible: !!sc.modelData.note; Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap
                           text: qsTr("Your note: %1").arg(sc.modelData.note || ""); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                }
            }
        }
    }

    component WorkflowRow: Rectangle {
        id: wr
        property var wf: ({})
        property string project: ""
        property bool lit: false
        signal edit()
        signal run()
        readonly property var agents: ((wf.graph || {}).blocks || []).filter(b => b.kind === "agent")
        readonly property bool runnable: (wf.problems || []).length === 0
        objectName: "workflowRow"
        implicitHeight: wcol.implicitHeight + 26
        radius: Ui.cardRadius
        color: wh.hovered ? Qt.lighter(Ui.surface, 1.04) : Ui.surface
        border.color: lit ? Ui.accent : Ui.line
        RowLayout {
            id: wcol
            x: 18; y: 13; width: parent.width - 36
            spacing: 12
            Icon { name: "workflow"; size: 18; color: Ui.accent; Layout.alignment: Qt.AlignTop; Layout.topMargin: 2 }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                RowLayout {
                    spacing: 8
                    Text { textFormat: Text.PlainText; text: wr.wf.name || ""; color: Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold }
                    Text { visible: !!wr.wf.slug; textFormat: Text.PlainText; text: "$" + (wr.wf.slug || ""); color: Ui.accent; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono }
                    Text { textFormat: Text.PlainText; text: [wr.project, qsTr("rev %1").arg(wr.wf.rev)].join("  ·  "); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                }
                Text { Layout.fillWidth: true; textFormat: Text.PlainText; elide: Text.ElideRight
                       text: wr.agents.map(b => b.title).join("  →  ") || qsTr("No agent blocks yet"); color: Ui.text; font.pixelSize: Ui.fontSmall + 1 }
                Text { visible: !wr.runnable; Layout.fillWidth: true; textFormat: Text.PlainText; elide: Text.ElideRight
                       text: qsTr("Draft: %1").arg(((wr.wf.problems || [])[0] || {}).message || ""); color: Ui.warn; font.pixelSize: Ui.fontSmall + 1 }
            }
            PrimaryButton { text: qsTr("Edit"); icon: "pencil"; quiet: true; onClicked: wr.edit() }
            PrimaryButton { objectName: "wfRun"; text: qsTr("Run"); icon: "play"; enabled: wr.runnable; onClicked: wr.run() }
        }
        HoverHandler { id: wh; cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) room.keyed = false }
        TapHandler { onTapped: wr.edit() }
    }
}
