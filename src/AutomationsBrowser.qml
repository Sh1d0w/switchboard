import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// Automations across projects: work that starts on a timetable, each run an agent in its
// own container. The list on the left (this project's by default), the selected one's
// editor on the right. Edits are a draft until saved; a draft is never thrown away by
// accident: picking another row nudges the footer, and Esc asks once before leaving.
// The enabled switches act at once. A main-area page over the current view (win.over);
// leaving returns to the view underneath.
FocusScope {
    id: br
    visible: false
    readonly property bool opened: visible
    readonly property bool held: dirty || saving // (a draft or a save in flight: Main must not uncover)
    signal showRequested()
    signal leaveRequested()
    focus: true
    function focusSearch() { br.forceActiveFocus(); search.forceActiveFocus() }
    property var focusBeforeModal: null // (restored when the last modal over the page closes)
    Connections {
        target: Ui
        function onOpenModalsChanged() {
            if (!br.visible) return
            if (Ui.modals > 0) {
                const f = br.Window.activeFocusItem
                for (let p = f; p; p = p.parent)
                    if (p === br) { br.focusBeforeModal = f; break }
            } else {
                const f = br.focusBeforeModal; br.focusBeforeModal = null
                Qt.callLater(() => {
                    if (f && f.visible) { f.forceActiveFocus(); return }
                    const cur = br.Window.activeFocusItem
                    for (let p = cur; p; p = p.parent)
                        if (p === br) return // (already inside the page)
                    br.focusSearch()
                })
            }
        }
    }
    function open() { if (!visible) showRequested() }
    function close() { if (visible) leaveRequested() }
    // (as in a dialog: the ring shows for the keyboard, not for a click; Esc belongs to a
    //  focused control's own handler first, and leaves the page only if it doesn't take it)
    Keys.onShortcutOverride: (e) => { if ([Qt.Key_Tab, Qt.Key_Backtab, Qt.Key_Up, Qt.Key_Down].includes(e.key)) Ui.keyFocus = true; e.accepted = false }
    Item {
        anchors.fill: parent
        z: 1000
        PointHandler { onActiveChanged: if (active) Ui.keyFocus = false }
    }
    Keys.onEscapePressed: (e) => { e.accepted = true; if (!e.isAutoRepeat) pressEscape() }

    // ---- state ----
    property string projectFilter: ""  // "" = all projects
    property string selectedId: ""
    property bool isNew: false
    property var draft: null           // the editor's fields
    property var base: null            // what the draft started from
    property string resolves: ""       // an agent's proposal this draft answers (Review in editor)
    property string saveError: ""
    property int baseRev: -1           // the revision the draft started from (sent as if_rev)
    property bool conflict: false      // the save found it changed elsewhere: reload or overwrite
    property bool saving: false
    property bool escArmed: false      // Esc once more discards and closes
    readonly property bool narrow: width < 960 // (no room for the count, nor for words beside the buttons under the form)
    readonly property Item editorPane: editor // (for the screenshot harness)
    property real now: Date.now()
    readonly property string query: search.text.trim().toLowerCase()
    readonly property var fields: ["project_id", "name", "task", "cron", "once_at", "tz", "repos", "model", "mode", "notify", "after", "allow_push", "allow_pr", "allow_mcp_ask"]
    readonly property bool dirty: draft !== null && (isNew || keyOf(draft) !== keyOf(base))
    readonly property bool canSave: draft !== null && draft.name.trim() !== "" && draft.task.trim() !== "" && editor.picker.valid
    readonly property bool hasAny: backend.automations.length > 0
    readonly property bool showHint: backend.automations.some(a => a.legacy) && !hintGone
    property bool hintGone: backend.pref("automations/hintDismissed", false) === true || backend.pref("automations/hintDismissed", false) === "true"

    // ---- the draft ----
    function editable(a) {
        return {
            project_id: a.project_id || "", name: a.name || "", task: a.task || "", cron: a.cron || "", once_at: a.once_at || 0,
            tz: a.tz || "", repos: (a.repos || []).slice().sort(), model: a.model || "", mode: a.mode || "helper",
            notify: a.notify || "attention", after: a.after || "archive", allow_push: !!a.allow_push, allow_pr: !!a.allow_pr,
            allow_mcp_ask: !!a.allow_mcp_ask,
            enabled: a.enabled !== false
        }
    }
    function keyOf(d) {
        if (!d) return ""
        const o = {}
        for (const f of fields) o[f] = d[f]
        return JSON.stringify(o)
    }
    function setField(k, v) {
        if (!draft) return
        const d = Object.assign({}, draft)
        d[k] = v
        draft = d
        if (!conflict) saveError = ""
        escArmed = false
    }
    function setSchedule(cron, onceAt, tz) {
        if (!draft) return
        draft = Object.assign({}, draft, { cron: onceAt > 0 ? "" : cron, once_at: Math.round(onceAt), tz: tz })
        saveError = ""
        escArmed = false
    }
    function setPermission(key, on) { // a pull request pushes too
        if (key === "allow_pr" && on) draft = Object.assign({}, draft, { allow_pr: true, allow_push: true })
        else if (key === "allow_push" && !on) draft = Object.assign({}, draft, { allow_push: false, allow_pr: false })
        else setField(key, on)
    }
    function setProject(pid) { draft = Object.assign({}, draft, { project_id: pid, repos: [] }) }
    // a repository on or off; false (and no change) when it would leave none
    function toggleRepo(name, all) {
        const cur = draft.repos.length === 0 ? all.slice() : draft.repos.slice()
        const i = cur.indexOf(name)
        if (i >= 0) {
            if (cur.length === 1) return false
            cur.splice(i, 1)
        } else cur.push(name)
        cur.sort()
        setField("repos", cur.length === all.length ? [] : cur)
        return true
    }
    function template(pid) {
        return editable({ project_id: pid, cron: "0 9 * * 1-5", tz: schedule.localZone(), enabled: true })
    }

    // ---- selection, never losing a draft ----
    function nudge() { warned = true; unwarn.restart(); shake.restart() }
    property bool warned: false
    Timer { id: unwarn; interval: 2200; onTriggered: br.warned = false }
    // the list's highlight back on what the editor holds (after a refused move)
    function keepCurrent() { list.currentIndex = isNew ? -1 : rowOf(selectedId) }
    function select(id) {
        if (id === selectedId && !isNew) return true
        if (dirty) { nudge(); keepCurrent(); return false }
        const a = backend.automation(id)
        if (!a.id) { keepCurrent(); return false }
        isNew = false
        resolves = ""
        selectedId = id
        base = editable(a)
        draft = editable(a)
        baseRev = a.rev || 0
        conflict = false
        saveError = ""
        Qt.callLater(editor.load)
        const i = rowOf(id)
        if (i >= 0) list.currentIndex = i
        return true
    }
    function newAutomation(fromDraft) {
        if (dirty) { nudge(); return false }
        const pid = projectFilter || backend.projectId || (backend.projects.length ? backend.projects[0].id : "")
        selectedId = ""
        isNew = true
        resolves = ""
        base = null
        draft = fromDraft || template(pid)
        baseRev = -1
        conflict = false
        saveError = ""
        list.currentIndex = -1
        Qt.callLater(() => { editor.load(); editor.focusName() })
        return true
    }
    function discard() { // (also Reload after a conflict: the version there is now)
        saveError = ""
        conflict = false
        escArmed = false
        resolves = ""
        if (isNew) { isNew = false; draft = null; base = null; selectedId = ""; return }
        const a = backend.automation(selectedId)
        base = a.id ? editable(a) : null
        draft = a.id ? editable(a) : null
        baseRev = a.id ? (a.rev || 0) : -1
        Qt.callLater(editor.load)
    }
    // Overwrite after a conflict: this draft, whole, over the version there is now
    function overwrite() {
        const a = backend.automation(selectedId)
        if (!a.id) { conflict = false; saveError = qsTr("It was deleted meanwhile"); return }
        base = editable(a)
        baseRev = a.rev || 0
        conflict = false
        saveError = ""
        if (dirty) save()
    }
    function duplicate() {
        if (!draft) return
        const copy = Object.assign({}, draft, { name: (draft.name || qsTr("Automation")) + qsTr(" copy"), enabled: false })
        if (dirty) { nudge(); return }
        newAutomation(copy)
    }

    // ---- talking to the server ----
    function body(d) {
        const b = {}
        for (const f of fields) b[f] = d[f]
        if (b.once_at > 0) b.cron = ""
        return b
    }
    function save() {
        if (!dirty || !canSave || saving) { if (dirty && !canSave) nudge(); return }
        saving = true
        saveError = ""
        let b
        if (isNew) {
            b = body(draft)
            b.enabled = draft.enabled
        } else { // only what changed, against the version it started from
            b = { if_rev: baseRev }
            const full = body(draft), was = body(base)
            for (const f of fields) if (JSON.stringify(full[f]) !== JSON.stringify(was[f])) b[f] = full[f]
            if (b.once_at !== undefined || b.cron !== undefined) { b.cron = full.cron; b.once_at = full.once_at; b.tz = full.tz }
            // a one-off that already ran, given a new time: it runs again
            if (b.once_at !== undefined && base.once_at > 0 && base.once_at <= Date.now() && full.once_at > Date.now()) b.enabled = true
        }
        if (resolves !== "") b.resolves = resolves
        const creating = isNew
        backend.requestStatus(creating ? "POST" : "PATCH", creating ? "/automations" : "/automations/" + selectedId, b, (status, err, a) => {
            br.saving = false
            if (status === 409) { // someone (or an agent's approved proposal) changed it since
                br.conflict = true
                br.saveError = qsTr("Changed elsewhere since you opened it: reload or overwrite")
                br.nudge()
                return
            }
            if (err) {
                br.saveError = err
                return
            }
            br.resolves = ""
            br.isNew = false
            br.selectedId = a.id
            br.base = br.editable(a)
            br.draft = br.editable(a)
            br.baseRev = a.rev || 0
            br.conflict = false
            br.escArmed = false
            backend.loadAutomations() // (the event brings it too)
            Qt.callLater(() => { const i = br.rowOf(a.id); if (i >= 0) list.currentIndex = i })
        })
    }
    function setEnabled(id, on) {
        backend.request("PATCH", "/automations/" + id, { enabled: on }, (err) => { if (err) backend.toast(err) })
    }
    function runNow(id, done) {
        backend.request("POST", "/automations/" + id + "/run", null, (err, r) => {
            if (err) { backend.toast(qsTr("Couldn't start it: %1").arg(err)); if (done) done(""); return }
            if (done) done(r && r.thread ? r.thread.id : "")
        })
    }
    function remove() {
        const id = selectedId
        backend.request("DELETE", "/automations/" + id, null, (err) => {
            if (err) { backend.toast(err); return }
            if (br.selectedId === id) { br.selectedId = ""; br.draft = null; br.base = null }
            backend.loadAutomations()
        })
    }
    function openChat(threadId) {
        if (!threadId) return
        if (dirty) { nudge(); return } // (leaving closes the popup: never with a draft)
        backend.selectThread(threadId)
        close()
    }
    function toggleRow(i) {
        if (i < 0 || i >= rows.count) return
        const r = rows.get(i)
        if (r.kind !== "r") return
        const a = backend.automation(r.aid)
        if (a.id) setEnabled(a.id, !a.enabled)
    }

    // ---- opening ----
    // on one automation, on a proposal to review, or as it was
    function openOn(id, approval) {
        if (!opened) open()
        if (approval && approval.proposal) {
            const p = Object.assign({}, approval.proposal)
            if (!p.project_id) p.project_id = approval.project_id || backend.projectId
            if (dirty) { nudge(); return } // (a draft of the user's own is never replaced)
            if (approval.op === "edit" && id) {
                const a = backend.automation(id)
                if (a.id && projectFilter !== "" && projectFilter !== a.project_id) projectFilter = a.project_id
                if (!select(id)) return
                // the proposal, over what's there; the permissions stay the user's
                draft = Object.assign(editable(p), { allow_push: base.allow_push, allow_pr: base.allow_pr, allow_mcp_ask: base.allow_mcp_ask, enabled: base.enabled })
                Qt.callLater(editor.load)
            } else {
                if (projectFilter && projectFilter !== p.project_id) projectFilter = p.project_id
                if (!newAutomation(Object.assign(editable(p), { allow_push: false, allow_pr: false, allow_mcp_ask: false }))) return
            }
            resolves = approval.id || ""
            return
        }
        if (id) {
            const a = backend.automation(id)
            if (a.id && projectFilter !== "" && projectFilter !== a.project_id) projectFilter = a.project_id
            Qt.callLater(() => br.select(id))
        } else if (approval && approval.project_id && !dirty) // one project's list
            Qt.callLater(() => br.projectFilter = approval.project_id)
    }
    onVisibleChanged: {
        if (visible) {
            now = Date.now()
            backend.reloadModels()
            if (!dirty) projectFilter = backend.projectId
            sync()
            Qt.callLater(br.takeFocus)
            // (the first row, when one is already here; openOn's own
            //  select, going on synchronously after open(), wins over it)
            const first = firstRow()
            if (selectedId === "" && !isNew && first !== "") select(first)
        } else { // a draft goes with the page
            if (isNew) { isNew = false; draft = null; base = null }
            else if (dirty) discard()
            escArmed = false
            resolves = ""
        }
    }
    function pressEscape() {
        if (editor.dismiss()) return
        if (dirty && !escArmed) { escArmed = true; disarmEsc.restart(); nudge(); return }
        close()
    }
    Timer { id: disarmEsc; interval: 4000; onTriggered: br.escArmed = false }
    function takeFocus() {
        if (!br.visible || Ui.modals > 0) return
        const f = br.Window.activeFocusItem
        for (let p = f; p; p = p.parent)
            if (p === br) return // (already inside: openOn may have focused the name)
        br.focusSearch()
    }
    Timer { interval: 30000; repeat: true; running: br.opened; onTriggered: br.now = Date.now() }

    // ---- the list: filtered, sorted, grouped; rows move rather than redraw ----
    // Group headers are model items of their own (kind "h"), not ListView sections: a section
    // property turning on over a changing model left the view's flow stale (headers painted over
    // the rows). As plain items a header always takes its space in the flow.
    ListModel { id: rows }
    function projectName(id) { const p = backend.projects.find(x => x.id === id); return p ? p.name : "" }
    function rowOf(id) {
        for (let i = 0; i < rows.count; ++i) if (rows.get(i).kind === "r" && rows.get(i).aid === id) return i
        return -1
    }
    function wanted() {
        const q = query
        const xs = backend.automations.filter(a => (projectFilter === "" || a.project_id === projectFilter)
            && (q === "" || (a.name || "").toLowerCase().indexOf(q) >= 0 || (a.task || "").toLowerCase().indexOf(q) >= 0))
        const rank = a => (a.running_thread ? 0 : a.enabled ? 1 : 2)
        const nextOf = a => (a.next && a.next.length ? a.next[0] : Number.MAX_SAFE_INTEGER)
        xs.sort((a, b) => {
            if (projectFilter === "") {
                const pa = projectName(a.project_id).toLowerCase(), pb = projectName(b.project_id).toLowerCase()
                if (pa !== pb) return pa < pb ? -1 : 1
            }
            return rank(a) - rank(b) || nextOf(a) - nextOf(b) || (a.name || "").localeCompare(b.name || "")
        })
        return xs
    }
    // the view's items: each project's header (all-projects view only), then its rows
    function itemsOf() {
        const out = []
        let last = null
        for (const a of wanted()) {
            const pn = projectName(a.project_id)
            if (projectFilter === "" && pn !== last) { out.push({ kind: "h", aid: "", project: pn }); last = pn }
            out.push({ kind: "r", aid: a.id, project: pn })
        }
        return out
    }
    function itemKey(item) { return item.kind === "h" ? "h|" + item.project : item.aid }
    function firstRow() {
        for (let i = 0; i < rows.count; ++i) if (rows.get(i).kind === "r") return rows.get(i).aid
        return ""
    }
    function sync() {
        const items = itemsOf()
        const want = {}
        for (const it of items) want[itemKey(it)] = true
        for (let i = rows.count - 1; i >= 0; --i) if (!want[itemKey(rows.get(i))]) rows.remove(i)
        for (let i = 0; i < items.length; ++i) {
            const r = items[i]
            if (i < rows.count && itemKey(rows.get(i)) === itemKey(r)) { rows.set(i, r); continue }
            let j = -1
            for (let k = i + 1; k < rows.count; ++k) if (itemKey(rows.get(k)) === itemKey(r)) { j = k; break }
            if (j >= 0) { rows.move(j, i, 1); rows.set(i, r) } else rows.insert(i, r)
        }
        if (selectedId !== "") list.currentIndex = rowOf(selectedId)
    }
    onProjectFilterChanged: {
        sync()
        // the selected one went out of view: the first that's in it, unless a draft holds the editor
        if (opened && !dirty && !isNew && selectedId !== "" && rowOf(selectedId) < 0) {
            const first = firstRow()
            if (first !== "") select(first)
            else { selectedId = ""; draft = null; base = null }
        }
    }
    onQueryChanged: sync()
    Connections {
        target: backend
        function onAutomationsChanged() {
            if (!br.opened) return
            br.sync()
            if (br.selectedId === "" || br.isNew) return
            const a = backend.automation(br.selectedId)
            if (!a.id) { // deleted elsewhere
                if (!br.dirty) { br.selectedId = ""; br.draft = null; br.base = null }
                return
            }
            if (!br.dirty && br.keyOf(br.editable(a)) !== br.keyOf(br.base)) { // changed elsewhere, nothing to lose
                br.base = br.editable(a)
                br.draft = br.editable(a)
                br.baseRev = a.rev || 0
                Qt.callLater(editor.load)
            } else if (br.keyOf(br.editable(a)) === br.keyOf(br.base)) // only switched on or off: the draft still fits
                br.baseRev = a.rev || 0
        }
        function onAutomationRequested(id, approval) { br.openOn(id, approval) }
    }

    // ---- keys ----
    Shortcut { sequence: "Ctrl+N"; context: Qt.ApplicationShortcut; enabled: br.opened && Ui.modals === 0; onActivated: br.newAutomation() }
    Shortcut { sequence: "Ctrl+S"; context: Qt.ApplicationShortcut; enabled: br.opened && Ui.modals === 0; onActivated: br.save() }
    Shortcut { sequences: ["Ctrl+Return", "Ctrl+Enter"]; context: Qt.ApplicationShortcut; enabled: br.opened && Ui.modals === 0 && !br.isNew && br.selectedId !== "" && !br.dirty; onActivated: editor.run() }
    Shortcut { sequence: "Ctrl+F"; context: Qt.ApplicationShortcut; enabled: br.opened && Ui.modals === 0; onActivated: { search.forceActiveFocus(); search.selectAll() } }

    Rectangle { anchors.fill: parent; color: Ui.bg }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // header: title, count, filter, search, New
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: Ui.pageBar
            Layout.leftMargin: Ui.pageMargin
            Layout.rightMargin: Ui.pageMargin
            spacing: 8
            Text {
                textFormat: Text.PlainText
                text: qsTr("Automations")
                color: Ui.strong
                font.pixelSize: Ui.fontHead
                font.weight: Font.DemiBold
            }
            Text {
                visible: !br.narrow
                Layout.leftMargin: 8
                textFormat: Text.PlainText
                text: br.hasAny ? qsTr("%1 on  ·  %2 in all").arg(backend.automations.filter(a => a.enabled).length).arg(backend.automations.length)
                                : qsTr("Recurring work, on a timetable")
                color: Ui.muted
                font.pixelSize: Ui.fontBody
            }
            Item { Layout.fillWidth: true }
            Select {
                id: projectBox
                Layout.preferredWidth: 190
                Layout.minimumWidth: 120
                Layout.fillWidth: true
                Layout.maximumWidth: 190
                readonly property var options: [{ id: "", label: qsTr("All projects") }].concat(
                    backend.projects.map(p => ({ id: p.id, label: p.id === backend.projectId ? qsTr("%1 (this project)").arg(p.name) : p.name })))
                model: options
                textRole: "label"
                currentIndex: Math.max(0, options.findIndex(o => o.id === br.projectFilter))
                onActivated: (i) => br.projectFilter = options[i].id
            }
            Field {
                id: search
                Layout.preferredWidth: 220
                Layout.minimumWidth: 120
                Layout.fillWidth: true
                Layout.maximumWidth: 220
                leftPadding: 30
                rightPadding: 30
                placeholderText: qsTr("Search (Ctrl+F)")
                Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 14; color: search.activeFocus ? Ui.text : Ui.muted }
                IconButton {
                    anchors.right: parent.right; anchors.rightMargin: 3; anchors.verticalCenter: parent.verticalCenter
                    width: 26; height: 26; iconSize: 13; tint: Ui.muted
                    visible: search.text !== ""
                    icon: "x"; tip: qsTr("Clear search")
                    onClicked: { search.text = ""; search.forceActiveFocus() }
                }
                Keys.onDownPressed: { br.step(1); list.forceActiveFocus() } // (into the list: Space and Delete act on it)
                Keys.onUpPressed: { br.step(-1); list.forceActiveFocus() }
            }
            PrimaryButton { text: qsTr("New"); icon: "plus"; quiet: true; onClicked: br.newAutomation() }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

        // the one-time note for schedules made before this screen
        Rectangle {
            Layout.fillWidth: true
            Layout.maximumWidth: Ui.pageColumn
            Layout.leftMargin: Ui.pageMargin
            Layout.rightMargin: Ui.pageMargin
            Layout.topMargin: br.showHint ? 12 : 0
            Layout.bottomMargin: br.showHint ? 12 : 0
            Layout.preferredHeight: br.showHint ? 36 : 0
            clip: true
            radius: Ui.rowCorner
            color: Ui.fill
            opacity: br.showHint ? 1 : 0
            visible: opacity > 0
            Behavior on Layout.preferredHeight { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
            Behavior on opacity { NumberAnimation { duration: Ui.normal } }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 4
                spacing: 8
                Icon { name: "info"; size: 14; color: Ui.muted }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: qsTr("Scheduled runs now live here, with a time zone, run history and more. Your existing ones carry on as before.")
                    color: Ui.text
                    font.pixelSize: Ui.fontBody
                    elide: Text.ElideRight
                }
                IconButton { icon: "x"; iconSize: 13; tip: qsTr("Got it"); onClicked: { backend.setPref("automations/hintDismissed", true); br.hintGone = true } }
            }
        }
        Rectangle { visible: br.showHint; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }

        // ---- body ----
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            // nothing at all yet
            Column {
                anchors.centerIn: parent
                width: Math.min(460, parent.width - 48)
                spacing: 12
                visible: opacity > 0
                opacity: !br.hasAny && !br.isNew ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "calendar-clock"; size: 40; color: Ui.muted }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    text: qsTr("Put recurring work on a timetable")
                    color: Ui.strong
                    font.pixelSize: Ui.fontTitle
                    font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: qsTr("An automation starts an agent with your instructions on a schedule: a nightly dependency check, a Monday changelog, an hourly issue triage.")
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
                PrimaryButton { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("New automation"); icon: "plus"; onClicked: br.newAutomation() }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: qsTr("Or ask in chat: “every weekday at 9, summarise yesterday's merged PRs”")
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                    font.italic: true
                }
            }

            RowLayout {
                anchors.fill: parent
                spacing: 0
                visible: br.hasAny || br.isNew

                // ---- the list ----
                Item {
                    id: listPane
                    Layout.preferredWidth: Math.max(240, Math.min(320, Math.round(br.width * 0.36)))
                    Layout.fillHeight: true
                    ListView {
                        id: list
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.topMargin: 8
                        anchors.bottomMargin: 8
                        clip: true
                        model: rows
                        currentIndex: -1
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 6 }
                        Keys.onUpPressed: br.step(-1)
                        Keys.onDownPressed: br.step(1)
                        Keys.onSpacePressed: br.toggleRow(currentIndex)
                        // Delete arms it (the menu opens on "Delete it and its run history?"); Delete again confirms
                        Keys.onDeletePressed: (e) => {
                            if (e.isAutoRepeat || br.selectedId === "" || br.isNew) return
                            if (br.dirty) { br.nudge(); return } // (save or discard the draft first)
                            editor.delArmed ? editor.confirmDelete() : editor.armDelete()
                        }
                        Keys.onReturnPressed: { if (currentIndex >= 0) { const r = rows.get(currentIndex); if (r.kind === "r") br.select(r.aid) } }
                        add: Transition {
                            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
                            NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
                        }
                        remove: Transition {
                            NumberAnimation { property: "opacity"; to: 0; duration: Ui.normal; easing.type: Easing.InCubic }
                            NumberAnimation { property: "scale"; to: 0.98; duration: Ui.normal }
                        }
                        move: Transition { NumberAnimation { property: "y"; duration: Ui.slow; easing.type: Easing.OutCubic } }
                        displaced: Transition {
                            NumberAnimation { property: "y"; duration: Ui.slow; easing.type: Easing.OutCubic }
                            NumberAnimation { property: "opacity"; to: 1; duration: Ui.normal }
                            NumberAnimation { property: "scale"; to: 1; duration: Ui.normal }
                        }
                        delegate: Item {
                            id: item
                            required property string kind
                            required property string aid
                            required property string project
                            required property int index
                            readonly property bool header: kind === "h"
                            // (one Tab stop: the current row, else the first; the arrows go on from it)
                            activeFocusOnTab: activeFocus || !header && (list.currentIndex < 0 ? index < 2 : ListView.isCurrentItem)
                            onActiveFocusChanged: if (activeFocus && list.currentIndex < 0) list.currentIndex = index
                            width: list.width - 12 // (the scrollbar runs beside the rows)
                            implicitHeight: header ? groupText.implicitHeight : 52
                            Text {
                                id: groupText
                                visible: item.header
                                width: item.width
                                leftPadding: 12
                                topPadding: 10
                                bottomPadding: 4
                                textFormat: Text.PlainText
                                text: item.project
                                color: Ui.muted
                                font.pixelSize: Ui.fontBody
                                elide: Text.ElideRight
                            }
                            AutomationRow {
                                visible: !item.header
                                width: item.width
                                a: (backend.automations, backend.automation(item.aid))
                                now: br.now
                                selected: item.aid === br.selectedId && !br.isNew
                                current: list.activeFocus && item.index === list.currentIndex
                                onClicked: { list.forceActiveFocus(); br.select(item.aid) }
                                onToggled: (on) => br.setEnabled(item.aid, on)
                                onRunNow: br.runNow(item.aid, null)
                                FocusRing { inset: true; visible: parent.current && Ui.keyFocus }
                            }
                        }
                    }
                    // a draft that isn't in the list yet
                    Rectangle {
                        visible: br.isNew
                        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                        anchors.leftMargin: 12; anchors.rightMargin: 12; anchors.bottomMargin: 8
                        height: 44
                        radius: Ui.rowCorner
                        color: Ui.selection
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 8
                            Icon { name: "plus"; size: 14; color: Ui.accentInk }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: br.draft && br.draft.name.trim() !== "" ? br.draft.name : qsTr("New automation")
                                color: Ui.strong
                                font.pixelSize: Ui.fontBody
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Text { textFormat: Text.PlainText; text: qsTr("draft"); color: Ui.warn; font.pixelSize: Ui.fontSmall }
                        }
                    }
                    // nothing matches
                    Column {
                        anchors.centerIn: parent
                        spacing: 8
                        visible: br.hasAny && rows.count === 0
                        Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "search"; size: 26; color: Ui.muted }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            textFormat: Text.PlainText
                            text: br.query !== "" ? qsTr("No automations match") : qsTr("None in this project")
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                            font.weight: Font.DemiBold
                        }
                        PrimaryButton {
                            anchors.horizontalCenter: parent.horizontalCenter
                            quiet: true
                            text: br.query !== "" ? qsTr("Clear") : qsTr("Show all projects")
                            onClicked: { if (br.query !== "") search.text = ""; else br.projectFilter = "" }
                        }
                    }
                }
                Rectangle { Layout.fillHeight: true; width: 1; color: Ui.line }

                // ---- the editor, or a hint ----
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    AutomationEditor {
                        id: editor
                        anchors.fill: parent
                        br: br
                        visible: br.draft !== null
                    }
                    Column {
                        anchors.centerIn: parent
                        spacing: 10
                        visible: br.draft === null
                        Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "calendar-clock"; size: 30; color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.6) }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            textFormat: Text.PlainText
                            text: qsTr("Select an automation, or create one (Ctrl+N)")
                            color: Ui.muted
                            font.pixelSize: Ui.fontBody
                        }
                    }
                }
            }
        }
    }

        // ---- unsaved changes: the footer is there while there are some ----
        ModalFooter {
            shown: br.dirty
            lined: true
            // its buttons end where the form does; its words start there too, given the room
            readonly property int formX: listPane.width + 1 + editor.edge
            insetLeft: br.narrow ? Ui.pageMargin : formX
            insetRight: Math.max(editor.edge, width - formX - editor.column)
            side: RowLayout {
        id: state
        readonly property bool failed: br.saveError !== ""
        readonly property bool warning: br.escArmed || br.warned
        spacing: 8
        transform: Translate { id: shiftX }
        Icon {
            visible: state.failed || state.warning
            name: state.failed ? "circle-alert" : "triangle-alert"
            size: 15
            color: state.failed ? Ui.bad : Ui.warn
        }
        Text {
            objectName: "automationState"
            Layout.fillWidth: true
            textFormat: Text.PlainText // (a server error)
            elide: Text.ElideRight
            text: state.failed ? br.saveError
                : br.escArmed ? qsTr("Discard changes? Press Esc again to close without saving")
                : br.warned ? qsTr("Save or discard your changes first")
                : !br.canSave ? (br.draft && br.draft.name.trim() === "" ? qsTr("Give it a name") : br.draft && br.draft.task.trim() === "" ? qsTr("Write its instructions") : qsTr("Fix the timetable"))
                : br.isNew ? qsTr("New automation, not saved yet") : qsTr("Unsaved changes")
            color: state.failed ? Ui.bad : state.warning ? Ui.warn : Ui.text
            font.pixelSize: Ui.fontBody
        }
    }
            main: [
                PrimaryButton { objectName: "automationDiscard"; text: br.conflict ? qsTr("Reload") : qsTr("Discard"); quiet: true; onClicked: br.discard() },
                PrimaryButton {
                    objectName: "automationSave"
                    text: br.conflict ? qsTr("Overwrite") : br.isNew ? qsTr("Create") : qsTr("Save")
                    enabled: br.canSave; busy: br.saving
                    onClicked: br.conflict ? br.overwrite() : br.save()
                    Tip.shown: pointed
                    Tip.keys: "Ctrl+S"
                }
            ]
        }
    }
    SequentialAnimation {
        id: shake
        NumberAnimation { target: shiftX; property: "x"; to: 8; duration: 45 }
        NumberAnimation { target: shiftX; property: "x"; to: -7; duration: 70 }
        NumberAnimation { target: shiftX; property: "x"; to: 4; duration: 60 }
        NumberAnimation { target: shiftX; property: "x"; to: 0; duration: 50 }
    }

    // Up/Down: the next row (group headers are skipped), selected (unless a draft holds the editor)
    function step(d) {
        if (rows.count === 0) return
        let i = list.currentIndex < 0 ? (d > 0 ? -1 : rows.count) : list.currentIndex
        do {
            i = Math.max(0, Math.min(rows.count - 1, i + d))
        } while (rows.get(i).kind !== "r" && i > 0 && i < rows.count - 1)
        if (rows.get(i).kind !== "r") return // (a header at the edge: no row to land on)
        if (dirty && rows.get(i).aid !== selectedId) { nudge(); keepCurrent(); return } // (never off a draft)
        list.currentIndex = i
        list.positionViewAtIndex(i, ListView.Contain)
        select(rows.get(i).aid)
    }
}
