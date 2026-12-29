import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// The right pane of the Automations page: one automation's header (switch, Run now, more)
// and its two tabs, Setup (what runs, when, what happens) and Runs. It edits the browser's
// draft; saving and the rest are the browser's (AutomationsBrowser.qml).
Item {
    id: ed
    required property var br
    readonly property int edge: Ui.pageEdge(width)
    readonly property int column: Math.min(Ui.pageColumn, width - 2 * edge)
    readonly property var d: br.draft || ({})
    // its project's agents get connected tools (the 'Ask' switch is shown then): a server on for
    // it (its own, switched on there, or on everywhere) and network access
    property bool hasTools: false
    function checkTools() {
        const pid = d.project_id || ""
        if (pid === "") { hasTools = false; return }
        backend.request("GET", "/projects/" + pid + "/mcp", null, (e, r) => { ed.hasTools = !e && !!r && r.network !== "none" && (r.servers || []).some(s => s.enabled) })
    }
    onDChanged: if ((d.project_id || "") !== toolsFor) { toolsFor = d.project_id || ""; checkTools() }
    property string toolsFor: ""
    readonly property var live: br.isNew ? ({}) : (backend.automations, backend.automation(br.selectedId))
    readonly property var project: (backend.projects.find(p => p.id === d.project_id)) || ({})
    readonly property var repos: (project.repos || []).map(r => r.name)
    property string tab: "setup"
    readonly property alias picker: picker
    readonly property alias runCount: runs.count // (for the screenshot harness)
    function focusName() { tab = "setup"; nameField.forceActiveFocus(); nameField.selectAll() }
    function load() { // a different automation (or draft) is shown
        picker.load(d.cron || "", d.once_at || 0, d.tz || "")
        menu.close()
        delArmed = false
    }
    function openRuns() { tab = "runs" }
    // the form scrolled to a section: "when" (its timetable) or "end"
    function scrollTo(where) {
        tab = "setup"
        const flick = setupScroll.contentItem
        flick.contentY = where === "end" ? Math.max(0, flick.contentHeight - flick.height) : Math.max(0, Math.min(whenSection.y - 8, flick.contentHeight - flick.height))
    }
    function run() { if (runBtn.enabled) runBtn.clicked() } // Ctrl+Enter
    // Esc closes the More menu first (it doesn't take the keyboard); true when it did
    function dismiss() { if (!menu.visible) return false; menu.close(); return true }

    // ---- delete: armed in place, then a second click (not a double click) deletes ----
    property bool delArmed: false
    property real armedAt: 0
    function armDelete() { if (br.isNew) return; delArmed = true; armedAt = Date.now(); disarm.restart(); menu.open() }
    function confirmDelete() {
        if (!delArmed) { armDelete(); return }
        if (Date.now() - armedAt < 500) return // (a double click arms, it doesn't delete)
        delArmed = false
        menu.close()
        br.remove()
    }
    Timer { id: disarm; interval: 4000; onTriggered: ed.delArmed = false }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- header ----
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: ed.edge
            Layout.maximumWidth: ed.column
            Layout.topMargin: 16
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: (ed.d.name || "").trim() !== "" ? ed.d.name : br.isNew ? qsTr("New automation") : qsTr("Untitled")
                    color: Ui.strong
                    font.pixelSize: Ui.fontLarge
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    text: (ed.project.name || "")
                          + ((ed.live.created_by || "user") !== "user" ? "  ·  " + qsTr("made by the coordinator") : "")
                          + (br.isNew ? "  ·  " + qsTr("not saved yet") : "")
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
            }
            Row { // on / paused
                spacing: 7
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: (br.isNew ? ed.d.enabled : ed.live.enabled) ? qsTr("On") : qsTr("Paused")
                    color: (br.isNew ? ed.d.enabled : ed.live.enabled) ? Ui.text : Ui.muted
                    font.pixelSize: Ui.fontBody
                }
                MiniSwitch {
                    anchors.verticalCenter: parent.verticalCenter
                    checked: !!(br.isNew ? ed.d.enabled : ed.live.enabled)
                    tip: checked ? qsTr("Pause it") : qsTr("Turn it on"); keys: "Space"
                    onToggled: (on) => br.isNew ? br.setField("enabled", on) : br.setEnabled(br.selectedId, on)
                }
            }
            PrimaryButton {
                id: runBtn
                property string phase: "" // "" | "starting" | "started"
                property string thread: ""
                quiet: br.dirty // (Save is the one to press then)
                text: phase === "started" ? qsTr("Started · Open chat") : qsTr("Run now")
                icon: phase === "started" ? "" : "play"
                trailingIcon: phase === "started" ? "chevron-right" : ""
                busy: phase === "starting"
                enabled: !br.isNew && (!br.dirty || phase === "started")
                Tip.shown: pointed && br.dirty && phase === ""
                Tip.text: qsTr("Save first"); Tip.keys: "Ctrl+S"
                Behavior on implicitWidth { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                onClicked: {
                    if (phase === "started") { br.openChat(thread); return }
                    phase = "starting"
                    br.runNow(br.selectedId, (thread) => {
                        if (thread) { runBtn.thread = thread; runBtn.phase = "started"; back.restart(); runs.reload() }
                        else runBtn.phase = ""
                    })
                }
                Timer { id: back; interval: 4000; onTriggered: runBtn.phase = "" }
                Connections { target: br; function onSelectedIdChanged() { runBtn.phase = "" } }
            }
            IconButton {
                id: more
                icon: "ellipsis"
                tip: qsTr("More")
                active: menu.visible
                onClicked: menu.visible ? menu.close() : menu.open()
                Popup { // Duplicate, Pause/Resume, Delete
                    id: menu
                    objectName: "automationMoreMenu"
                    y: more.height + 4
                    x: more.width - width
                    width: 290
                    padding: 5
                    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                    focus: true
                    // (on Delete when that key opened it)
                    onOpened: (ed.delArmed ? menuRows.itemAt(menuRows.count - 1) : contentItem).nextItemInFocusChain().forceActiveFocus(Qt.TabFocusReason)
                    onClosed: ed.delArmed = false
                    enter: Transition {
                        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
                        NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
                    }
                    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
                    background: Glass {}
                    contentItem: Column {
                        spacing: 1
                        Keys.onDeletePressed: (e) => { if (!e.isAutoRepeat) ed.confirmDelete() }
                        Repeater {
                            id: menuRows
                            model: [
                                { key: "dup", icon: "copy", label: qsTr("Duplicate"), keys: "" },
                                { key: "pause", icon: (br.isNew ? ed.d.enabled : ed.live.enabled) ? "pause" : "play",
                                  label: (br.isNew ? ed.d.enabled : ed.live.enabled) ? qsTr("Pause") : qsTr("Resume"), keys: "" },
                                { key: "runs", icon: "history", label: qsTr("Run history"), keys: "" },
                                { key: "del", icon: "trash-2", label: qsTr("Delete"), keys: "Del" }
                            ].filter(m => !br.isNew || m.key === "pause")
                            PickedRow {
                                required property var modelData
                                readonly property bool danger: modelData.key === "del"
                                readonly property bool armed: danger && ed.delArmed
                                width: 280
                                height: 32
                                lit: mh.hovered || armed
                                color: armed ? Ui.bad : !lit ? "transparent" : danger ? Ui.chipFill(Ui.bad) : Ui.fillHot
                                border.color: danger ? Ui.bad : Ui.accentInk
                                Behavior on color { ColorAnimation { duration: Ui.fast } }
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 9
                                    Icon { name: modelData.icon; size: 15; color: parent.parent.armed ? Ui.bg : parent.parent.danger ? Ui.bad : Ui.text }
                                    Text {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: parent.parent.armed ? qsTr("Delete it and its run history?") : modelData.label
                                        color: parent.parent.armed ? Ui.bg : parent.parent.danger ? Ui.bad : Ui.strong
                                        font.pixelSize: Ui.fontBody
                                        font.weight: parent.parent.armed ? Font.DemiBold : Font.Normal
                                        elide: Text.ElideRight
                                    }
                                    KeyCap { visible: modelData.keys !== "" && !parent.parent.armed; text: modelData.keys }
                                }
                                HoverHandler { id: mh; cursorShape: Qt.PointingHandCursor }
                                function act() {
                                    const k = modelData.key
                                    if (k === "del") { ed.confirmDelete(); return }
                                    menu.close()
                                    if (k === "dup") br.duplicate()
                                    else if (k === "runs") ed.tab = "runs"
                                    else if (br.isNew) br.setField("enabled", !ed.d.enabled)
                                    else br.setEnabled(br.selectedId, !ed.live.enabled)
                                }
                                TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: parent.act() }
                                KeyPress { onPressed: parent.act() }
                            }
                        }
                    }
                }
            }
        }

        // ---- tabs ----
        Row {
            id: tabs
            readonly property int pad: 11 // beside a label
            Layout.leftMargin: ed.edge - pad // (the first label lines up with the title)
            Layout.topMargin: 12
            spacing: 2
            visible: !br.isNew
            Repeater {
                model: [{ key: "setup", label: qsTr("Setup") }, { key: "runs", label: qsTr("Runs") }]
                Item {
                    required property var modelData
                    readonly property bool on: ed.tab === modelData.key
                    width: tabRow.implicitWidth + 2 * tabs.pad
                    height: 32
                    Row {
                        id: tabRow
                        anchors.centerIn: parent
                        spacing: 6
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: modelData.label
                            color: parent.parent.on ? Ui.strong : tabHover.hovered ? Ui.text : Ui.muted
                            font.pixelSize: Ui.fontBody
                            font.weight: parent.parent.on ? Font.DemiBold : Font.Normal
                        }
                        Rectangle {
                            visible: modelData.key === "runs" && runs.count > 0
                            anchors.verticalCenter: parent.verticalCenter
                            width: cnt.implicitWidth + 10; height: 16; radius: height / 2
                            color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.2)
                            Text { id: cnt; anchors.centerIn: parent; textFormat: Text.PlainText; text: runs.count; color: Ui.text; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold }
                        }
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        height: 2
                        radius: height / 2
                        width: parent.on ? parent.width - 12 : 0
                        color: Ui.accent
                        Behavior on width { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                    }
                    HoverHandler { id: tabHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: ed.tab = modelData.key }
                    KeyPress { onPressed: ed.tab = modelData.key }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line; Layout.topMargin: br.isNew ? 12 : 0 }

        // ---- Setup / Runs ----
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            AutomationRuns {
                id: runs
                anchors.fill: parent
                anchors.topMargin: 12
                anchors.bottomMargin: 12
                edge: ed.edge
                column: ed.column
                automationId: br.isNew ? "" : br.selectedId
                active: !br.isNew && br.selectedId !== ""
                opacity: ed.tab === "runs" ? 1 : 0
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                onOpenChat: (id) => br.openChat(id)
            }

            ScrollView {
                id: setupScroll
                anchors.fill: parent
                contentWidth: availableWidth
                ScrollBar.vertical.width: 6
                clip: true
                opacity: ed.tab === "setup" || br.isNew ? 1 : 0
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                ColumnLayout {
                    id: form
                    objectName: "automationForm"
                    x: ed.edge
                    width: ed.column
                    spacing: 10

                    Item { implicitHeight: 6 }

                    // a proposal being reviewed: saving here answers the agent
                    Rectangle {
                        visible: br.resolves !== ""
                        Layout.fillWidth: true
                        implicitHeight: revRow.implicitHeight + 18
                        radius: Ui.rowCorner
                        color: Qt.rgba(Ui.agent.r, Ui.agent.g, Ui.agent.b, 0.1)
                        RowLayout {
                            id: revRow
                            x: 12; y: 9
                            width: parent.width - 24
                            spacing: 8
                            Icon { name: "bot"; size: 15; color: Ui.agent }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                text: qsTr("The coordinator's proposal, as a draft. Saving it here declines its request: you saved your own version.")
                                color: Ui.text
                                font.pixelSize: Ui.fontBody
                            }
                        }
                    }

                    // ---- What runs ----
                    Section { text: qsTr("What runs") }
                    FieldLabel { text: qsTr("Name") }
                    Field {
                        id: nameField
                        Layout.fillWidth: true
                        placeholderText: qsTr("e.g. Nightly dependency check")
                        text: ed.d.name || ""
                        maximumLength: 120
                        onTextEdited: br.setField("name", text)
                    }
                    FieldLabel { text: qsTr("Instructions") }
                    Rectangle {
                        id: taskBox
                        Layout.fillWidth: true
                        readonly property real line: 19
                        implicitHeight: Math.min(Math.max(5, taskEdit.lineCount) , 12) * line + 20
                        radius: Ui.rowCorner
                        color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
                        border.color: taskEdit.activeFocus ? Ui.accent : Ui.line
                        Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                        Behavior on implicitHeight { NumberAnimation { duration: Ui.fast } }
                        Flickable {
                            id: taskFlick
                            anchors.fill: parent
                            anchors.margins: 10
                            clip: true
                            contentHeight: taskEdit.contentHeight
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: ScrollBar {}
                            TextEdit {
                                id: taskEdit
                                width: taskFlick.width
                                textFormat: TextEdit.PlainText
                                wrapMode: TextEdit.Wrap
                                text: ed.d.task || ""
                                color: Ui.strong
                                font.pixelSize: Ui.fontBody
                                selectByMouse: true
                                selectionColor: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
                                onTextChanged: if (text !== (ed.d.task || "") && br.draft) br.setField("task", text)
                                onCursorRectangleChanged: {
                                    const r = cursorRectangle
                                    if (taskFlick.contentY >= r.y) taskFlick.contentY = r.y
                                    else if (taskFlick.contentY + taskFlick.height <= r.y + r.height) taskFlick.contentY = r.y + r.height - taskFlick.height
                                }
                                activeFocusOnTab: true
                                Keys.onTabPressed: (e) => Ui.tabOn(taskEdit, true, e)
                                Keys.onBacktabPressed: (e) => Ui.tabOn(taskEdit, false, e)
                            }
                            Text {
                                visible: taskEdit.text === "" && !taskEdit.activeFocus
                                width: taskFlick.width
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: qsTr("What should the agent do each time? e.g. Update the dependencies, run the tests, and if they pass, commit on your branch and report what changed.")
                                color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.75)
                                font.pixelSize: Ui.fontBody
                            }
                        }
                        TapHandler { onTapped: taskEdit.forceActiveFocus() }
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: qsTr("The agent starts fresh each run and sees only this text plus the project's memory and skills.")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                    Note {
                        visible: ed.project.permission === "ask"
                        tone: Ui.warn
                        icon: "triangle-alert"
                        text: qsTr("This project asks before commands and edits: a run waits for your approval at each one.")
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        uniformCellWidths: true
                        columnSpacing: 14
                        rowSpacing: 4
                        FieldLabel { text: qsTr("Project") }
                        FieldLabel { text: qsTr("Model") }
                        Select {
                            id: projSel
                            Layout.fillWidth: true
                            enabled: br.isNew
                            model: backend.projects.map(p => p.name)
                            currentIndex: backend.projects.findIndex(p => p.id === ed.d.project_id)
                            onActivated: (i) => br.setProject(backend.projects[i].id)
                            HoverHandler { id: projHover }
                            Tip.shown: projHover.hovered && !br.isNew
                            Tip.text: qsTr("It stays in this project. Duplicate it to use it in another.")
                        }
                        ModelSelect { // (a model it names that's gone, or can't use tools, stays chosen)
                            objectName: "automationModel"
                            Layout.fillWidth: true
                            models: backend.models.filter(m => !m.caps || m.caps.tools !== false)
                            choices: [{ id: "", name: qsTr("Project default"),
                                        note: (backend.models, backend.providers, ed.project.default_model ? backend.modelText(ed.project.default_model) : qsTr("none")) }]
                            value: ed.d.model || ""
                            onPicked: (id) => br.setField("model", id)
                        }
                    }

                    // repositories (only when there's a choice)
                    FieldLabel { text: qsTr("Repositories"); visible: ed.repos.length > 1 }
                    RowLayout {
                        visible: ed.repos.length > 1
                        Layout.fillWidth: true
                        spacing: 8
                        Flow {
                            id: repoFlow
                            Layout.fillWidth: true
                            spacing: 6
                            transform: Translate { id: repoShift }
                            Repeater {
                                model: ed.repos
                                Chip {
                                    required property string modelData
                                    readonly property bool on: (ed.d.repos || []).length === 0 || ed.d.repos.indexOf(modelData) >= 0
                                    text: modelData
                                    icon: "folder-git-2"
                                    clickable: true
                                    filled: on
                                    tint: on ? Ui.accentInk : Ui.muted
                                    implicitHeight: 26
                                    onClicked: if (!br.toggleRepo(modelData, ed.repos)) repoNudge.restart()
                                }
                            }
                        }
                        PrimaryButton {
                            quiet: true; flat: true; implicitHeight: 26
                            visible: (ed.d.repos || []).length > 0
                            text: qsTr("All")
                            onClicked: br.setField("repos", [])
                        }
                    }
                    SequentialAnimation {
                        id: repoNudge
                        NumberAnimation { target: repoShift; property: "x"; to: 4; duration: 50 }
                        NumberAnimation { target: repoShift; property: "x"; to: -4; duration: 70 }
                        NumberAnimation { target: repoShift; property: "x"; to: 0; duration: 50 }
                    }
                    Text {
                        visible: ed.repos.length > 1
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: (ed.d.repos || []).length === 0 ? qsTr("All of them, and any added to the project later. A run's container checks out only the repositories chosen here.")
                                                             : qsTr("A run's container checks out only these. At least one.")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }

                    // ---- When ----
                    Section { id: whenSection; text: qsTr("When"); Layout.topMargin: 10 }
                    SchedulePicker {
                        id: picker
                        Layout.fillWidth: true
                        onChanged: (cron, onceAt, tz) => br.setSchedule(cron, onceAt, tz)
                    }

                    // ---- What happens ----
                    Section { text: qsTr("What happens"); Layout.topMargin: 10 }
                    FieldLabel { text: qsTr("Run as") }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Repeater {
                            model: [
                                { key: "helper", icon: "users", title: qsTr("Agent under the coordinator"), text: qsTr("Reports to the project's main chat, which can follow up.") },
                                { key: "chat", icon: "message-square", title: qsTr("Its own chat"), text: qsTr("A standalone chat in the project; the coordinator isn't involved.") }
                            ]
                            Rectangle {
                                required property var modelData
                                readonly property bool on: (ed.d.mode || "helper") === modelData.key
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                Layout.preferredWidth: 1
                                implicitHeight: rc.implicitHeight + 22
                                radius: Ui.rowCorner
                                color: on ? Ui.fillHot : rh.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                                border.color: on ? "transparent" : Ui.line
                                Behavior on color { ColorAnimation { duration: Ui.fast } }
                                Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                                RowLayout {
                                    id: rc
                                    x: 12; y: 11
                                    width: parent.width - 24
                                    spacing: 10
                                    Rectangle { // the radio
                                        Layout.alignment: Qt.AlignTop
                                        Layout.topMargin: 1
                                        implicitWidth: 16; implicitHeight: 16; radius: height / 2
                                        color: "transparent"
                                        border.width: 1.5
                                        border.color: parent.parent.on ? Ui.accent : Ui.muted
                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: parent.parent.parent.on ? 8 : 0; height: width; radius: width / 2
                                            color: Ui.accent
                                            Behavior on width { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 3
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 6
                                            Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: modelData.icon; size: 14; color: Ui.text }
                                            Text { Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: modelData.title; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                                        }
                                        Text { Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: modelData.text; color: Ui.mutedOn(on); font.pixelSize: Ui.fontSmall }
                                    }
                                }
                                HoverHandler { id: rh; cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: br.setField("mode", modelData.key) }
                                KeyPress { inset: false; corner: parent.radius; onPressed: br.setField("mode", modelData.key) }
                            }
                        }
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        uniformCellWidths: true
                        columnSpacing: 14
                        rowSpacing: 4
                        FieldLabel { text: qsTr("Tell me") }
                        FieldLabel { text: qsTr("After the run") }
                        Select {
                            Layout.fillWidth: true
                            readonly property var keys: ["never", "attention", "always"]
                            model: [qsTr("Never"), qsTr("Only when it needs me"), qsTr("Every time it finishes")]
                            currentIndex: Math.max(0, keys.indexOf(ed.d.notify || "attention"))
                            onActivated: (i) => br.setField("notify", keys[i])
                        }
                        Select {
                            Layout.fillWidth: true
                            readonly property var keys: ["archive", "keep"]
                            model: [qsTr("Archive it when it finishes"), qsTr("Keep it open until I mark it done")]
                            currentIndex: Math.max(0, keys.indexOf(ed.d.after || "archive"))
                            onActivated: (i) => br.setField("after", keys[i])
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: qsTr("“Needs me”: it couldn't start, it failed or was stopped, or it asked you something. A run that needs you is never archived.")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }

                    // ---- Permissions: only the user sets these ----
                    Section { text: qsTr("Permissions"); Layout.topMargin: 10 }
                    Repeater {
                        model: [
                            { key: "allow_push", icon: "cloud-upload", title: qsTr("Allow push"), text: qsTr("This automation may push its own branch.") },
                            { key: "allow_pr", icon: "git-pull-request", title: qsTr("Allow pull request"), text: qsTr("…and open a pull request for it.") }
                        ]
                        RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 10
                            Icon { name: modelData.icon; size: 16; color: ed.d[modelData.key] ? Ui.accentInk : Ui.muted }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: modelData.title; color: Ui.strong; font.pixelSize: Ui.fontBody }
                                Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: modelData.text; color: Ui.muted; font.pixelSize: Ui.fontSmall }
                            }
                            MiniSwitch {
                                checked: !!ed.d[modelData.key]
                                onToggled: (on) => br.setPermission(modelData.key, on)
                            }
                        }
                    }
                    // connected tools set to Ask (shown only when its project has some)
                    RowLayout {
                        visible: ed.hasTools || !!ed.d.allow_mcp_ask
                        Layout.fillWidth: true
                        spacing: 10
                        Icon { Layout.alignment: Qt.AlignTop; name: "plug"; size: 16; color: ed.d.allow_mcp_ask ? Ui.accentInk : Ui.muted }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: qsTr("May use 'Ask' tools without asking"); color: Ui.strong; font.pixelSize: Ui.fontBody }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                text: qsTr("Connected tools set to Ask (creating or changing things in Jira, for example) run without waiting for you, only while this automation is running. Tools set to Off stay off.")
                                color: Ui.muted; font.pixelSize: Ui.fontSmall
                            }
                        }
                        MiniSwitch {
                            Layout.alignment: Qt.AlignTop
                            checked: !!ed.d.allow_mcp_ask
                            onToggled: (on) => br.setField("allow_mcp_ask", on)
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: qsTr("Only you can turn these on: an automation an agent proposes always starts with them off. Without them a run asks you before it pushes, or before it uses a connected tool set to Ask.")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                    Item { implicitHeight: 24 }
                }
            }
        }
    }

    // a section title inside the form
    component Section: RowLayout {
        property alias text: st.text
        Layout.fillWidth: true
        spacing: 10
        Text {
            id: st
            textFormat: Text.PlainText
            color: Ui.strong
            font.pixelSize: Ui.fontBody
            font.weight: Font.DemiBold
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line }
    }
    // a short note with an icon
    component Note: Rectangle {
        property alias text: nt.text
        property color tone: Ui.accent
        property string icon: "info"
        Layout.fillWidth: true
        implicitHeight: nr.implicitHeight + 16
        radius: Ui.rowCorner
        color: Qt.rgba(tone.r, tone.g, tone.b, 0.1)
        RowLayout {
            id: nr
            x: 10; y: 8
            width: parent.width - 20
            spacing: 8
            Icon { name: parent.parent.icon; size: 14; color: parent.parent.tone; Layout.alignment: Qt.AlignTop }
            Text { id: nt; Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: Ui.text; font.pixelSize: Ui.fontBody }
        }
    }
}
