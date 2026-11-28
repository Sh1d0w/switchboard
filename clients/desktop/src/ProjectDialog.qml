import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Create or edit a project: repositories, the bootstrap script that builds its image,
// variables, secrets, network policy and default model.
Sheet {
    id: dlg
    property bool editing: false
    property string err: ""
    property bool saving: false
    signal compose(string text) // start a message in the project's chat (/bootstrap)
    readonly property var p: editing ? backend.project : ({})
    property var presetHosts: ({}) // the server's network presets: "@name" → the hosts it allows (GET /presets)
    readonly property var presets: Object.keys(presetHosts).sort()
    title: editing ? qsTr("Project settings") : qsTr("New project")
    subtitle: editing ? "" : qsTr("Everything a chat container needs. Each chat gets its own container from this project's image and its own branch in every repository.")

    ListModel { id: repoRows }
    property var schedules: []
    function loadSchedules() {
        if (!editing) { schedules = []; return }
        backend.request("GET", "/projects/" + backend.projectId + "/schedules", null, (e, r) => dlg.schedules = e ? [] : r)
    }
    // A timetable in words, for the common shapes; anything else shows as cron.
    function describe(cron) {
        const f = cron.split(" ")
        const at = /^\d+$/.test(f[0]) && /^\d+$/.test(f[1]) ? ("0" + f[1]).slice(-2) + ":" + ("0" + f[0]).slice(-2) : ""
        if (at && f[2] === "*" && f[3] === "*") {
            if (f[4] === "*") return qsTr("Every day at %1").arg(at)
            if (f[4] === "1-5") return qsTr("Weekdays at %1").arg(at)
            if (/^[0-7]$/.test(f[4])) return qsTr("Every %1 at %2").arg(Qt.locale().dayName(Number(f[4]) % 7)).arg(at)
        }
        if (cron === "0 * * * *") return qsTr("Every hour")
        return cron
    }
    property string network: "open"
    property string permission: "auto"
    property var allow: []

    function openFor(edit) {
        editing = edit
        err = ""
        repoRows.clear()
        const src = edit ? backend.project : {}
        name.text = src.name || ""
        for (const r of (src.repos || [])) repoRows.append({ rname: r.name, url: r.url || "", conn: r.conn || "" })
        bootstrap.text = src.bootstrap || ""
        hook.text = src.start_hook || ""
        env.text = Object.entries(src.env || {}).map(([k, v]) => k + "=" + v).join("\n")
        network = src.network || "open"
        permission = src.permission || "auto"
        allow = (src.allow || []).slice()
        allowField.text = allow.filter(a => !a.startsWith("@")).join(", ")
        backend.request("GET", "/presets", null, (e, r) => { if (!e && r) dlg.presetHosts = r })
        labelsField.text = (src.machine_labels || []).join(", ")
        const mi = backend.models.findIndex(m => m.id === (src.default_model || ""))
        model.currentIndex = mi >= 0 ? mi : backend.models.findIndex(m => m.caps.tools !== false)
        fallback.currentIndex = backend.models.findIndex(m => m.id === (src.fallback_model || "")) + 1
        loadSchedules()
        open()
    }

    function wanted() { return labelsField.text.split(",").map(s => s.trim().toLowerCase()).filter(s => s) }

    function body() {
        const envMap = {}
        for (const line of env.text.split("\n")) {
            const s = line.trim()
            if (!s || s.startsWith("#")) continue
            const i = s.indexOf("=")
            if (i <= 0) throw qsTr("Variables must be KEY=VALUE: %1").arg(s)
            envMap[s.slice(0, i).trim()] = s.slice(i + 1)
        }
        const repos = []
        for (let i = 0; i < repoRows.count; i++) {
            const r = repoRows.get(i)
            if (r.rname.trim() || r.url.trim())
                repos.push({ name: r.rname.trim() || r.url.trim().split("/").pop().replace(/\.git$/, ""), url: r.url.trim(), conn: r.conn })
        }
        const custom = allowField.text.split(/[,\s]+/).map(s => s.trim()).filter(s => s)
        return {
            name: name.text.trim(), repos: repos, bootstrap: bootstrap.text, start_hook: hook.text, env: envMap,
            network: network, allow: allow.filter(a => a.startsWith("@")).concat(custom), permission: permission,
            machine_labels: wanted(),
            fallback_model: fallback.currentIndex > 0 ? backend.models[fallback.currentIndex - 1].id : "",
            default_model: model.currentIndex >= 0 ? backend.models[model.currentIndex].id : ""
        }
    }

    function save() {
        let b
        try { b = body() } catch (e) { err = e; return }
        saving = true
        const path = editing ? "/projects/" + backend.projectId : "/projects"
        backend.request(editing ? "PATCH" : "POST", path, b, (e, r) => {
            saving = false
            if (e) { err = e; return }
            backend.refresh()
            if (!editing && r && r.id) backend.selectProject(r.id)
            close()
        })
    }

    FieldLabel { text: qsTr("Name") }
    Field { id: name; Layout.fillWidth: true; placeholderText: qsTr("Project name") }

    FieldLabel { text: qsTr("Repositories") }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        text: qsTr("Each chat gets its own copy under /work/<name>, on its own branch. Leave empty for a fresh repository.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
    }
    Repeater {
        model: repoRows
        delegate: Rectangle {
            required property int index
            required property string rname
            required property string url
            required property string conn
            readonly property var connection: backend.connections.find(c => c.id === conn)
            // the server's repository policy refuses it (saved before the policy, or since)
            readonly property string problem: dlg.editing ? ((dlg.p.repo_problems || {})[rname] || "") : ""
            Layout.fillWidth: true
            implicitHeight: Math.max(48, repoCol.implicitHeight + 16)
            radius: Math.max(Ui.radius, 10)
            color: Ui.surface
            border.color: Ui.line
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 6
                spacing: 10
                Rectangle {
                    implicitWidth: 26; implicitHeight: 26; radius: 7
                    color: !connection ? Ui.selection : connection.kind === "github" ? "#24292f" : "#fc6d26"
                    Icon { anchors.centerIn: parent; name: connection ? "folder-git-2" : "git-branch"; size: 14; color: connection ? "white" : Ui.muted }
                    ToolTip.visible: badgeHover.hovered
                    ToolTip.text: !connection ? qsTr("Repository by URL") : connection.kind === "github" ? qsTr("From GitHub") : qsTr("From GitLab")
                    ToolTip.delay: 400
                    HoverHandler { id: badgeHover }
                }
                Column {
                    id: repoCol
                    Layout.fillWidth: true
                    Text { textFormat: Text.PlainText; text: rname; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                    Text { textFormat: Text.PlainText; width: parent.width; text: url; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; elide: Text.ElideMiddle }
                    Row {
                        visible: problem !== ""
                        width: parent.width
                        spacing: 6
                        topPadding: 3
                        Icon { name: "triangle-alert"; size: 12; color: Ui.warn; y: 5 }
                        Text { textFormat: Text.PlainText; width: parent.width - 18; text: problem; color: Ui.warn; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap }
                    }
                }
                IconButton { icon: "x"; tip: qsTr("Remove"); onClicked: repoRows.remove(index) }
            }
        }
    }
    PrimaryButton { text: qsTr("Add repository"); icon: "plus"; quiet: true; onClicked: repoPicker.open() }
    RepoPicker {
        id: repoPicker
        onPicked: (name, url, conn) => {
            let n = name, i = 2
            const taken = () => { for (let k = 0; k < repoRows.count; k++) if (repoRows.get(k).rname === n) return true; return false }
            while (taken()) n = name + "-" + i++
            repoRows.append({ rname: n, url: url, conn: conn })
        }
    }

    FieldLabel { text: qsTr("Bootstrap script") }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        text: qsTr("Runs once, as root, to build this project's image. The image is reused by every chat until this script changes.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
    }
    CodeArea { id: bootstrap; Layout.fillWidth: true; rows: 7; placeholder: qsTr("# install the tools this project needs, as root\napt-get update\napt-get install -y <packages>") }
    // an agent reads the repositories and writes the script (the built-in bootstrap skill)
    Rectangle {
        Layout.fillWidth: true
        visible: dlg.editing && (dlg.p.repos || []).length > 0
        implicitHeight: bsRow.implicitHeight + 18
        radius: Math.max(Ui.smallRadius, 8)
        color: Ui.accentSoft
        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.3)
        RowLayout {
            id: bsRow
            x: 12; y: 9
            width: parent.width - 24
            spacing: 10
            Icon { name: "wand-sparkles"; size: 16; color: Ui.accent }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Let an agent write it: it reads the repositories (docs, CI, version pins, build files), writes a pinned, checked script and verifies what it can. You paste the result here.")
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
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
    RowLayout {
        Layout.fillWidth: true
        visible: dlg.editing
        StatusLamp { status: dlg.p.build_status === "building" ? "running" : dlg.p.build_status === "ready" ? "done" : dlg.p.build_status === "failed" ? "error" : "idle" }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: ({ ready: qsTr("Image ready · %1").arg(dlg.p.image_hash || qsTr("base image")), building: qsTr("Building…"), failed: qsTr("Last build failed"), none: qsTr("Not built yet") })[dlg.p.build_status] || ""
            color: Ui.text; font.pixelSize: Ui.fontSmall
        }
        PrimaryButton { text: qsTr("Rebuild"); quiet: true; implicitHeight: 26; onClicked: backend.request("POST", "/projects/" + backend.projectId + "/build?force=1", null, () => {}) }
    }
    Rectangle {
        Layout.fillWidth: true
        visible: dlg.editing && backend.buildLog !== ""
        implicitHeight: 140
        radius: Ui.smallRadius
        color: Ui.sidebar
        border.color: Ui.line
        ScrollView {
            id: logScroll
            anchors.fill: parent
            anchors.margins: 8
            TextArea {
                text: dlg.opened ? backend.buildLog : ""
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

    FieldLabel { text: qsTr("Start hook (optional)") }
    CodeArea { id: hook; Layout.fillWidth: true; rows: 3; placeholder: qsTr("# quick steps for each chat before the agent starts,\n# such as fetching dependencies") }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        text: qsTr("Runs in /work with start secrets as variables, and a home of its own: files for the agent go in $SB_HOME.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
    }

    FieldLabel { text: qsTr("Environment variables") }
    CodeArea { id: env; Layout.fillWidth: true; rows: 3; placeholder: "NAME=value" }

    FieldLabel { text: qsTr("Secrets"); visible: dlg.editing }
    Text {
        textFormat: Text.PlainText
        visible: dlg.editing
        Layout.fillWidth: true
        text: qsTr("Values are write-only and masked in every transcript. Chat: readable by the agent. Start: only the start hook, wiped before the agent runs. Build: only the bootstrap.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
    }
    Repeater {
        model: dlg.editing ? (dlg.p.secrets || []) : []
        delegate: RowLayout {
            required property var modelData
            Layout.fillWidth: true
            Text { textFormat: Text.PlainText; text: modelData.name; color: Ui.strong; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1; Layout.fillWidth: true }
            Chip { text: modelData.scope }
            Text { textFormat: Text.PlainText; text: "•••••••"; color: Ui.muted }
            IconButton { icon: "trash-2"; tip: qsTr("Delete secret"); onClicked: backend.request("DELETE", "/projects/" + backend.projectId + "/secrets/" + modelData.name, null, () => backend.reloadProject()) }
        }
    }
    RowLayout {
        visible: dlg.editing
        Layout.fillWidth: true
        spacing: 8
        Field { id: secName; Layout.preferredWidth: 150; placeholderText: "NAME"; font.family: Ui.mono }
        Field { id: secValue; Layout.fillWidth: true; placeholderText: qsTr("value"); echoMode: TextInput.Password }
        Select { id: secScope; model: ["chat", "start", "build"] }
        PrimaryButton {
            text: qsTr("Add"); quiet: true
            enabled: /^[A-Za-z_][A-Za-z0-9_]*$/.test(secName.text) && secValue.text !== ""
            onClicked: backend.request("PUT", "/projects/" + backend.projectId + "/secrets/" + secName.text, { value: secValue.text, scope: secScope.currentText }, (e) => {
                dlg.err = e || ""
                if (!e) { secName.text = ""; secValue.text = ""; backend.reloadProject() }
            })
        }
    }

    FieldLabel { text: qsTr("Commands and edits") }
    Row {
        spacing: 0
        Repeater {
            model: [{ k: "auto", t: qsTr("Run freely") }, { k: "ask", t: qsTr("Ask me first") }]
            delegate: Rectangle {
                required property var modelData
                width: plbl.implicitWidth + 28; height: 32
                radius: Ui.smallRadius
                color: dlg.permission === modelData.k ? Ui.accentSoft : pHover.hovered ? Ui.selection : "transparent"
                border.color: dlg.permission === modelData.k ? Ui.accent : Ui.line
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Text { textFormat: Text.PlainText; id: plbl; anchors.centerIn: parent; text: modelData.t; color: dlg.permission === modelData.k ? Ui.accent : Ui.text; font.pixelSize: Ui.fontBody }
                HoverHandler { id: pHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: dlg.permission = modelData.k }
            }
        }
    }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        text: dlg.permission === "auto" ? qsTr("Agents run commands and edit files without asking: each chat's container is its sandbox, and pushes still need your permission.")
            : qsTr("Every command and file edit waits for your approval in the chat (and the inbox). Unanswered requests are denied after 30 minutes.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
    }

    FieldLabel { text: qsTr("Runs on") }
    Field {
        id: labelsField
        Layout.fillWidth: true
        placeholderText: qsTr("Any machine, or only machines with these labels")
    }
    Text {
        readonly property var fits: (labelsField.text, backend.machines.filter(m => dlg.wanted().every(l => (m.labels || []).includes(l))))
        Layout.fillWidth: true
        text: fits.length === 0 ? qsTr("No machine has these labels yet: chats won't start until one does (Settings → Machines).")
            : qsTr("Chats go to the least busy of: %1.").arg(fits.map(m => m.name).join(", "))
        color: fits.length === 0 ? Ui.warn : Ui.muted
        font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap; textFormat: Text.PlainText
    }

    FieldLabel { text: qsTr("Network") }
    Row {
        spacing: 0
        Repeater {
            model: [{ k: "open", t: qsTr("Full internet") }, { k: "restricted", t: qsTr("Allowlist") }, { k: "none", t: qsTr("No network") }]
            delegate: Rectangle {
                required property var modelData
                width: lbl.implicitWidth + 28; height: 32
                radius: Ui.smallRadius
                color: dlg.network === modelData.k ? Ui.accentSoft : segHover.hovered ? Ui.selection : "transparent"
                border.color: dlg.network === modelData.k ? Ui.accent : Ui.line
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Text { textFormat: Text.PlainText; id: lbl; anchors.centerIn: parent; text: modelData.t; color: dlg.network === modelData.k ? Ui.accent : Ui.text; font.pixelSize: Ui.fontBody }
                HoverHandler { id: segHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: dlg.network = modelData.k }
            }
        }
    }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        text: dlg.network === "open" ? qsTr("Any public host. Your LAN and tailnet are always blocked.")
            : dlg.network === "restricted" ? qsTr("Only these hosts (and the presets you pick). Wildcards like *.example.com work.")
            : qsTr("No access at all. The model still works; it uses a separate channel.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
    }
    Flow {
        Layout.fillWidth: true
        spacing: 6
        visible: dlg.network === "restricted"
        Repeater {
            model: dlg.presets
            delegate: Chip {
                required property string modelData
                text: modelData.slice(1)
                tip: (dlg.presetHosts[modelData] || []).join(", ")
                tint: dlg.allow.includes(modelData) ? Ui.accent : Ui.muted
                filled: dlg.allow.includes(modelData)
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
    Field {
        id: allowField
        visible: dlg.network === "restricted"
        Layout.fillWidth: true
        placeholderText: "api.example.com, *.internal-mirror.io"
    }

    FieldLabel { text: qsTr("Default model") }
    Select {
        id: model
        Layout.fillWidth: true
        model: backend.models.map(m => backend.modelLabel(m.id))
    }
    FieldLabel { text: qsTr("When its provider keeps limiting requests") }
    Select {
        id: fallback
        Layout.fillWidth: true
        model: [qsTr("Wait and retry")].concat(backend.models.map(m => qsTr("Switch to %1").arg(backend.modelLabel(m.id))))
    }

    FieldLabel { text: qsTr("Scheduled runs"); visible: dlg.editing }
    Text {
        textFormat: Text.PlainText
        visible: dlg.editing
        Layout.fillWidth: true
        text: qsTr("A helper starts with the task at these times, in its own container and branch, and reports to the project's chat. Times are the server's.")
              + (dlg.permission === "ask" ? " " + qsTr("This project asks before commands and edits: a scheduled helper waits for your approval at each one.") : "")
        color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
    }
    Repeater {
        model: dlg.editing ? dlg.schedules : []
        delegate: RowLayout {
            required property var modelData
            Layout.fillWidth: true
            spacing: 8
            Switch {
                checked: modelData.enabled
                onToggled: backend.request("PUT", "/schedules/" + modelData.id, { name: modelData.name, cron: modelData.cron, task: modelData.task, enabled: checked },
                                           (e) => { dlg.err = e || ""; dlg.loadSchedules() })
            }
            Column {
                Layout.fillWidth: true
                Text { width: parent.width; text: modelData.name; color: Ui.strong; font.pixelSize: Ui.fontBody; elide: Text.ElideRight; textFormat: Text.PlainText }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    elide: Text.ElideRight
                    color: modelData.last_error ? Ui.bad : Ui.muted
                    font.pixelSize: Ui.fontSmall
                    text: dlg.describe(modelData.cron)
                          + (modelData.enabled && modelData.next ? qsTr(" · next %1").arg(new Date(modelData.next).toLocaleString(Qt.locale(), Locale.ShortFormat)) : "")
                          + (modelData.last_error ? qsTr(" · last run failed: %1").arg(modelData.last_error) : "")
                }
            }
            PrimaryButton {
                text: qsTr("Run now"); quiet: true
                onClicked: backend.request("POST", "/schedules/" + modelData.id + "/run", null, (e) => { dlg.err = e || ""; dlg.loadSchedules() })
            }
            IconButton { icon: "trash-2"; tip: qsTr("Delete schedule"); onClicked: backend.request("DELETE", "/schedules/" + modelData.id, null, () => dlg.loadSchedules()) }
        }
    }
    RowLayout {
        visible: dlg.editing
        Layout.fillWidth: true
        spacing: 8
        Field { id: schName; Layout.preferredWidth: 160; placeholderText: qsTr("Name") }
        Select {
            id: schWhen
            Layout.preferredWidth: 150
            model: [qsTr("Every day"), qsTr("Weekdays"), qsTr("Every Monday"), qsTr("Every hour"), qsTr("Custom (cron)")]
        }
        Field {
            id: schAt
            visible: schWhen.currentIndex < 3
            Layout.preferredWidth: 80
            text: "03:00"
            inputMask: "99:99"
        }
        Field {
            id: schCron
            visible: schWhen.currentIndex === 4
            Layout.fillWidth: true
            placeholderText: "0 3 * * *"
            font.family: Ui.mono
        }
        Item { visible: schWhen.currentIndex !== 4; Layout.fillWidth: true }
    }
    RowLayout {
        visible: dlg.editing
        Layout.fillWidth: true
        spacing: 8
        CodeArea { id: schTask; Layout.fillWidth: true; rows: 2; placeholder: qsTr("Task, e.g. Update dependencies, run the tests and open a PR if they pass.") }
        PrimaryButton {
            text: qsTr("Add schedule"); quiet: true
            enabled: schName.text.trim() !== "" && schTask.text.trim() !== ""
            onClicked: {
                const hm = schAt.text.split(":"), h = Number(hm[0]), m = Number(hm[1])
                if (schWhen.currentIndex < 3 && !(h >= 0 && h < 24 && m >= 0 && m < 60)) { dlg.err = qsTr("Enter a time like 03:00"); return }
                const cron = [m + " " + h + " * * *", m + " " + h + " * * 1-5", m + " " + h + " * * 1", "0 * * * *", schCron.text][schWhen.currentIndex]
                backend.request("POST", "/projects/" + backend.projectId + "/schedules", { name: schName.text, cron: cron, task: schTask.text, enabled: true }, (e) => {
                    dlg.err = e || ""
                    if (!e) { schName.text = ""; schTask.text = ""; schCron.text = ""; dlg.loadSchedules() }
                })
            }
        }
    }

    Text { textFormat: Text.PlainText; visible: dlg.err !== ""; text: dlg.err; color: Ui.bad; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; wrapMode: Text.Wrap }

    footer: [
        ConfirmButton { // left, away from Save
            visible: dlg.editing
            text: qsTr("Delete project")
            confirmText: qsTr("Delete it and all its chats?")
            onConfirmed: { backend.deleteProject(backend.projectId); dlg.close() }
        },
        Item { Layout.fillWidth: true },
        PrimaryButton { text: qsTr("Cancel"); quiet: true; onClicked: dlg.close() },
        PrimaryButton { text: dlg.editing ? qsTr("Save") : qsTr("Create project"); enabled: name.text.trim() !== ""; busy: dlg.saving; onClicked: dlg.save() }
    ]
}
