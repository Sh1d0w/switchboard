import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// Settings → Archived chats: every project's, for clearing out old ones. What each still holds
// (files only its workspace has, commits only its branch has) comes from the server; those are
// listed apart and Select all never takes them. The runs of one automation are one row.
// (switchboard-core: docs/site/reference/client-contract.md, "Every project's work, and archived chats")
Item {
    id: pane
    property bool active: false
    signal opened() // a chat was opened to read: Settings makes room
    readonly property int edge: Ui.pageEdge(width)
    readonly property int column: Math.min(Ui.pageColumn, width - 2 * edge)
    property string err: ""
    property string readErr: ""

    // ---- the list ----
    property var chats: []
    property bool loaded: false
    property bool got: false // a list came at least once
    property var news: ({}) // holds told while the list was being read: its answer can be older
    property bool loading: false
    property bool stale: false // it changed while it was being read
    property double now: Date.now()
    function load() {
        now = Date.now()
        loadRetention()
        read()
    }
    function read() {
        if (!backend.archivedSupported) { chats = ownList(); loaded = got = true; return }
        if (loading) { stale = true; return }
        loading = true
        news = {}
        backend.request("GET", "/archived", null, (e, r) => {
            loading = false
            loaded = true
            readErr = e || ""
            if (!e) { got = true; chats = told(r.chats || [], news); now = r.now || Date.now() }
            const have = {}
            for (const c of chats) have[c.id] = true
            const keep = {}
            for (const id in picked) if (have[id]) keep[id] = true
            picked = keep
            if (stale) { stale = false; readSoon.restart() }
        })
    }
    function told(list, by) { return list.map(c => by[c.id] ? Object.assign({}, c, { holds: by[c.id] }) : c) }
    // an older server: the chats this app knows, which it can't vouch for
    function ownList() {
        const all = {}, kids = {}
        for (const t of backend.rawThreads) { all[t.id] = t; if (t.parent_id) (kids[t.parent_id] = kids[t.parent_id] || []).push(t.id) }
        const under = (id) => (kids[id] || []).reduce((n, k) => n + 1 + under(k), 0)
        const main = (t) => t.kind === "orchestrator"
        const unsaved = (t) => t.disk === "kept" || (!!t.machine_id && t.disk !== "freed")
        return backend.rawThreads.filter(t => t.archived && !main(t) && !(all[t.parent_id] && all[t.parent_id].archived && !main(all[t.parent_id])))
            .map(t => ({ id: t.id, project_id: t.project_id, title: t.title, role: t.role, updated: t.updated, agents: under(t.id), artifacts: 0, pulls: [],
                         consult: t.consult || "", automation: t.automation || "", holds: { state: unsaved(t) ? "holds" : "unknown", unsaved: unsaved(t), unmerged: [], reason: unsaved(t) ? "" : qsTr("Update the server to see what it holds") } }))
            .sort((a, b) => a.updated - b.updated)
    }
    Timer { id: readSoon; interval: 400; onTriggered: pane.read() }
    Connections {
        target: backend
        enabled: pane.active
        function onArchiveMoved() { readSoon.restart() }
        function onArchivedHolds(items) {
            const by = {}
            for (const i of items) by[i.id] = i.holds
            if (pane.loading) pane.news = Object.assign({}, pane.news, by)
            pane.chats = pane.told(pane.chats, by)
        }
        function onServerChanged() { if (!pane.loaded) pane.read() }
    }
    onActiveChanged: if (!active) { picked = ({}); open = ({}); find.text = ""; project = "" }

    // ---- what of it shows ----
    property string project: ""
    readonly property var ages: [0, 7, 30, 90]
    property int days: 90
    readonly property string words: find.text.trim().toLowerCase()
    property var open: ({})   // the automations whose runs are listed
    property var picked: ({}) // chat id → true
    readonly property var ownProjects: backend.projects.map(p => ({ id: p.id, name: p.name })).sort((a, b) => a.name.localeCompare(b.name))
    function projectName(id) { const p = ownProjects.find(p => p.id === id); return p ? p.name : "" }
    function named(c) { return c.title || c.role || qsTr("Untitled chat") }
    // (words look through every archived chat, however new)
    readonly property var inScope: chats.filter(c => project === "" || c.project_id === project)
    readonly property var shown: inScope.filter(c => words !== "" ? (c.title + " " + (c.role || "")).toLowerCase().includes(words)
                                                                  : c.updated <= now - days * 86400000)
    function isClear(c) { return c.holds.state === "clear" || (!backend.archivedSupported && c.holds.state === "unknown") }
    // Select all's: on an older server, which can't say, all but those with files only they have
    readonly property var clear: shown.filter(isClear)
    readonly property var unsure: shown.filter(c => c.holds.state === "checking")
    readonly property var held: shown.filter(c => !isClear(c) && c.holds.state !== "checking")
    readonly property var pickedChats: shown.filter(c => picked[c.id]) // (never one a filter hides)
    readonly property var pickedHeld: pickedChats.filter(mayHold)
    function mayHold(c) { return c.holds.state !== "clear" && c.holds.state !== "checking" } // (one being checked goes only if it turns out clear)
    readonly property bool allPicked: clear.length > 0 && clear.every(c => picked[c.id])
    function pick(ids, on) {
        const p = Object.assign({}, picked)
        for (const id of ids) { if (on) p[id] = true; else delete p[id] }
        picked = p
    }

    function months(ms) {
        const d = Math.max(0, now - ms) / 86400000
        return d < 1 ? 0 : d < 60 ? Math.round(d) : Math.round(d / 30.4) * 100
    }
    function age(ms) {
        const m = months(ms)
        return m === 0 ? qsTr("today") : m === 1 ? qsTr("1 day") : m < 100 ? qsTr("%1 days").arg(m) : qsTr("%1 months").arg(m / 100)
    }
    function ageRange(list) {
        const a = months(list[list.length - 1].updated), b = months(list[0].updated)
        if (a === b) return age(list[0].updated)
        return a >= 100 ? qsTr("%1 to %2 months").arg(a / 100).arg(b / 100) : qsTr("%1 to %2").arg(age(list[list.length - 1].updated)).arg(age(list[0].updated))
    }
    function warning(c) {
        const h = c.holds, bits = []
        if (h.state === "checking") return qsTr("Checking its branch")
        if (h.unsaved) bits.push(qsTr("Unsaved files"))
        if ((h.unmerged || []).length) bits.push(bits.length ? qsTr("commits not merged in %1").arg(h.unmerged.join(", ")) : qsTr("Commits not merged in %1").arg(h.unmerged.join(", ")))
        if (!bits.length && h.state === "unknown") bits.push(h.reason || qsTr("Can't tell what it holds"))
        return bits.join(", ")
    }
    function about(c) {
        const bits = [projectName(c.project_id)]
        if (c.agents) bits.push(c.agents === 1 ? qsTr("with 1 agent") : qsTr("with %1 agents").arg(c.agents))
        const pr = (c.pulls || []).filter(p => p.state === "merged")
        if (pr.length) bits.push(pr.length === 1 ? qsTr("merged in #%1").arg(pr[0].number) : qsTr("merged in %1 requests").arg(pr.length))
        if (c.artifacts) bits.push(c.artifacts === 1 ? qsTr("made 1 artifact, which goes with it") : qsTr("made %1 artifacts, which go with it").arg(c.artifacts))
        return bits.filter(b => b).join(" · ")
    }
    function chatRow(c, inner) {
        return { key: c.id, type: "chat", ids: [c.id], id: c.id, title: named(c), warning: warning(c), line: about(c), age: age(c.updated),
                 bad: c.holds.state !== "checking", inner: inner, fixed: c.consult === "ended" }
    }
    readonly property var rows: {
        const out = []
        const head = (key, title, n) => out.push({ key: "h:" + key, type: "head", section: key, title: title, count: n })
        if (held.length) { head("held", qsTr("Still holding work"), held.length); for (const c of held) out.push(chatRow(c, false)) }
        if (unsure.length) { head("unsure", qsTr("Being checked"), unsure.length); for (const c of unsure) out.push(chatRow(c, false)) }
        if (clear.length) {
            head("clear", backend.archivedSupported ? qsTr("Nothing left to merge or save") : qsTr("Archived chats"), clear.length)
            const runs = {}
            for (const c of clear) if (c.automation) (runs[c.automation] = runs[c.automation] || []).push(c)
            for (const c of clear) {
                const list = c.automation ? runs[c.automation] : null
                if (!list || list.length < 2) { out.push(chatRow(c, false)); continue }
                if (list[0] !== c) continue
                const a = backend.automations.find(a => a.id === c.automation)
                out.push({ key: "a:" + c.automation, type: "runs", ids: list.map(x => x.id), id: c.automation, title: a ? a.name : named(c), warning: "",
                           line: qsTr("%1 · %2 runs of an automation").arg(projectName(c.project_id)).arg(list.length), age: ageRange(list), bad: false, inner: false, fixed: true })
                if (open[c.automation]) for (const x of list) out.push(chatRow(x, true))
            }
        }
        return out
    }

    // ---- deleting, bringing back ----
    function goes(list, one, many) { // "3 chats, with 4 agents"
        const agents = list.reduce((n, c) => n + (c.agents || 0), 0)
        const chats = list.length === 1 ? one : many.arg(list.length)
        return agents === 0 ? chats : agents === 1 ? qsTr("%1, with 1 agent").arg(chats) : qsTr("%1, with %2 agents").arg(chats).arg(agents)
    }
    function ask(list) { if (list.length) { confirm.going = list; confirm.open() } }
    function remove(list) {
        const reqs = {}
        for (const c of list) {
            const discard = mayHold(c)
            const k = c.project_id + (discard ? "!" : "")
            if (!reqs[k]) reqs[k] = { project: c.project_id, ids: [], discard: discard }
            reqs[k].ids.push(c.id)
        }
        backend.deleteArchived(Object.values(reqs))
        pick(list.map(c => c.id), false)
    }
    function restore(list) {
        for (const c of list) if (c.consult !== "ended") backend.archiveThread(c.id, false)
        pick(list.map(c => c.id), false)
    }

    // ---- "Delete archived chats after" (the server's: 0, never) ----
    property int retention: 0
    readonly property var retentionDays: [0, 7, 14, 30, 90]
    function loadRetention() {
        backend.request("GET", "/settings/retention", null, (e, r) => {
            if (e) { pane.err = e; return }
            pane.retention = r.days || 0
            showRetention()
        })
    }
    function showRetention() {
        const i = retentionDays.indexOf(retention)
        retSel.currentIndex = i >= 0 ? i : retentionDays.length // custom
        retCustom.text = i >= 0 ? "" : String(retention)
    }
    function saveRetention(days) {
        backend.request("PUT", "/settings/retention", { days: days }, (e) => {
            pane.err = e || ""
            if (e) { pane.showRetention(); return } // back to what's saved
            pane.retention = days
            backend.toast(days === 0 ? qsTr("Archived chats stay until you delete them")
                                     : qsTr("Archived chats are deleted after %1 days").arg(days))
        })
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        SettingsCard {
            Layout.leftMargin: pane.edge
            Layout.maximumWidth: pane.column
            Layout.topMargin: 14
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Delete archived chats after")
                description: qsTr("Never one with work that isn't merged or saved.")
                hint: qsTr("Its agents, transcript, branch, files and artifacts go too. Merged work, pull requests and project memory stay.")
                hintDoc: "concepts/done-archive-retention.md"
                controlWidth: 150
                Select {
                    id: retSel
                    objectName: "retention"
                    Layout.preferredWidth: 150
                    Accessible.name: qsTr("Delete archived chats after")
                    model: [qsTr("Never"), qsTr("7 days"), qsTr("14 days"), qsTr("30 days"), qsTr("90 days"), qsTr("Custom…")]
                    onActivated: (i) => {
                        if (i < pane.retentionDays.length) pane.saveRetention(pane.retentionDays[i])
                        else retCustom.forceActiveFocus() // saved with Enter or Set
                    }
                }
                below: [
                    RowLayout {
                        visible: retSel.currentIndex === pane.retentionDays.length
                        Layout.alignment: Qt.AlignRight
                        spacing: 8
                        Text { textFormat: Text.PlainText; text: qsTr("Days (1 to 365)"); color: Ui.muted; font.pixelSize: Ui.fontBody }
                        Field {
                            id: retCustom
                            Layout.preferredWidth: 80
                            horizontalAlignment: TextInput.AlignRight
                            placeholderText: qsTr("days")
                            validator: IntValidator { bottom: 1; top: 365 }
                            onAccepted: retSet.clicked()
                        }
                        PrimaryButton {
                            id: retSet
                            text: qsTr("Set")
                            quiet: true
                            enabled: retCustom.acceptableInput && parseInt(retCustom.text) !== pane.retention
                            onClicked: if (enabled) pane.saveRetention(parseInt(retCustom.text))
                        }
                    }
                ]
            }
        }
        ErrorBanner { Layout.leftMargin: pane.edge; Layout.maximumWidth: pane.column; Layout.topMargin: 12; text: pane.err || pane.readErr; onDismissed: pane.err = pane.readErr = "" }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: pane.edge
            Layout.maximumWidth: pane.column
            Layout.topMargin: 14
            Layout.bottomMargin: 6
            spacing: 8
            Field {
                id: find
                objectName: "archiveFind"
                Layout.fillWidth: true
                leftPadding: 32
                placeholderText: qsTr("Search titles and roles")
                Accessible.name: placeholderText
                Icon { x: 11; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 14; color: Ui.muted }
            }
            Select {
                objectName: "archiveProject"
                Layout.preferredWidth: 160
                Accessible.name: qsTr("Project")
                model: [qsTr("All projects")].concat(pane.ownProjects.map(p => p.name))
                currentIndex: pane.ownProjects.findIndex(p => p.id === pane.project) + 1
                onActivated: (i) => pane.project = i > 0 ? pane.ownProjects[i - 1].id : ""
            }
            Select {
                objectName: "archiveAge"
                Layout.preferredWidth: 170
                enabled: pane.words === ""
                Accessible.name: qsTr("How old")
                model: [qsTr("Any age"), qsTr("Older than 7 days"), qsTr("Older than 30 days"), qsTr("Older than 90 days")]
                currentIndex: pane.ages.indexOf(pane.days)
                onActivated: (i) => pane.days = pane.ages[i]
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: list
                objectName: "archiveList"
                anchors.fill: parent
                anchors.leftMargin: pane.edge - 10 // (a row's own inset: its content lines up with the card)
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 6 }
                model: KeyedModel { key: "key"; rows: pane.rows }
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool head: modelData.type === "head"
                    readonly property bool runs: modelData.type === "runs"
                    readonly property bool on: !head && modelData.ids.every(id => pane.picked[id])
                    readonly property bool some: !head && !on && modelData.ids.some(id => pane.picked[id])
                    readonly property var mine: head ? [] : pane.chats.filter(c => modelData.ids.includes(c.id))
                    objectName: head ? "archiveHead" : "archiveRow"
                    width: pane.column + 20
                    height: head ? (index > 0 ? 44 : 36) : 54
                    function toggle() { pane.pick(modelData.ids, !on) }
                    function look() {
                        if (runs) { const o = Object.assign({}, pane.open); o[modelData.id] = !o[modelData.id]; pane.open = o }
                        else { backend.selectThread(modelData.id); pane.opened() }
                    }
                    activeFocusOnTab: !head
                    Keys.onSpacePressed: if (!head) toggle()
                    Keys.onReturnPressed: if (!head) look()
                    Keys.onEnterPressed: if (!head) look()
                    Accessible.role: head ? Accessible.Heading : Accessible.ListItem
                    Accessible.name: head ? modelData.title + " " + modelData.count : [modelData.title, modelData.warning, modelData.line, modelData.age].filter(s => s).join(", ")
                    Accessible.onPressAction: if (!head) look()
                    onActiveFocusChanged: if (activeFocus) list.positionViewAtIndex(index, ListView.Contain)

                    RowLayout {
                        visible: row.head
                        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        height: 34
                        spacing: 8
                        Text { textFormat: Text.PlainText; text: row.head ? row.modelData.title : ""; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                        Text { textFormat: Text.PlainText; text: row.head ? row.modelData.count : ""; color: Ui.muted; font.pixelSize: Ui.fontBody; Layout.fillWidth: true }
                        PrimaryButton {
                            objectName: "archiveSelectAll"
                            visible: row.head && row.modelData.section === "clear"
                            quiet: true; flat: true
                            implicitHeight: 28
                            text: pane.allPicked ? qsTr("Clear selection") : qsTr("Select all")
                            onClicked: pane.pick(pane.clear.map(c => c.id), !pane.allPicked)
                        }
                    }

                    Rectangle {
                        visible: !row.head
                        anchors.fill: parent
                        anchors.bottomMargin: 2
                        radius: Ui.rowCorner
                        color: row.on ? Ui.fillHot : hover.hovered ? Ui.lit : "transparent"
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                        FocusRing { target: row; inset: true; corner: parent.radius }
                    }
                    HoverHandler { id: hover; enabled: !row.head; cursorShape: Qt.PointingHandCursor }
                    TapHandler { enabled: !row.head; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: row.look() }
                    RowLayout {
                        visible: !row.head
                        anchors.fill: parent
                        anchors.leftMargin: row.modelData.inner ? 42 : 10
                        anchors.rightMargin: 8
                        anchors.bottomMargin: 2
                        spacing: 12
                        Item {
                            implicitWidth: 24; implicitHeight: 40
                            Accessible.role: Accessible.CheckBox
                            Accessible.name: row.head ? "" : qsTr("Select %1").arg(row.modelData.title)
                            Accessible.checked: row.on
                            Accessible.onPressAction: row.toggle()
                            Rectangle {
                                anchors.centerIn: parent
                                width: 18; height: 18
                                radius: Ui.thumbCorner
                                color: row.on || row.some ? Ui.accent : "transparent"
                                border.width: row.on || row.some ? 0 : 1.5
                                border.color: boxHover.hovered ? Ui.accent : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.8)
                                Behavior on color { ColorAnimation { duration: Ui.fast } }
                                CheckMark { anchors.centerIn: parent; shown: row.on; tint: Ui.accentText }
                                Rectangle { anchors.centerIn: parent; visible: row.some; width: 8; height: 2; radius: height / 2; color: Ui.accentText }
                            }
                            HoverHandler { id: boxHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { objectName: "archiveBox"; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: row.toggle() }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Text {
                                    Layout.fillWidth: !row.runs
                                    textFormat: Text.PlainText
                                    text: row.head ? "" : row.modelData.title
                                    color: Ui.strong
                                    font.pixelSize: Ui.fontBody
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                }
                                Icon {
                                    visible: row.runs
                                    name: "chevron-right"
                                    size: 14
                                    color: Ui.mutedOn(row.on)
                                    rotation: row.runs && pane.open[row.modelData.id] ? 90 : 0
                                    Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                                }
                                Item { visible: row.runs; Layout.fillWidth: true }
                            }
                            Item {
                                Layout.fillWidth: true
                                implicitHeight: more.implicitHeight
                                Text {
                                    id: warn
                                    objectName: "archiveWarning"
                                    width: Math.min(Math.ceil(implicitWidth), parent.width)
                                    textFormat: Text.PlainText
                                    text: row.head ? "" : row.modelData.warning
                                    color: row.modelData.bad ? Ui.bad : Ui.mutedOn(row.on)
                                    font.pixelSize: Ui.fontSmall
                                    elide: Text.ElideRight
                                }
                                Text {
                                    id: more
                                    x: warn.width
                                    width: parent.width - x
                                    textFormat: Text.PlainText
                                    text: row.head ? "" : (row.modelData.warning !== "" ? " · " : "") + row.modelData.line
                                    color: Ui.mutedOn(row.on)
                                    font.pixelSize: Ui.fontSmall
                                    elide: Text.ElideRight
                                }
                            }
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: row.head ? "" : row.modelData.age
                            color: Ui.mutedOn(row.on)
                            font.pixelSize: Ui.fontSmall
                        }
                        RowMenu {
                            objectName: "archiveMenu"
                            visible: !row.head
                            opacity: hover.hovered || menuOpen || row.activeFocus || activeFocus ? 1 : 0
                            items: [{ key: "open", icon: "message-square", label: qsTr("Open to read"), off: row.runs },
                                    { key: "restore", icon: "archive-restore", label: qsTr("Restore"), off: row.modelData.fixed === true },
                                    { key: "delete", icon: "trash-2", label: row.runs ? qsTr("Delete these runs…") : qsTr("Delete…") }].filter(i => !i.off)
                            onPicked: (k) => k === "open" ? row.look() : k === "restore" ? pane.restore(row.mine) : pane.ask(row.mine)
                        }
                    }
                }
            }
            ColumnLayout { // nothing to list
                anchors.verticalCenter: parent.verticalCenter
                x: pane.edge + (pane.column - width) / 2
                width: pane.column - 40
                visible: pane.got && pane.rows.length === 0
                EmptyState {
                    icon: "archive"
                    readonly property int newer: pane.inScope.length
                    title: pane.words !== "" ? qsTr("Nothing matches") : newer > 0 ? qsTr("Nothing older than %1 days").arg(pane.days) : qsTr("No archived chats")
                    text: pane.words !== "" ? qsTr("No archived chat has these words in its title or role.")
                        : newer > 0 ? (newer === 1 ? qsTr("1 archived chat is newer.") : qsTr("%1 archived chats are newer.").arg(newer))
                        : qsTr("Agents are archived when their work is done. Archive one yourself from the sidebar.")
                    actionText: pane.words === "" && newer > 0 ? qsTr("Show every age") : ""
                    onAction: pane.days = 0
                }
            }
            Spinner { anchors.centerIn: parent; visible: !pane.loaded; running: visible; size: 20 }
        }

        ColumnLayout { // what goes
            objectName: "archiveBar"
            visible: pane.pickedChats.length > 0
            Layout.fillWidth: true
            spacing: 0
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: pane.edge
                Layout.maximumWidth: pane.column
                Layout.topMargin: 12
                Layout.bottomMargin: 12
                spacing: 10
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        objectName: "archivePicked"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: pane.goes(pane.pickedChats, qsTr("1 chat selected"), qsTr("%1 chats selected"))
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: pane.pickedHeld.length === 0 ? qsTr("Their transcripts and branches go for good. Merged work and pull requests stay.")
                            : pane.pickedChats.length === 1 && !pane.pickedChats[0].agents ? qsTr("It may hold work that's nowhere else.") : pane.pickedHeld.length === 1 ? qsTr("1 of them may hold work that's nowhere else.") : qsTr("%1 of them may hold work that's nowhere else.").arg(pane.pickedHeld.length)
                        color: pane.pickedHeld.length === 0 ? Ui.muted : Ui.bad
                        font.pixelSize: Ui.fontSmall
                    }
                }
                PrimaryButton { objectName: "archiveRestore"; quiet: true; text: qsTr("Restore"); onClicked: pane.restore(pane.pickedChats) }
                PrimaryButton {
                    objectName: "archiveDelete"
                    quiet: true
                    tone: Ui.bad
                    text: pane.pickedChats.length === 1 ? qsTr("Delete 1 chat") : qsTr("Delete %1 chats").arg(pane.pickedChats.length)
                    onClicked: pane.ask(pane.pickedChats)
                }
            }
        }
    }

    ModalFrame { // asks once more, with everything that goes
        id: confirm
        objectName: "archiveConfirm"
        size: "small"
        property var going: []
        readonly property var held: going.filter(pane.mayHold)
        readonly property int checking: going.filter(c => c.holds.state === "checking").length
        readonly property int artifacts: going.reduce((n, c) => n + (c.artifacts || 0), 0)
        title: going.length === 1 ? qsTr("Delete this chat for good?") : qsTr("Delete %1 chats for good?").arg(going.length)
        initialFocus: keep
        Text {
            objectName: "archiveConfirmText"
            Layout.fillWidth: true
            Layout.topMargin: 4
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: {
                const what = confirm.going.length === 1 ? qsTr("“%1”").arg(pane.named(confirm.going[0])) + (confirm.going[0].agents ? qsTr(", with %1").arg(confirm.going[0].agents === 1 ? qsTr("1 agent") : qsTr("%1 agents").arg(confirm.going[0].agents)) : "")
                                                       : pane.goes(confirm.going, qsTr("1 chat"), qsTr("%1 chats"))
                const art = confirm.artifacts === 0 ? "" : confirm.artifacts === 1 ? qsTr(" and 1 artifact") : qsTr(" and %1 artifacts").arg(confirm.artifacts)
                return qsTr("%1%2: transcripts, branches and files go too. Merged work, pull requests and project memory stay.").arg(what).arg(art)
            }
            color: Ui.text
            font.pixelSize: Ui.fontBody
        }
        Text {
            objectName: "archiveConfirmHeld"
            visible: confirm.held.length > 0
            Layout.fillWidth: true
            Layout.topMargin: 8
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: confirm.going.length === 1 ? qsTr("%1. What isn't saved or merged is lost.").arg(pane.warning(confirm.held[0] || confirm.going[0]))
                : confirm.held.length === 1 ? qsTr("1 of them may hold work that's nowhere else. It's lost.") : qsTr("%1 of them may hold work that's nowhere else. It's lost.").arg(confirm.held.length)
            color: Ui.bad
            font.pixelSize: Ui.fontBody
        }
        Text {
            objectName: "archiveConfirmChecking"
            visible: confirm.checking > 0
            Layout.fillWidth: true
            Layout.topMargin: 8
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: confirm.going.length === 1 ? qsTr("Its branch is still being checked. If it holds work, the chat stays.")
                : confirm.checking === 1 ? qsTr("1 of them is still being checked. If it holds work, it stays.") : qsTr("%1 of them are still being checked. Those that hold work stay.").arg(confirm.checking)
            color: Ui.muted
            font.pixelSize: Ui.fontBody
        }
        footer: [
            PrimaryButton { id: keep; objectName: "archiveKeep"; text: qsTr("Cancel"); quiet: true; onClicked: confirm.close() },
            PrimaryButton {
                objectName: "archiveDeleteGo"
                text: qsTr("Delete")
                tone: Ui.bad
                onClicked: { const list = confirm.going; confirm.close(); pane.remove(list) }
            }
        ]
    }
}
