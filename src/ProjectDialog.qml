import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Create or edit a project, as a panel like Settings: its sections on the left (General,
// Image, Environment, Models, Permissions, Network & tools, Machines, Automations, Danger
// zone), the open one on the right. It's one form, saved at once with Save (body()); what
// is typed in one section stays while another is open, and the sections with unsaved
// changes carry a dot. Secrets, registry logins, connected tools, Rebuild and Delete act at
// once, and say so.
Popup {
    id: dlg
    property bool editing: false
    property string err: ""
    property bool saving: false
    signal compose(string text) // start a message in the project's chat (/bootstrap)
    readonly property var p: editing ? backend.project : ({})
    property var presetHosts: ({}) // the server's network presets: "@name" → the hosts it allows (GET /presets)
    readonly property var presets: Object.keys(presetHosts).sort()

    ListModel { id: repoRows } // (rows only come and go: its count tells the bindings; a branch edited bumps repoRev)
    property int repoRev: 0
    // the urls already in the form, normalized the same way the picker normalizes the repositories
    // it offers, so a row already added shows the green check in the picker (lowercase scheme,
    // host and, for remote URLs, path; local paths keep their case)
    function normUrl(u) {
        let s = String(u || "").trim()
        if (!s) return ""
        const m = s.match(/^([a-z][a-z0-9+.-]*):\/\/([^/]+)(.*)$/i)
        if (m) s = m[1].toLowerCase() + "://" + m[2].toLowerCase()
                   + m[3].toLowerCase().replace(/\/+$/, "").replace(/\.git$/i, "")
        else s = s.replace(/\/+$/, "").replace(/\.git$/i, "")
        return s
    }
    readonly property var addedUrls: {
        var out = []
        for (var i = 0; i < repoRows.count; i++) {
            const u = normUrl(repoRows.get(i).url)
            if (u && out.indexOf(u) < 0) out.push(u)
        }
        return out
    }
    property string network: "open"
    property string permission: "auto"
    property var allow: []
    property string secretScope: "chat" // the secret being added
    property string serverAdvisor: "" // the server's default advisor model ("": none set)
    // the project's advisor as chosen: "" the server's default, "off", or a model id
    property string advisorChoice: ""
    // the project's models and effort as they were when the form opened
    property var stored: ({})
    readonly property var modelKeys: ["default_model", "default_agent_model", "fallback_model", "default_effort"].concat(agentEffort ? ["default_agent_effort"] : [], staged ? [] : ["advisor"])
    // the stage agents (a server before them has only the advisor)
    property bool staged: false
    property bool agentEffort: false // the agent model has an effort (a server before it ignores one)
    readonly property var stageRows: [
        { key: "planner", agent: true, name: qsTr("Planner"), text: qsTr("Plans a feature or fix once the agent has researched it, before it implements.") },
        { key: "advisor", agent: false, name: qsTr("Advisor"), text: qsTr("Gives a second opinion when an agent is stuck or unsure.") },
        { key: "tester", agent: true, name: qsTr("Tester"), text: qsTr("Builds, runs and exercises the finished work, and passes or fails it.") },
        { key: "reviewer", agent: true, name: qsTr("Reviewer"), text: qsTr("Code-reviews the work once the tester passes.") }
    ]
    property var stages: ({}) // as chosen: planner… → { model, effort }
    function setStage(key, model, effort) { stages = Object.assign({}, stages, { [key]: { model: model, effort: model ? effort : "" } }) }
    function effortsOf(model) { return ((model && backend.modelInfo(model).caps) || {}).efforts || [] }
    // the effort after picking a model: it stays when that model has it
    function keptEffort(id, effort) { return effortsOf(id).indexOf(effort) >= 0 ? effort : "" }
    function pickStageModel(key, id) {
        const was = stages[key]
        if (id !== was.model) setStage(key, id, keptEffort(id, was.effort))
    }
    function pickDefaultModel(id) {
        if (id !== defaultModel()) effortChoice = keptEffort(id, effortChoice)
        modelChoice = id
    }
    function pickAgentModel(id) {
        if (id !== agentChoice) agentEffortChoice = keptEffort(id, agentEffortChoice)
        agentChoice = id
    }
    // the stages that differ from the project's (a new project: those set)
    function changedStages(all) {
        const out = {}
        for (const s of stageRows)
            if (JSON.stringify(all[s.key]) !== JSON.stringify(stored.stages[s.key])) out[s.key] = all[s.key]
        return out
    }
    // the default and fallback models as chosen (ids): one the list lacks (this app's copy may be
    // behind the server's, or the model is gone) stays the choice, and is never saved over
    property string modelChoice: ""
    property string fallbackChoice: ""
    // the model agents start on ("": the model of the chat that starts them); only models that
    // can use tools run agents (not embedding models either, as the server's list for agents)
    property string agentChoice: ""
    property string agentEffortChoice: ""
    readonly property var agentModels: backend.models.filter(m => m.caps.tools !== false && !/embed/i.test(m.name))
    // the reasoning effort its chats start at ("": each model's own default)
    property string effortChoice: ""
    // (none set: the first model that can use tools)
    function defaultModel() { return modelChoice || (backend.models.find(m => m.caps.tools !== false) || { id: "" }).id }

    // ---- the sections ----
    property string section: "general"
    readonly property var sections: [
        { group: qsTr("Project") },
        { key: "general", icon: "folder-git-2", name: qsTr("General"),
          blurb: editing ? qsTr("Its name, and the repositories every chat works on.")
                         : qsTr("Everything a chat container needs. Each chat gets its own container from this project's image and its own branch in every repository.") },
        { key: "image", icon: "package", name: qsTr("Image"), blurb: qsTr("The container image every chat starts from, built by the bootstrap script.") },
        { key: "environment", icon: "terminal", name: qsTr("Environment"), blurb: qsTr("What each chat's container starts with: a start hook, variables and secrets.") },
        { group: qsTr("Agents") },
        { key: "models", icon: "bot", name: qsTr("Models"), blurb: qsTr("The model its chats and agents use, and what happens when its provider is busy.") },
        { key: "permissions", icon: "shield-check", name: qsTr("Permissions"), blurb: qsTr("What agents may do without asking you first.") },
        { key: "network", icon: "globe", name: qsTr("Network & tools"), blurb: qsTr("What chat containers can reach, and the outside tools its agents may use.") },
        { group: qsTr("Running") },
        { key: "machines", icon: "cpu", name: qsTr("Machines"), blurb: qsTr("Which machines run its chats.") },
        { key: "automations", icon: "calendar-clock", name: qsTr("Automations"), visible: editing, blurb: qsTr("Recurring work for this project, on a timetable.") },
        { key: "resources", icon: "container", name: qsTr("Docker & devices"), visible: editing && backend.resourcesSupported, blurb: qsTr("What agents may run beside their chat, and what runs now.") },
        { group: "", visible: editing },
        { key: "danger", icon: "trash-2", name: qsTr("Danger zone"), danger: true, visible: editing, blurb: qsTr("What can't be undone.") }
    ]
    readonly property var current: sections.find(s => s.key === section) || sections[1]

    property var resyncs: ({}) // project id + "/" + repository → { busy, ok, message, problems }: Resync's answers since the app started
    function resync(name) {
        const pid = backend.projectId, key = pid + "/" + name
        if ((resyncs[key] || {}).busy) return
        const put = r => dlg.resyncs = Object.assign({}, dlg.resyncs, { [key]: r })
        put({ busy: true })
        backend.request("POST", "/projects/" + pid + "/repos/" + encodeURIComponent(name) + "/resync", {}, (e, r) => {
            const cap = s => s.charAt(0).toUpperCase() + s.slice(1)
            put({ ok: !e, message: cap(e || (r && r.message) || ""), problems: ((!e && r && r.problems) || []).map(cap).join("\n") })
            if (backend.projectId === pid) backend.reloadProject()
        })
    }

    function openFor(edit) {
        editing = edit
        err = ""
        section = "general"
        repoRows.clear()
        const src = edit ? backend.project : {}
        name.text = src.name || ""
        for (const r of (src.repos || [])) repoRows.append({ rname: r.name, url: r.url || "", conn: r.conn || "", branch: r.branch || "" })
        bootstrap.text = src.bootstrap || ""
        hook.text = src.start_hook || ""
        env.text = Object.entries(src.env || {}).map(([k, v]) => k + "=" + v).join("\n")
        network = src.network || "open"
        permission = src.permission || "auto"
        allow = (src.allow || []).slice()
        allowField.text = allow.filter(a => !a.startsWith("@")).join(", ")
        backend.request("GET", "/presets", null, (e, r) => { if (!e && r) dlg.presetHosts = r })
        labelsField.text = (src.machine_labels || []).join(", ")
        backend.reloadModels(true)
        staged = backend.stagesSupported
        agentEffort = backend.agentEffortSupported
        stored = modelKeys.reduce((o, k) => { o[k] = src[k] || ""; return o }, {})
        modelChoice = src.default_model || ""
        fallbackChoice = src.fallback_model || ""
        agentChoice = src.default_agent_model || ""
        agentEffortChoice = src.default_agent_effort || ""
        effortChoice = src.default_effort || ""
        const st = src.stages || {}
        stored.stages = stageRows.reduce((o, s) => { const v = st[s.key] || {}; o[s.key] = { model: v.model || "", effort: v.effort || "" }; return o }, {})
        stages = stored.stages
        // an older server's advisor: the server's default, off, or a model of its own
        advisorChoice = src.advisor || ""
        if (!staged) backend.request("GET", "/settings/advisor", null, (e, r) => dlg.serverAdvisor = e || !r ? "" : (r.model || ""))
        secName.text = ""
        secValue.text = ""
        secretScope = "chat"
        registryLogins.reset()
        logOpen = src.build_status === "failed" || src.build_status === "building"
        base = draft() // (what Save would send now: the changes are measured from it)
        generalPage.scrollToTop()
        open()
    }

    // opened before the server said its level: read again, unless something was typed meanwhile
    Connections {
        target: backend
        function onServerChanged() {
            const more = (backend.stagesSupported && !dlg.staged) || (backend.agentEffortSupported && !dlg.agentEffort)
            if (!dlg.visible || !more || secName.text !== "" || secValue.text !== "") return
            if (JSON.stringify(dlg.draft()) !== JSON.stringify(dlg.base)) return
            const at = dlg.section
            dlg.openFor(dlg.editing)
            dlg.section = at
        }
    }

    function wanted() { return labelsField.text.split(",").map(s => s.trim().toLowerCase()).filter(s => s) }

    function body() {
        const v = vars()
        if (v.bad !== "") throw qsTr("Variables must be KEY=VALUE: %1").arg(v.bad)
        return bodyWith(v.map)
    }
    // what Save would send, for comparing: malformed variables give their text instead of failing
    function draft() { const v = vars(); return bodyWith(v.bad !== "" ? env.text : v.map) }
    // the variables: NAME -> value, and the first line that isn't NAME=value ("" when none)
    function vars() {
        const map = {}
        for (const line of env.text.split("\n")) {
            const s = line.trim()
            if (!s || s.startsWith("#")) continue
            const i = s.indexOf("=")
            if (i <= 0) return { map: map, bad: s }
            map[s.slice(0, i).trim()] = s.slice(i + 1)
        }
        return { map: map, bad: "" }
    }
    function bodyWith(envVars) {
        const repos = []
        for (let i = 0; i < repoRows.count; i++) {
            const r = repoRows.get(i)
            if (r.rname.trim() || r.url.trim())
                repos.push({ name: r.rname.trim() || r.url.trim().split("/").pop().replace(/\.git$/, ""), url: r.url.trim(), conn: r.conn,
                             branch: (r.branch || "").trim() }) // (sent back as read: the server clears a branch left out)
        }
        const custom = allowField.text.split(/[,\s]+/).map(s => s.trim()).filter(s => s)
        const out = {
            name: name.text.trim(), repos: repos, bootstrap: bootstrap.text, start_hook: hook.text, env: envVars,
            network: network, allow: allow.filter(a => a.startsWith("@")).concat(custom), permission: permission,
            machine_labels: wanted(),
            fallback_model: fallbackChoice,
            default_agent_model: agentChoice,
            default_effort: effortChoice,
            default_model: editing ? modelChoice : defaultModel() // (none set: the one shown is only what chats fall back to)
        }
        if (agentEffort) out.default_agent_effort = agentEffortChoice
        if (staged) out.stages = stages
        else out.advisor = advisorChoice
        return out
    }

    function save() {
        if (saving) return // (Enter held in the name, or pressed again before the answer)
        let b
        try { b = body() } catch (e) { err = e; section = "environment"; return }
        // (only what differs from the project's: the server refuses a model that's gone, and what
        //  another device set meanwhile stays)
        if (editing) for (const k of modelKeys) if (b[k] === stored[k]) delete b[k]
        if (staged) {
            b.stages = changedStages(b.stages)
            if (Object.keys(b.stages).length === 0) delete b.stages
        }
        saving = true
        const path = editing ? "/projects/" + backend.projectId : "/projects"
        const done = (e, r) => {
            saving = false
            if (e) { err = e; return }
            backend.refresh()
            if (!editing && r && r.id) backend.selectProject(r.id)
            close()
        }
        // (a change to an existing project is owner+confirm: the confirmation dialog answers for it)
        if (editing) backend.requestConfirmed("PATCH", path, b, qsTr("Change this project"), done)
        else backend.request("POST", path, b, done)
    }

    // ---- unsaved changes: what Save would send, against what it would have sent on opening ----
    property var base: null
    readonly property var now: visible && repoRev >= 0 ? draft() : null
    function differs(keys) {
        if (!base || !now) return false
        return keys.some(k => JSON.stringify(now[k]) !== JSON.stringify(base[k]))
    }
    readonly property var marks: !editing ? ({}) : ({
        general: differs(["name", "repos"]),
        image: differs(["bootstrap"]),
        environment: differs(["start_hook", "env"]),
        models: differs(["default_model", "default_agent_model", "default_effort", "default_agent_effort", "fallback_model", "advisor", "stages"]),
        permissions: differs(["permission"]),
        network: differs(["network", "allow"]),
        machines: differs(["machine_labels"])
    })
    readonly property bool dirty: Object.keys(marks).some(k => marks[k])
    // the first variables line that isn't NAME=value ("" when they all are)
    readonly property string envProblem: vars().bad

    // ---- the build, and automations ----
    readonly property string build: p.build_status || "none"
    // where the image is (being) built: a pool machine's name, or the server itself; a server
    // from before machines built images says nothing (switchboard-core:
    // docs/site/reference/client-contract.md, "Project image")
    readonly property string buildWhere: p.build_machine === "local" ? qsTr("the server") : (p.build_machine_name || "")
    readonly property bool noMachine: build === "none" && p.build_reason === "no_machine"
    // how long a build took, in words: "45 s", "2 min", "1 h 5 min"
    function took(seconds) {
        if (seconds < 60) return qsTr("%1 s").arg(Math.round(seconds))
        const min = Math.round(seconds / 60)
        if (min < 60) return qsTr("%1 min").arg(min)
        const h = Math.floor(min / 60), m = min % 60
        return m === 0 ? qsTr("%1 h").arg(h) : qsTr("%1 h %2 min").arg(h).arg(m)
    }
    property bool logOpen: false
    onBuildChanged: if (build === "failed" || build === "building") logOpen = true // (a build to follow)
    readonly property var mine: backend.automations.filter(a => a.project_id === backend.projectId)
    readonly property var mineOn: mine.filter(a => a.enabled)
    readonly property real nextRun: mineOn.reduce((m, a) => a.next && a.next.length && (m === 0 || a.next[0] < m) ? a.next[0] : m, 0)

    anchors.centerIn: Overlay.overlay
    width: Math.min(980, (parent ? parent.width : 1000) - 80)
    height: Math.min(740, (parent ? parent.height : 800) - 80)
    readonly property bool compact: width < 912 // narrow: the list shows only its icons (a model and its effort need the room)
    modal: true
    focus: true // (Esc reaches it at once)
    padding: 0
    closePolicy: Popup.CloseOnEscape
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.5) }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 10); border.color: Ui.line }
    onOpened: if (!editing) name.forceActiveFocus()
    onClosed: { secValue.text = ""; registryLogins.reset() } // (a typed secret or login doesn't stay behind)
    Shortcut { sequence: "Ctrl+S"; enabled: dlg.opened && name.text.trim() !== "" && !dlg.saving; onActivated: dlg.save() }

    // One of a few choices, as a card: an icon, a name and what it means; the picked one is lit.
    component Choice: Rectangle {
        id: ch
        property string icon: ""
        property string title: ""
        property string text: ""
        property bool on: false
        property color tint: Ui.accent
        signal picked()
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 1
        implicitHeight: chCol.implicitHeight + 28
        radius: Math.max(Ui.radius, 10)
        color: on ? Qt.rgba(tint.r, tint.g, tint.b, 0.09) : chHover.hovered ? Qt.tint(Ui.surface, Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.45)) : Ui.surface
        border.color: on ? Qt.rgba(tint.r, tint.g, tint.b, 0.6) : chHover.hovered ? Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.95) : Ui.line
        Behavior on color { ColorAnimation { duration: Ui.normal } }
        Behavior on border.color { ColorAnimation { duration: Ui.normal } }
        ColumnLayout {
            id: chCol
            x: 14; y: 14
            width: parent.width - 28
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                Layout.bottomMargin: 4
                IconTile { icon: ch.icon; size: 30; tint: ch.on ? ch.tint : Ui.muted }
                Item { Layout.fillWidth: true }
                Rectangle { // the radio
                    Layout.alignment: Qt.AlignTop
                    implicitWidth: 18; implicitHeight: 18; radius: 9
                    color: "transparent"
                    border.width: 1.5
                    border.color: ch.on ? ch.tint : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.7)
                    Behavior on border.color { ColorAnimation { duration: Ui.normal } }
                    Rectangle {
                        anchors.centerIn: parent
                        width: 8; height: 8; radius: 4
                        color: ch.tint
                        scale: ch.on ? 1 : 0
                        Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
                    }
                }
            }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: ch.title; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; elide: Text.ElideRight }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: ch.text; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap; lineHeight: 1.1 }
        }
        HoverHandler { id: chHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: if (!ch.on) ch.picked() }
    }

    // A model and its effort: the picked model's own levels, off when it has none.
    component ModelEffortRow: SettingRow {
        id: me
        property string key: "" // names its controls
        property alias models: meModel.models
        property alias choices: meModel.choices
        property string model: ""
        property string effort: ""
        property bool effortShown: true
        signal modelPicked(string id)
        signal effortPicked(string level)
        controlWidth: 420
        ModelSelect {
            id: meModel
            objectName: me.key + "Model"
            Layout.fillWidth: true
            readonly property int alone: me.effortShown ? 0 : 144 // (the effort's place too)
            Layout.preferredWidth: 268 + alone
            Layout.minimumWidth: 268 + alone // (its longest choice in full)
            value: me.model
            onPicked: (id) => me.modelPicked(id)
        }
        Select {
            objectName: me.key + "Effort"
            visible: me.effortShown
            implicitWidth: 136 // (hidden, no layout sizes it: its text would size it in a loop)
            readonly property var levels: (backend.models, dlg.effortsOf(me.model))
            // (a stored level the model doesn't list still shows, and can be cleared)
            readonly property var keys: [""].concat(levels, me.effort && levels.indexOf(me.effort) < 0 ? [me.effort] : [])
            enabled: keys.length > 1
            Accessible.name: qsTr("%1 effort").arg(me.title)
            meterKeys: keys
            model: keys.map(l => l ? Ui.effortName(l) : qsTr("Default"))
            currentIndex: keys.indexOf(me.effort)
            onActivated: (i) => me.effortPicked(keys[i])
        }
    }

    contentItem: RowLayout {
        spacing: 0

        // ===== the sections =====
        PanelNav {
            objectName: "projectSections"
            Layout.fillHeight: true
            Layout.preferredWidth: implicitWidth
            Behavior on Layout.preferredWidth { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
            sections: dlg.sections
            current: dlg.section
            compact: dlg.compact
            marks: dlg.marks
            onPicked: (k) => dlg.section = k
            RowLayout { // the project
                Layout.fillWidth: true
                spacing: 10
                IconTile {
                    Layout.alignment: dlg.compact ? Qt.AlignHCenter : Qt.AlignVCenter
                    Layout.fillWidth: false
                    icon: dlg.editing ? "folder-git-2" : "plus"
                    size: 32
                }
                ColumnLayout {
                    visible: !dlg.compact
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText // (the user's words)
                        text: name.text.trim() || (dlg.editing ? (dlg.p.name || "") : qsTr("New project"))
                        color: Ui.strong
                        font.pixelSize: Ui.fontLarge
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    Text {
                        visible: dlg.editing || name.text.trim() !== ""
                        textFormat: Text.PlainText
                        text: dlg.editing ? qsTr("Project settings") : qsTr("New project")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                }
            }
        }

        // ===== the open section =====
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            RowLayout { // its name, what it's for, and the way out
                Layout.fillWidth: true
                Layout.leftMargin: 32
                Layout.rightMargin: 14
                Layout.topMargin: 16
                Layout.bottomMargin: 14
                spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 8
                    spacing: 4
                    Text {
                        textFormat: Text.PlainText
                        text: dlg.current.name
                        color: dlg.current.danger ? Ui.bad : Ui.strong
                        font.pixelSize: Ui.fontTitle
                        font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: dlg.current.blurb
                        color: Ui.muted
                        font.pixelSize: Ui.fontBody
                        wrapMode: Text.Wrap
                    }
                }
                CloseButton {
                    objectName: "projectDialogClose"
                    Layout.alignment: Qt.AlignTop
                    onClicked: dlg.close()
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                // ---------- General ----------
                PanelPage {
                    id: generalPage
                    current: dlg.section === "general"

                    SettingsCard {
                        padding: 0
                        spacing: 0
                        SettingRow {
                            title: qsTr("Name")
                            description: qsTr("How it shows in the sidebar.")
                            controlWidth: 300
                            Field {
                                id: name
                                Layout.fillWidth: true
                                Layout.preferredWidth: 300
                                Layout.minimumWidth: 292 // (the column, less the slot's spacing)
                                placeholderText: qsTr("Project name")
                                onAccepted: if (!dlg.editing && text.trim() !== "") dlg.save()
                            }
                        }
                    }

                    SettingsSection {
                        title: qsTr("Repositories")
                        description: qsTr("Each chat gets its own copy under /work/<name>, on its own branch.")
                        hint: qsTr("Leave the list empty for a fresh repository. A repository comes from a connected GitHub or GitLab account, or any git URL the server's repository policy allows (Settings → Connections → Repositories). Each works on its default branch unless you name another, develop say: agents start from it, their pull requests go into it, and a chat's changes are compared with it. Removing one here takes effect when you save.")
                        actions: PrimaryButton {
                            visible: repoRows.count > 0
                            text: qsTr("Add repository")
                            icon: "plus"
                            quiet: true
                            implicitHeight: 30
                            onClicked: repoPicker.open()
                        }

                        SettingsCard {
                            visible: repoRows.count === 0
                            EmptyState {
                                Layout.topMargin: 8
                                Layout.bottomMargin: 8
                                icon: "folder-git-2"
                                title: qsTr("No repositories")
                                text: qsTr("Chats start with a fresh, empty repository. Add one from GitHub, GitLab or any git URL.")
                                actionText: qsTr("Add repository")
                                actionIcon: "plus"
                                onAction: repoPicker.open()
                            }
                        }
                        SettingsCard {
                            visible: repoRows.count > 0
                            padding: 0
                            spacing: 0
                            Repeater {
                                model: repoRows
                                delegate: SettingsListRow {
                                    id: repo
                                    required property int index
                                    required property string rname
                                    required property string url
                                    required property string conn
                                    required property string branch
                                    readonly property var connection: backend.connections.find(c => c.id === conn)
                                    readonly property string kind: !connection ? "" : connection.kind
                                    // the server's repository policy refuses it (saved before the policy, or since)
                                    readonly property string problem: dlg.editing ? ((dlg.p.repo_problems || {})[rname] || "") : ""
                                    // the server's shared copy of it (nothing to resync before it's saved, or on a server without Resync)
                                    readonly property bool saved: dlg.editing && !!dlg.p.repo_mirrors && (dlg.p.repos || []).some(r => r.name === rname)
                                    readonly property var mirror: saved ? (dlg.p.repo_mirrors[rname] || {}) : ({})
                                    readonly property bool mirrorBad: mirror.state === "missing" || mirror.state === "damaged"
                                    readonly property var resynced: saved ? (dlg.resyncs[backend.projectId + "/" + rname] || {}) : ({})
                                    divider: index > 0
                                    title: rname
                                    subtitle: url
                                    mono: true
                                    leadingWidth: 34
                                    leading: IconTile {
                                        icon: repo.connection ? "folder-git-2" : "git-branch"
                                        tint: repo.problem !== "" ? Ui.warn : repo.kind === "gitlab" ? "#fc6d26" : repo.kind === "github" ? Ui.strong : Ui.muted
                                        status: repo.problem !== "" ? Ui.warn : "transparent"
                                    }
                                    badges: [Chip {
                                        objectName: "repoProblem"
                                        visible: repo.problem !== ""
                                        icon: "triangle-alert"
                                        text: qsTr("Not allowed")
                                        tint: Ui.warn
                                        tip: repo.problem
                                    }, Chip {
                                        objectName: "repoMirror"
                                        width: Math.ceil(implicitWidth) // (the chip's clip would cut its right border)
                                        visible: repo.mirrorBad
                                        icon: "triangle-alert"
                                        text: repo.mirror.state === "missing" ? qsTr("Server copy missing") : qsTr("Server copy damaged")
                                        tint: Ui.warn
                                        tip: (m => m.charAt(0).toUpperCase() + m.slice(1))(repo.mirror.message || "")
                                    }, Chip {
                                        text: repo.connection ? Ui.connLabel(repo.connection) : qsTr("Git URL")
                                        tip: !repo.connection ? qsTr("Repository by URL") : repo.kind === "github" ? qsTr("From GitHub") : repo.kind === "gitlab" ? qsTr("From GitLab") : qsTr("From a connection")
                                    }]
                                    actionsWidth: 62
                                    actions: [IconButton {
                                        objectName: "repoResync"
                                        visible: repo.saved
                                        enabled: !repo.resynced.busy
                                        opacity: enabled ? 1 : 0.4
                                        icon: "refresh-cw"
                                        tip: qsTr("Resync: check the server's shared copy and repair it")
                                        onClicked: dlg.resync(repo.rname)
                                    }, IconButton {
                                        icon: "trash-2"
                                        hoverTint: Ui.bad
                                        tip: qsTr("Remove")
                                        onClicked: repoRows.remove(repo.index)
                                    }]
                                    RowLayout { // the branch the project works on in it ("": the default branch)
                                        Layout.fillWidth: true
                                        Layout.leftMargin: 48
                                        spacing: 8
                                        Icon { name: "git-branch"; size: 13; color: Ui.muted }
                                        Field {
                                            objectName: "repoBranch"
                                            Layout.preferredWidth: 220
                                            implicitHeight: 28
                                            leftPadding: 8
                                            rightPadding: 8
                                            font.family: Ui.mono
                                            font.pixelSize: Ui.fontSmall + 1
                                            placeholderText: qsTr("Default branch")
                                            text: repo.branch
                                            Accessible.name: qsTr("Branch of %1").arg(repo.rname)
                                            onTextEdited: { repoRows.setProperty(repo.index, "branch", text); dlg.repoRev++ }
                                        }
                                        Text {
                                            textFormat: Text.PlainText
                                            Layout.fillWidth: true
                                            text: repo.branch.trim() === "" ? qsTr("The default branch") : qsTr("Agents start from it; pull requests go into it")
                                            color: Ui.muted
                                            font.pixelSize: Ui.fontSmall
                                            elide: Text.ElideRight
                                        }
                                    }
                                    RowLayout { // Resync's answer, as the server gave it
                                        visible: repo.resynced.busy === true || repo.resynced.ok !== undefined
                                        Layout.fillWidth: true
                                        Layout.leftMargin: 48
                                        spacing: 8
                                        Item {
                                            Layout.preferredWidth: 13
                                            Layout.preferredHeight: 16
                                            Layout.alignment: Qt.AlignTop
                                            Spinner { anchors.centerIn: parent; visible: running; running: repo.resynced.busy === true; size: 13; tint: Ui.accent }
                                            Icon {
                                                anchors.centerIn: parent
                                                visible: !repo.resynced.busy
                                                name: repo.resynced.ok && !repo.resynced.problems ? "circle-check" : "triangle-alert"
                                                size: 13
                                                color: !repo.resynced.ok ? Ui.bad : repo.resynced.problems ? Ui.warn : Ui.ok
                                            }
                                        }
                                        Text {
                                            objectName: "repoResyncResult"
                                            textFormat: Text.PlainText
                                            Layout.fillWidth: true
                                            text: repo.resynced.busy ? qsTr("Resyncing. A large repository takes a few minutes.")
                                                : !repo.resynced.ok ? qsTr("Resync failed: %1").arg(repo.resynced.message || "")
                                                : (repo.resynced.message ? qsTr("Resynced: %1").arg(repo.resynced.message) : qsTr("Resynced: The server's copy is complete"))
                                                  + (repo.resynced.problems ? "\n" + repo.resynced.problems : "")
                                            color: repo.resynced.ok === false ? Ui.bad : Ui.muted
                                            font.pixelSize: Ui.fontSmall
                                            wrapMode: Text.Wrap
                                        }
                                    }
                                }
                            }
                        }
                    }
                    RepoPicker {
                        id: repoPicker
                        objectName: "repoPicker"
                        addedUrls: dlg.addedUrls
                        onPicked: (name, url, conn) => {
                            const u = (url || "").trim()
                            if (!u) return
                            const nu = normUrl(u)
                            const already = () => {
                                if (!nu || repoRows.count === 0) return -1
                                for (let k = 0; k < repoRows.count; k++)
                                    if (normUrl(repoRows.get(k).url) === nu) return k
                                return -1
                            }
                            let n = name, i = 2
                            const taken = () => { for (let k = 0; k < repoRows.count; k++) if (repoRows.get(k).rname === n) return true; return false }
                            const dup = already()
                            if (conn === "") {
                                // the plain-URL form: adding only (no toggle); a URL already in
                                // the form is left alone
                                if (dup >= 0) return
                            } else {
                                // a row of a connection: a toggle (the same repository, by URL,
                                // removes it); otherwise it is added
                                if (dup >= 0) { repoRows.remove(dup); return }
                            }
                            while (taken()) n = name + "-" + i++
                            repoRows.append({ rname: n, url: u, conn: conn, branch: "" })
                        }
                    }
                }

                // ---------- Image ----------
                PanelPage {
                    current: dlg.section === "image"

                    SettingsSection { // how the image stands (an existing project)
                        visible: dlg.editing
                        title: qsTr("Build")
                        description: qsTr("Every chat reuses the image until the script changes.")
                        hint: qsTr("Images are built on the machines that run the chats. Saving a new script builds it on one of them to check it, and the others that ran the project build it ahead; running chats keep their container. Rebuild builds it again everywhere, with the saved script.")

                        SettingsCard {
                            readonly property var look: ({
                                ready: { tint: Ui.ok, icon: "package", word: qsTr("Image ready") },
                                building: { tint: Ui.accent, icon: "package", word: dlg.buildWhere ? qsTr("Building on %1…").arg(dlg.buildWhere) : qsTr("Building…") },
                                failed: { tint: Ui.bad, icon: "circle-x", word: qsTr("Last build failed") },
                                none: dlg.noMachine ? { tint: Ui.warn, icon: "unplug", word: qsTr("Not built yet: no machine is online") }
                                                    : { tint: Ui.muted, icon: "package", word: qsTr("Not built yet") }
                            })[dlg.build] || { tint: Ui.muted, icon: "package", word: "" }
                            // "Built on GMKtec M3 · 2 min" (the build's own time; "" when the server
                            // doesn't say where it was built)
                            readonly property string builtOn: dlg.buildWhere === "" ? ""
                                : (dlg.p.build_seconds || 0) > 0 ? qsTr("Built on %1 · %2").arg(dlg.buildWhere).arg(dlg.took(dlg.p.build_seconds))
                                : qsTr("Built on %1").arg(dlg.buildWhere)
                            id: buildCard
                            padding: 0
                            spacing: 0
                            tone: dlg.build === "failed" ? Ui.bad : "transparent"
                            SettingsListRow {
                                title: buildCard.look.word
                                subtitle: dlg.build === "ready" ? (buildCard.builtOn || dlg.p.image || "")
                                        : dlg.build === "failed" ? (dlg.buildWhere ? qsTr("On %1. The log says what went wrong.").arg(dlg.buildWhere) : qsTr("The log says what went wrong."))
                                        : dlg.noMachine ? qsTr("Images are built on the machines that run the chats. It's built as soon as one is online.")
                                        : ""
                                mono: dlg.build === "ready" && buildCard.builtOn === ""
                                subtitleWraps: dlg.build !== "ready" // (a sentence: why it failed, or isn't built)
                                leadingWidth: 34
                                leading: Item {
                                    width: 34; height: 34
                                    IconTile {
                                        anchors.fill: parent
                                        icon: dlg.build === "building" ? "" : buildCard.look.icon
                                        tint: buildCard.look.tint
                                        status: dlg.build === "ready" ? Ui.ok : "transparent"
                                    }
                                    Spinner { anchors.centerIn: parent; running: dlg.build === "building"; size: 16; tint: Ui.accent }
                                }
                                badges: Chip {
                                    visible: dlg.build === "ready"
                                    text: dlg.p.image_hash || qsTr("base image")
                                    tint: Ui.muted
                                }
                                actionsWidth: 236
                                actions: [
                                    PrimaryButton {
                                        visible: backend.buildLog !== ""
                                        text: dlg.logOpen ? qsTr("Hide log") : qsTr("Show log")
                                        icon: "square-terminal"
                                        quiet: true
                                        flat: true
                                        implicitHeight: 30
                                        onClicked: dlg.logOpen = !dlg.logOpen
                                    },
                                    PrimaryButton {
                                        text: qsTr("Rebuild")
                                        icon: "refresh-cw"
                                        quiet: true
                                        implicitHeight: 30
                                        onClicked: backend.requestConfirmed("POST", "/projects/" + backend.projectId + "/build?force=1", null, qsTr("Rebuild this project's image"), () => {})
                                    }
                                ]
                                Rectangle { // the build log, following the build
                                    visible: dlg.logOpen && backend.buildLog !== ""
                                    Layout.fillWidth: true
                                    implicitHeight: 240
                                    radius: Math.max(Ui.smallRadius, 6)
                                    color: Ui.sidebar
                                    border.color: Ui.line
                                    ScrollView {
                                        id: logScroll
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        TextArea {
                                            text: dlg.opened && dlg.logOpen ? backend.buildLog : ""
                                            readOnly: true
                                            font.family: Ui.mono
                                            font.pixelSize: Ui.fontSmall
                                            color: Ui.muted
                                            background: null
                                            wrapMode: TextEdit.WrapAnywhere
                                            onTextChanged: cursorPosition = length
                                        }
                                    }
                                }
                            }
                        }
                    }

                    SettingsSection {
                        title: qsTr("Bootstrap script")
                        description: qsTr("Runs once, as root, to build this project's image. The image is reused by every chat until this script changes.")
                        hint: qsTr("It runs with set -euo pipefail on top of Switchboard's base image. Build secrets (Environment → Secrets) reach it as BuildKit secret mounts. Leave it empty to use the base image as it is.")

                        // an agent reads the repositories and writes the script (the built-in bootstrap skill)
                        SettingsCard {
                            visible: dlg.editing && (dlg.p.repos || []).length > 0
                            tone: Ui.accent
                            padding: 12
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12
                                IconTile { icon: "wand-sparkles"; size: 30 }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    text: qsTr("Let an agent write it: it reads the repositories (docs, CI, version pins, build files), writes a pinned, checked script and verifies what it can. You approve it from a card in the chat, and it's saved here.")
                                    color: Ui.text
                                    font.pixelSize: Ui.fontSmall + 1
                                    lineHeight: 1.1
                                }
                                PrimaryButton {
                                    text: qsTr("Ask the agent")
                                    icon: "sparkles"
                                    quiet: true
                                    implicitHeight: 30
                                    onClicked: { dlg.close(); dlg.compose("/bootstrap ") }
                                }
                            }
                        }
                        CodeArea {
                            id: bootstrap
                            Layout.fillWidth: true
                            rows: 14
                            maxHeight: 440
                            placeholder: qsTr("# install the tools this project needs, as root\napt-get update\napt-get install -y <packages>")
                        }
                    }
                }

                // ---------- Environment ----------
                PanelPage {
                    current: dlg.section === "environment"

                    SettingsSection {
                        title: qsTr("Start hook")
                        description: qsTr("Quick steps for each chat before the agent starts, such as fetching dependencies. Optional.")
                        hint: qsTr("Runs in /work with start secrets as variables, and a home of its own: files for the agent go in $SB_HOME.")
                        CodeArea {
                            id: hook
                            Layout.fillWidth: true
                            rows: 5
                            placeholder: qsTr("# quick steps for each chat before the agent starts,\n# such as fetching dependencies")
                        }
                    }

                    SettingsSection {
                        title: qsTr("Variables")
                        description: qsTr("Set in every chat's container: one NAME=value a line. Lines starting with # are skipped.")
                        CodeArea {
                            id: env
                            Layout.fillWidth: true
                            rows: 4
                            wrapMode: TextEdit.Wrap // (a long value shows whole; one NAME=value a line still)
                            placeholder: "NAME=value"
                        }
                        RowLayout {
                            visible: dlg.envProblem !== ""
                            Layout.fillWidth: true
                            spacing: 6
                            Icon { name: "triangle-alert"; size: 13; color: Ui.warn }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: qsTr("Not NAME=value: %1").arg(dlg.envProblem)
                                color: Ui.warn
                                font.pixelSize: Ui.fontSmall + 1
                                elide: Text.ElideRight
                            }
                        }
                    }

                    SettingsSection {
                        title: qsTr("Secrets")
                        description: qsTr("Write-only, and masked in every transcript.")
                        hint: qsTr("Values are write-only and masked in every transcript. Chat: readable by the agent. Start: only the start hook, wiped before the agent runs. Build: only the bootstrap.")
                        actions: AtOnce { visible: dlg.editing }

                        SettingsCard { // a new project: secrets are stored one by one, on the project
                            visible: !dlg.editing
                            EmptyState {
                                Layout.topMargin: 6
                                Layout.bottomMargin: 6
                                icon: "key-round"
                                title: qsTr("Available once it's created")
                                text: qsTr("Secrets are saved one at a time, straight to the project, so they come after it exists.")
                            }
                        }
                        SettingsCard {
                            visible: dlg.editing
                            padding: 0
                            spacing: 0
                            readonly property var scopes: ({
                                chat: qsTr("Readable by the agent"),
                                start: qsTr("Only the start hook; wiped before the agent runs"),
                                build: qsTr("Only the bootstrap script")
                            })
                            id: secretsCard
                            Repeater {
                                model: dlg.editing ? (dlg.p.secrets || []) : []
                                delegate: SettingsListRow {
                                    id: srow
                                    required property var modelData
                                    required property int index
                                    divider: index > 0
                                    title: modelData.name
                                    subtitle: secretsCard.scopes[modelData.scope] || ""
                                    leadingWidth: 34
                                    leading: IconTile { icon: "key-round"; tint: Ui.accent }
                                    badges: Chip { text: srow.modelData.scope; tint: Ui.accent }
                                    metaWidth: 70
                                    meta: Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignRight; textFormat: Text.PlainText; text: "•••••••"; color: Ui.muted }
                                    actionsWidth: 32
                                    actions: IconButton {
                                        icon: "trash-2"
                                        hoverTint: Ui.bad
                                        tip: qsTr("Delete secret")
                                        onClicked: backend.requestConfirmed("DELETE", "/projects/" + backend.projectId + "/secrets/" + srow.modelData.name, null, qsTr("Delete this secret"), () => backend.reloadProject())
                                    }
                                }
                            }
                            Text {
                                visible: (dlg.p.secrets || []).length === 0
                                Layout.fillWidth: true
                                Layout.margins: 16
                                Layout.bottomMargin: 4
                                textFormat: Text.PlainText
                                text: qsTr("No secrets yet. Add tokens and keys here instead of in the variables.")
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall + 1
                                wrapMode: Text.Wrap
                            }
                            Rectangle { visible: (dlg.p.secrets || []).length > 0; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                            RowLayout { // add one
                                Layout.fillWidth: true
                                Layout.margins: 12
                                Layout.leftMargin: 16
                                spacing: 8
                                Field { id: secName; Layout.preferredWidth: 150; placeholderText: "NAME"; font.family: Ui.mono }
                                Field { id: secValue; Layout.fillWidth: true; Layout.minimumWidth: 80; placeholderText: qsTr("value"); echoMode: TextInput.Password }
                                Segmented {
                                    small: true
                                    Layout.preferredHeight: 34
                                    options: [{ key: "chat", label: qsTr("Chat") }, { key: "start", label: qsTr("Start") }, { key: "build", label: qsTr("Build") }]
                                    current: dlg.secretScope
                                    onPicked: (k) => dlg.secretScope = k
                                    ToolTip.visible: scopeHover.hovered
                                    ToolTip.delay: 500
                                    ToolTip.text: secretsCard.scopes[dlg.secretScope] || ""
                                    HoverHandler { id: scopeHover }
                                }
                                PrimaryButton {
                                    text: qsTr("Add"); quiet: true
                                    icon: "plus"
                                    enabled: /^[A-Za-z_][A-Za-z0-9_]*$/.test(secName.text) && secValue.text !== ""
                                    onClicked: backend.requestConfirmed("PUT", "/projects/" + backend.projectId + "/secrets/" + secName.text, { value: secValue.text, scope: dlg.secretScope }, qsTr("Set this secret"), (e) => {
                                        if (e === "cancelled") return // (given up: the form stays, as it was)
                                        dlg.err = e || ""
                                        if (!e) { secName.text = ""; secValue.text = ""; backend.reloadProject() }
                                    })
                                }
                            }
                        }
                    }

                    RegistryLogins { // (beside the secrets; a server without them: none)
                        id: registryLogins
                        visible: dlg.editing && supported
                        active: dlg.opened && dlg.editing && dlg.section === "environment"
                        onFailed: (e) => dlg.err = e
                    }
                }

                // ---------- Models ----------
                PanelPage {
                    current: dlg.section === "models"

                    SettingsCard {
                        padding: 0
                        spacing: 0
                        ModelEffortRow {
                            key: "default"
                            title: qsTr("Default model")
                            description: qsTr("New chats use it, at this effort, unless you pick another.")
                            hint: qsTr("A chat can set its own model and effort: click its model chip, or Switch model in Ctrl+P. The levels are the default model's: picking a model without the level clears it. Chats and agents without an effort of their own use this one when their model has that level, else their model's default. More effort is slower and costs more.")
                            models: backend.models
                            model: (backend.models, dlg.defaultModel()) // (none set: the first that can use tools)
                            effort: dlg.effortChoice
                            onModelPicked: (id) => dlg.pickDefaultModel(id)
                            onEffortPicked: (level) => dlg.effortChoice = level
                        }
                        ModelEffortRow {
                            key: "agent"
                            divider: true
                            title: qsTr("Agent model")
                            description: qsTr("Agents run on it, unless you name a model in your message.")
                            hint: qsTr("The model every agent starts on, whoever starts it. A model you name in your message (in words or with @) wins; memory rules don't. Same as the chat that starts them: agents run on the coordinator's model (or their parent agent's).") + (dlg.agentEffort ? " " + qsTr("Default effort: the starting chat's when it runs the same model, else the default model's above.") : "")
                            models: dlg.agentModels
                            choices: [{ id: "", name: qsTr("Same as the chat that starts them") }]
                            model: dlg.agentChoice
                            effort: dlg.agentEffortChoice
                            effortShown: dlg.agentEffort
                            onModelPicked: (id) => dlg.pickAgentModel(id)
                            onEffortPicked: (level) => dlg.agentEffortChoice = level
                        }
                        SettingRow {
                            divider: true
                            title: qsTr("When rate-limited")
                            description: qsTr("When its provider keeps limiting requests.")
                            hint: qsTr("A wait of a minute or more, or rate limits in three separate 20-second spells within two minutes. The chat then switches to this model and carries on, or waits and retries.")
                            controlWidth: 420
                            ModelSelect {
                                objectName: "fallbackSelect"
                                Layout.fillWidth: true
                                Layout.preferredWidth: 412
                                Layout.minimumWidth: 412 // (the column, less the slot's spacing)
                                models: backend.models
                                choices: [{ id: "", name: qsTr("Wait and retry") }]
                                phrase: qsTr("Switch to %1")
                                value: dlg.fallbackChoice
                                onPicked: (id) => dlg.fallbackChoice = id
                            }
                        }
                        SettingRow {
                            visible: !dlg.staged
                            divider: true
                            title: qsTr("Advisor")
                            description: qsTr("A model its agents and plain chats consult for a second opinion — and that reviews their finished work before they hand it over.")
                            hint: qsTr("A model its agents and plain chats consult for a second opinion: on their plan, when stuck, or when you ask — and that reviews their finished work before they hand it over. The coordinator only delegates and has none. Each consultation shows in the chat and counts in Usage.")
                            controlWidth: 420
                            ModelSelect {
                                objectName: "advisorSelect"
                                Layout.fillWidth: true
                                Layout.preferredWidth: 412
                                Layout.minimumWidth: 412 // (the column, less the slot's spacing)
                                models: backend.advisorModels
                                choices: [{ id: "", name: qsTr("Server default"),
                                            note: (backend.models, backend.providers, dlg.serverAdvisor ? backend.modelText(dlg.serverAdvisor) : qsTr("none set")) },
                                          { id: "off", name: qsTr("Off for this project") }]
                                value: dlg.advisorChoice
                                onPicked: (id) => dlg.advisorChoice = id
                            }
                        }
                    }

                    SettingsSection {
                        objectName: "stageAgents"
                        visible: dlg.staged
                        title: qsTr("Stage agents")
                        description: qsTr("Models that plan, advise on, test and review its agents' work. Each is off until you pick one, and adds its own time and cost.")
                        SettingsCard {
                            padding: 0
                            spacing: 0
                            Repeater {
                                model: dlg.stageRows
                                ModelEffortRow {
                                    required property var modelData
                                    required property int index
                                    readonly property var chosen: dlg.stages[modelData.key] || { model: "", effort: "" }
                                    key: modelData.key + "Stage"
                                    divider: index > 0
                                    title: modelData.name
                                    description: modelData.text
                                    models: modelData.agent ? dlg.agentModels : backend.advisorModels
                                    choices: [{ id: "", name: qsTr("None") }]
                                    model: chosen.model
                                    effort: chosen.effort
                                    onModelPicked: (id) => dlg.pickStageModel(modelData.key, id)
                                    onEffortPicked: (level) => dlg.setStage(modelData.key, chosen.model, level)
                                }
                            }
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: qsTr("Default effort is the default model's, set above, when the stage's model has that level, else its model's own.")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall + 1
                            wrapMode: Text.Wrap
                        }
                    }
                }

                // ---------- Permissions ----------
                PanelPage {
                    current: dlg.section === "permissions"

                    SettingsSection {
                        title: qsTr("Commands and edits")
                        description: qsTr("Running chats switch after their current turn.")
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            Choice {
                                icon: "zap"
                                title: qsTr("Run freely")
                                text: qsTr("Agents run commands and edit files without asking: each chat's container is its sandbox. They open draft pull requests for their own work and keep them up to date; any other push needs your permission.")
                                on: dlg.permission === "auto"
                                onPicked: dlg.permission = "auto"
                            }
                            Choice {
                                icon: "shield-check"
                                title: qsTr("Ask me first")
                                text: qsTr("Every command and file edit waits for your approval in the chat (and the inbox). Unanswered requests are denied after 30 minutes.")
                                on: dlg.permission === "ask"
                                onPicked: dlg.permission = "ask"
                            }
                        }
                    }
                }

                // ---------- Network & tools ----------
                PanelPage {
                    objectName: "networkPage"
                    current: dlg.section === "network"

                    SettingsSection {
                        title: qsTr("Network")
                        description: qsTr("What chat containers can reach. Your LAN and mesh (the server's network) are always blocked, whichever you pick.")
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            Choice {
                                icon: "globe"
                                title: qsTr("Full internet")
                                text: qsTr("Any public host.")
                                on: dlg.network === "open"
                                onPicked: dlg.network = "open"
                            }
                            Choice {
                                icon: "list-filter"
                                title: qsTr("Allowlist")
                                text: qsTr("Only these hosts (and the presets you pick). Wildcards like *.example.com work.")
                                on: dlg.network === "restricted"
                                onPicked: dlg.network = "restricted"
                            }
                            Choice {
                                icon: "wifi-off"
                                title: qsTr("No network")
                                text: qsTr("No access at all. The model still works; it uses a separate channel.")
                                on: dlg.network === "none"
                                onPicked: dlg.network = "none"
                            }
                        }
                        SettingsCard { // the allowlist
                            visible: dlg.network === "restricted"
                            spacing: 10
                            readonly property int picked: dlg.allow.filter(a => a.startsWith("@")).length
                            id: allowCard
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Text { textFormat: Text.PlainText; text: qsTr("Presets"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                                InfoTip { text: qsTr("Common registries and hosts, kept up to date by the server. Hover one for the hosts it allows.") }
                                Item { Layout.fillWidth: true }
                                Text {
                                    textFormat: Text.PlainText
                                    text: allowCard.picked === 0 ? qsTr("None picked") : allowCard.picked === 1 ? qsTr("1 picked") : qsTr("%1 picked").arg(allowCard.picked)
                                    color: Ui.muted
                                    font.pixelSize: Ui.fontSmall
                                }
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 6
                                Repeater {
                                    model: dlg.presets
                                    delegate: Chip {
                                        required property string modelData
                                        readonly property bool on: dlg.allow.includes(modelData)
                                        implicitHeight: 24
                                        icon: on ? "check" : "plus"
                                        text: modelData.slice(1)
                                        tip: (dlg.presetHosts[modelData] || []).join(", ")
                                        tint: on ? Ui.accent : Ui.muted
                                        filled: on
                                        clickable: true
                                        onClicked: {
                                            const a = dlg.allow.slice()
                                            const i = a.indexOf(modelData)
                                            if (i >= 0) a.splice(i, 1); else a.push(modelData)
                                            dlg.allow = a
                                        }
                                    }
                                }
                            }
                            Text {
                                visible: dlg.presets.length === 0
                                textFormat: Text.PlainText
                                text: qsTr("The server's presets couldn't be loaded.")
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall + 1
                            }
                            Rectangle { Layout.fillWidth: true; Layout.topMargin: 4; implicitHeight: 1; color: Ui.line }
                            Text { textFormat: Text.PlainText; Layout.topMargin: 2; text: qsTr("Other hosts"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                            Field {
                                id: allowField
                                Layout.fillWidth: true
                                placeholderText: "api.example.com, *.internal-mirror.io"
                                font.family: Ui.mono
                            }
                        }
                        // connected tools are reached by Switchboard itself, not through this policy
                        RowLayout {
                            visible: dlg.editing && dlg.network !== "none" && mcpSection.reach.length > 0
                            Layout.fillWidth: true
                            spacing: 6
                            Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "plug"; size: 13; color: Ui.muted }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText // server names are the user's, hosts from their addresses
                                wrapMode: Text.Wrap
                                text: qsTr("Also reachable through Switchboard: %1").arg(mcpSection.reach.map(r => qsTr("%1 (%2)").arg(r.host).arg(r.name)).join(", "))
                                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                            }
                        }
                    }

                    McpProjectSection {
                        id: mcpSection
                        objectName: "mcpSection"
                        Layout.fillWidth: true
                        projectId: dlg.editing && dlg.visible ? backend.projectId : ""
                        network: dlg.network
                        onOpenSettings: { dlg.close(); backend.openSettings(1) }
                    }
                }

                // ---------- Machines ----------
                PanelPage {
                    current: dlg.section === "machines"

                    SettingsCard {
                        padding: 0
                        spacing: 0
                        SettingRow {
                            title: qsTr("Runs on")
                            description: qsTr("Only machines with all of these labels run its chats. Empty: any machine.")
                            controlWidth: 280
                            Field {
                                id: labelsField
                                Layout.fillWidth: true
                                Layout.preferredWidth: 280
                                Layout.minimumWidth: 272
                                placeholderText: qsTr("Any machine")
                            }
                        }
                    }

                    SettingsSection {
                        id: fitSection
                        readonly property var want: (labelsField.text, dlg.wanted())
                        readonly property var fits: backend.machines.filter(m => want.every(l => (m.labels || []).includes(l)))
                        title: qsTr("Machines")
                        description: fitSection.fits.length === 0 ? "" : qsTr("Chats go to the least busy of: %1.").arg(fitSection.fits.map(m => m.name).join(", "))
                        hint: qsTr("Labels are set on each machine in Settings → Machines. Among the machines that fit, a new chat goes to the least busy one, and stays there.")
                        SettingsCard { // none fits: chats would wait
                            visible: fitSection.fits.length === 0
                            tone: Ui.warn
                            padding: 12
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "triangle-alert"; size: 15; color: Ui.warn }
                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr("No machine has these labels yet: chats won't start until one does (Settings → Machines).")
                                    color: Ui.strong
                                    font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap; textFormat: Text.PlainText
                                }
                            }
                        }
                        SettingsCard {
                            visible: backend.machines.length > 0
                            padding: 0
                            spacing: 0
                            Repeater {
                                model: dlg.visible ? backend.machines : []
                                delegate: SettingsListRow {
                                    id: mrow
                                    required property var modelData
                                    required property int index
                                    readonly property bool fits: fitSection.want.every(l => (modelData.labels || []).includes(l))
                                    divider: index > 0
                                    title: modelData.name
                                    subtitle: {
                                        const i = modelData.info || {}, parts = []
                                        if (modelData.id === "local") parts.push(qsTr("the server itself"))
                                        else if (i.hostname) parts.push(i.hostname)
                                        if (i.cpus) parts.push(i.cpus === 1 ? qsTr("1 CPU") : qsTr("%1 CPUs").arg(i.cpus))
                                        if (i.memory_mb) parts.push(qsTr("%1 GB").arg(Math.round(i.memory_mb / 1024)))
                                        return parts.join(" · ")
                                    }
                                    leadingWidth: 34
                                    leading: IconTile {
                                        icon: mrow.modelData.id === "local" ? "server" : "monitor"
                                        tint: mrow.fits ? Ui.accent : Ui.muted
                                        status: mrow.modelData.online ? Ui.ok : Ui.bad
                                    }
                                    badges: Repeater {
                                        model: mrow.modelData.labels || []
                                        Chip {
                                            required property string modelData
                                            text: modelData
                                            tint: fitSection.want.includes(modelData) ? Ui.accent : Ui.muted
                                            filled: fitSection.want.includes(modelData)
                                        }
                                    }
                                    trailingWidth: 120
                                    trailing: Chip {
                                        icon: mrow.fits ? "check" : "minus"
                                        text: mrow.fits ? qsTr("Runs its chats") : qsTr("Lacks a label")
                                        tint: mrow.fits ? Ui.ok : Ui.muted
                                    }
                                }
                            }
                        }
                    }
                }

                // ---------- Automations ----------
                PanelPage {
                    current: dlg.section === "automations"

                    SettingsSection {
                        title: qsTr("This project's automations")
                        description: dlg.mine.length === 0 ? qsTr("None yet: recurring work on a timetable")
                            : (dlg.mineOn.length === 1 ? qsTr("1 active") : qsTr("%1 active").arg(dlg.mineOn.length))
                              + (dlg.nextRun > 0 ? "  ·  " + schedule.nextText(dlg.nextRun, Date.now()) : "")
                        hint: qsTr("An automation starts an agent with your instructions on a timetable, under the main chat or as a chat of its own. They're made and changed in Automations (Ctrl+A).")
                        actions: PrimaryButton {
                            visible: dlg.mine.length > 0
                            text: qsTr("Open Automations")
                            trailingIcon: "chevron-right"
                            quiet: true
                            implicitHeight: 30
                            onClicked: { dlg.close(); backend.openAutomation("") }
                        }

                        SettingsCard {
                            visible: dlg.mine.length === 0
                            EmptyState {
                                Layout.topMargin: 8
                                Layout.bottomMargin: 8
                                icon: "calendar-clock"
                                title: qsTr("No automations yet")
                                text: qsTr("Have an agent run on a timetable: nightly dependency updates, a weekly report, a check each morning.")
                                actionText: qsTr("Open Automations")
                                actionIcon: "calendar-clock"
                                onAction: { dlg.close(); backend.openAutomation("") }
                            }
                        }
                        SettingsCard {
                            visible: dlg.mine.length > 0
                            padding: 0
                            spacing: 0
                            Repeater {
                                model: dlg.visible ? dlg.mine : []
                                delegate: SettingsListRow {
                                    id: arow
                                    required property var modelData
                                    required property int index
                                    readonly property var a: modelData
                                    divider: index > 0
                                    title: a.name || ""
                                    subtitle: a.once_at > 0 || a.cron ? schedule.describe(a.cron || "", a.once_at || 0, a.tz || backend.serverTz) : (a.describe || "")
                                    leadingWidth: 34
                                    leading: IconTile { icon: "calendar-clock"; tint: arow.a.enabled ? Ui.accent : Ui.muted }
                                    badges: Chip { visible: !arow.a.enabled; text: qsTr("paused"); tint: Ui.muted }
                                    metaWidth: 150
                                    meta: Text {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignRight
                                        textFormat: Text.PlainText
                                        text: arow.a.enabled && arow.a.next && arow.a.next.length ? schedule.nextText(arow.a.next[0], Date.now()) : ""
                                        color: Ui.muted
                                        font.pixelSize: Ui.fontSmall + 1
                                        elide: Text.ElideRight
                                    }
                                    actionsWidth: 32
                                    actions: IconButton {
                                        icon: "chevron-right"
                                        tip: qsTr("Open in Automations")
                                        onClicked: { dlg.close(); backend.openAutomation(arow.a.id) }
                                    }
                                }
                            }
                        }
                    }
                }

                // ---------- Docker & devices: what agents run beside their chats ----------
                PanelPage {
                    current: dlg.section === "resources"
                    ProjectResources {
                        Layout.fillWidth: true
                        active: dlg.opened && dlg.section === "resources"
                        onOpenChat: (id) => { dlg.close(); backend.selectThread(id) }
                    }
                }

                // ---------- Danger zone ----------
                PanelPage {
                    current: dlg.section === "danger"

                    SettingsCard {
                        tone: Ui.bad
                        padding: 0
                        spacing: 0
                        SettingRow {
                            title: qsTr("Delete project")
                            description: qsTr("Its chats, repositories, memory, secrets and image go too, here and on every machine. This can't be undone.")
                            controlWidth: 230
                            ConfirmButton {
                                visible: dlg.editing
                                flat: false
                                icon: "trash-2"
                                text: qsTr("Delete project")
                                confirmText: qsTr("Delete it and all its chats?")
                                onConfirmed: { backend.deleteProject(backend.projectId); dlg.close() }
                            }
                        }
                    }
                }
            }

            ErrorBanner {
                Layout.leftMargin: 32
                Layout.rightMargin: 32
                Layout.bottomMargin: 10
                text: dlg.err
                onDismissed: dlg.err = ""
            }

            // ===== save or not =====
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 62
                color: "transparent"
                Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Ui.line }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 32
                    anchors.rightMargin: 16
                    spacing: 8
                    Item { // where the form stands
                        Layout.fillWidth: true
                        implicitHeight: 20
                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            opacity: dlg.editing && dlg.dirty ? 1 : 0
                            visible: opacity > 0
                            Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4; color: Ui.accent }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: qsTr("Unsaved changes")
                                color: Ui.strong
                                font.pixelSize: Ui.fontSmall + 1
                                font.weight: Font.Medium
                            }
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            opacity: dlg.editing && dlg.dirty ? 0 : 1
                            visible: opacity > 0
                            Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                            textFormat: Text.PlainText
                            text: dlg.editing ? qsTr("No unsaved changes") : qsTr("Only a name is needed; the rest can wait.")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall + 1
                            elide: Text.ElideRight
                        }
                    }
                    PrimaryButton { text: qsTr("Cancel"); quiet: true; onClicked: dlg.close() }
                    PrimaryButton {
                        text: dlg.editing ? qsTr("Save") : qsTr("Create project")
                        enabled: name.text.trim() !== ""
                        busy: dlg.saving
                        onClicked: dlg.save()
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: qsTr("Ctrl+S")
                    }
                }
            }
        }
    }
}
