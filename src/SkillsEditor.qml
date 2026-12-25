import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// The project's skills: instructions agents load when a task matches one, or that the user
// runs with /name in the chat. Built-in skills ship with Switchboard and are read-only
// ("Copy to project" makes an editable copy that replaces it); the project's own are created,
// edited and deleted here, and git on the server keeps every version.
Item {
    id: se
    signal useSkill(string name) // put "/name " in the composer
    signal closed() // a page's own X
    property string query: "" // the list's search (the dialog's header has the field)
    readonly property int ownCount: skills.filter(s => s.source === "project").length

    property var skills: []
    property bool builtinsOpen: false
    // the project's own, then the built-ins folded under one row
    readonly property var rows: {
        const words = query.toLowerCase().trim().split(/\s+/).filter(w => w)
        if (words.length) return skills.filter(s => words.every(w => (s.name + " " + s.description).toLowerCase().indexOf(w) >= 0))
        const own = skills.filter(s => s.source === "project"), built = skills.filter(s => s.source !== "project")
        if (built.length === 0) return own
        return own.concat([{ name: " builtins", description: "", fold: true, count: built.length }], builtinsOpen ? built : [])
    }
    // the height each page would like (the dialog is as tall as the one that shows)
    implicitHeight: mode === "edit" ? 720 : mode === "import" ? 57 + icol.implicitHeight + 40 + importFoot.implicitHeight
                  : mode === "view" ? 57 + viewHead.implicitHeight + 26 + viewBody.implicitHeight + 8
                  : 16 + Math.max(rows.reduce((h, r) => h + (r.fold ? 40 : 56), 0), rows.length ? 0 : 60) + (err !== "" ? 40 : 0) + 60
    property string err: ""
    property int gen: 0 // the open skill's request
    property int listGen: 0 // the list's (apart: reloading the list never drops an open)
    property int impReq: 0 // the import's fetch (apart: a reload never drops a fetched import)
    // the open skill: {name, source, description, arguments, body, overrides, shadowed, updated_by}
    property var open: null
    property string mode: "list" // list | view | edit | import
    // importing from GitHub: the link, and what was fetched (waiting to be installed)
    property var imp: null
    property bool fetching: false
    property bool isNew: false
    property bool saving: false
    readonly property bool viewingFile: viewer.opened // (a file open over the editor)

    function load() {
        if (!backend.projectId) return
        const g = ++listGen
        backend.request("GET", "/projects/" + backend.projectId + "/skills", null, (e, r) => {
            if (g !== listGen) return
            err = e || ""
            skills = e ? [] : r
        })
    }
    function url(name) { return "/projects/" + backend.projectId + "/skills/" + encodeURIComponent(name) }
    function show(s) {
        const g = ++gen
        backend.request("GET", url(s.name) + "?source=" + s.source, null, (e, r) => {
            if (g !== gen) return
            if (e) { err = e; return }
            err = ""
            open = r
            mode = "view"
            viewScroll.contentItem.contentY = 0
        })
    }
    function edit(fromSystem) {
        isNew = fromSystem || !open
        nameField.text = open ? open.name : ""
        descField.text = open ? open.description : ""
        argsField.text = open ? (open.arguments || "") : ""
        bodyArea.text = open ? open.body : "# What to do\n\n"
        err = ""
        mode = "edit"
        if (!open) nameField.forceActiveFocus(); else bodyArea.forceActiveFocus()
    }
    function create() { open = null; edit(false) }
    readonly property string nameError: {
        const n = nameField.text
        if (!isNew || n === "") return ""
        if (!/^[a-z0-9][a-z0-9-]{0,39}$/.test(n)) return qsTr("1–40 lowercase letters, digits and dashes")
        const mine = skills.find(s => s.name === n && s.source === "project")
        if (mine && !(open && open.name === n && open.source === "system")) return qsTr("The project already has /%1").arg(n)
        return ""
    }
    readonly property bool canSave: nameField.text !== "" && nameError === "" && descField.text.trim() !== ""
                                    && descField.text.length <= 1024 && bodyArea.text.trim() !== ""
    function save() {
        if (!canSave) return
        const name = nameField.text, pid = backend.projectId
        saving = true
        // the version this edit started from ("" for a new one): a change made meanwhile (an
        // agent's approved save, another app) is reported instead of overwritten
        const base = isNew || !open ? "" : (open.version || "")
        backend.request("PUT", url(name), { description: descField.text.trim(), arguments: argsField.text.trim(), body: bodyArea.text, base_version: base }, (e) => {
            if (pid !== backend.projectId) return
            saving = false
            if (e) { err = e; return }
            load()
            show({ name: name, source: "project" })
        })
    }
    // a fetched copy no longer shown is dropped on the server too
    function forgetImport(pid, i) { if (i && i.id) backend.request("DELETE", "/projects/" + pid + "/skill-imports/" + i.id, null, () => {}) }
    function startImport() { ++impReq; forgetImport(backend.projectId, imp); imp = null; fetching = false; err = ""; importField.text = ""; mode = "import"; importField.forceActiveFocus() }
    function fetchImport() {
        const link = importField.text.trim()
        if (link === "" || fetching || saving) return
        const pid = backend.projectId, r = ++impReq
        forgetImport(pid, imp) // (never Install the previous link's copy under this one)
        imp = null
        fetching = true; err = ""
        backend.request("POST", "/projects/" + pid + "/skill-imports", { url: link }, (e, res) => {
            if (r !== impReq || pid !== backend.projectId) { if (!e) forgetImport(pid, res); return }
            fetching = false
            if (e) { err = e; return }
            imp = res
        })
    }
    function dropImport() {
        if (saving) return // (installing: it's done or failed in a moment)
        ++impReq
        forgetImport(backend.projectId, imp)
        imp = null
        fetching = false
        mode = "list"
        err = ""
    }
    function utf8Size(s) { // bytes, as the server counts them
        let n = 0
        for (let i = 0; i < s.length; i++) {
            const c = s.charCodeAt(i)
            if (c < 0x80) n += 1
            else if (c < 0x800) n += 2
            else if (c >= 0xD800 && c < 0xDC00) { n += 4; i++ } // (a surrogate pair)
            else n += 3
        }
        return n
    }
    function installImport() {
        if (!imp || saving) return
        const name = imp.name, pid = backend.projectId
        saving = true
        backend.request("POST", "/projects/" + pid + "/skill-imports/" + imp.id + "/install", null, (e) => {
            saving = false
            if (pid !== backend.projectId) return
            if (e) { err = e; return }
            imp = null
            load()
            show({ name: name, source: "project" })
        })
    }
    function remove() {
        backend.request("DELETE", url(open.name), null, (e) => {
            if (e) { err = e; return }
            open = null
            mode = "list"
            load()
        })
    }

    readonly property string pid: backend.projectId
    onPidChanged: { ++gen; ++listGen; ++impReq; imp = null; fetching = false; open = null; mode = "list"; skills = []; if (visible) load() }
    onVisibleChanged: if (visible) load()
    Connections {
        target: backend
        function onSkillsChanged() {
            if (!se.visible) return
            se.load()
            if (se.mode === "view" && se.open) se.show(se.open)
        }
    }

    // ---- list ----
    Item {
        anchors.fill: parent
        opacity: se.mode === "list" ? 1 : 0
        visible: se.mode === "list" || opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        transform: Translate { x: se.mode === "list" ? 0 : -24; Behavior on x { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            ListView {
                id: slist
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                Layout.topMargin: 8
                Layout.bottomMargin: 8
                model: KeyedModel { key: "name"; rows: se.rows } // (keyed: the rows stay when a skill is saved)
                delegate: Rectangle {
                    id: srow
                    required property var modelData
                    width: slist.width
                    height: modelData.fold ? 40 : 56
                    color: sh.hovered ? Ui.lit : "transparent"
                    opacity: modelData.shadowed ? 0.55 : 1
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    RowLayout {
                        visible: !srow.modelData.fold
                        anchors.fill: parent
                        anchors.leftMargin: 20
                        anchors.rightMargin: 20
                        spacing: 12
                        Rectangle {
                            implicitWidth: 32; implicitHeight: 32
                            radius: Math.max(Ui.smallRadius, 9)
                            color: srow.modelData.source === "project" ? Qt.rgba(Ui.ok.r, Ui.ok.g, Ui.ok.b, 0.14) : Ui.accentSoft
                            Icon {
                                anchors.centerIn: parent
                                name: srow.modelData.source === "project" ? "notebook-pen" : "wand-sparkles"
                                size: 15
                                color: srow.modelData.source === "project" ? Ui.ok : Ui.accent
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Text {
                                    textFormat: Text.PlainText
                                    text: "/" + srow.modelData.name
                                    color: Ui.strong
                                    font.family: Ui.mono
                                    font.pixelSize: Ui.fontBody
                                    font.weight: Font.DemiBold
                                    font.strikeout: !!srow.modelData.shadowed
                                }
                                Chip {
                                    implicitHeight: 18
                                    text: srow.modelData.source === "project" ? (srow.modelData.overrides ? qsTr("project · replaces built-in") : qsTr("project"))
                                                                               : srow.modelData.shadowed ? qsTr("built-in · replaced") : qsTr("built-in")
                                    tint: srow.modelData.source === "project" ? Ui.ok : Ui.muted
                                }
                                Chip {
                                    implicitHeight: 18
                                    visible: (srow.modelData.files || []).length > 0
                                    icon: "folder"
                                    text: ((srow.modelData.files || []).length === 1 ? qsTr("1 file") : qsTr("%1 files").arg((srow.modelData.files || []).length))
                                    tint: Ui.muted
                                }
                                Item { Layout.fillWidth: true }
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: srow.modelData.description
                                color: Ui.secondary
                                font.pixelSize: Ui.fontSmall + 1
                                elide: Text.ElideRight
                            }
                        }
                        Icon { name: "chevron-right"; size: 14; color: sh.hovered ? Ui.text : Ui.muted }
                    }
                    HoverHandler { id: sh; cursorShape: Qt.PointingHandCursor }
                    function act() { if (modelData.fold) se.builtinsOpen = !se.builtinsOpen; else se.show(modelData) }
                    TapHandler { onTapped: srow.act() }
                    KeyPress { onPressed: srow.act() }
                    Rectangle { // the built-ins' fold
                        objectName: "skillsBuiltinFold"
                        visible: !!srow.modelData.fold
                        anchors.fill: parent
                        color: "transparent"
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 20
                            anchors.rightMargin: 20
                            spacing: 8
                            Icon { name: se.builtinsOpen ? "chevron-down" : "chevron-right"; size: 14; color: Ui.muted }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: qsTr("Built in · %1").arg(srow.modelData.count)
                                color: Ui.text
                                font.pixelSize: Ui.fontBody
                                font.weight: Font.Medium
                            }
                        }
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.bottomMargin: 8
                visible: se.err !== "" && se.mode === "list"
                text: se.err
                color: Ui.bad
                font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
            ModalFooter {
                main: PrimaryButton { text: qsTr("New skill"); icon: "plus"; onClicked: se.create() }
                side: PrimaryButton {
                    objectName: "importSkillButton"
                    text: qsTr("Import from GitHub")
                    icon: "download"
                    quiet: true
                    onClicked: se.startImport()
                }
            }
        }
        Text {
            visible: se.query.trim() !== "" && se.rows.length === 0
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -30
            textFormat: Text.PlainText
            text: qsTr("No skill matches.")
            color: Ui.secondary
            font.pixelSize: Ui.fontBody
        }
    }

    // ---- one skill ----
    Item {
        id: view
        anchors.fill: parent
        opacity: se.mode === "view" ? 1 : 0
        visible: se.mode === "view" || opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        transform: Translate { x: se.mode === "view" ? 0 : se.mode === "list" ? 24 : -24; Behavior on x { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
        readonly property var s: se.open || ({})
        readonly property bool system: s.source === "system"
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 56
                Layout.leftMargin: 14
                Layout.rightMargin: 12
                spacing: 6
                IconButton { icon: "chevron-left"; tip: qsTr("All skills"); onClicked: { se.mode = "list"; se.err = "" } }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: "/" + (view.s.name || "")
                    color: Ui.strong
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontLarge
                    font.weight: Font.Bold
                    elide: Text.ElideRight
                }
                IconButton { icon: "play"; tip: qsTr("Use in the chat"); onClicked: se.useSkill(view.s.name) }
                IconButton { icon: "pencil"; tip: qsTr("Edit"); visible: !view.system; onClicked: se.edit(false) }
                ConfirmButton {
                    visible: !view.system
                    text: qsTr("Delete")
                    confirmText: view.s.overrides ? qsTr("Delete? The built-in returns") : qsTr("Delete?")
                    implicitHeight: 28
                    onConfirmed: se.remove()
                }
                PrimaryButton {
                    visible: view.system
                    text: view.s.shadowed ? qsTr("Edit the project's copy") : qsTr("Copy to project")
                    icon: view.s.shadowed ? "pencil" : "copy"
                    quiet: true
                    implicitHeight: 28
                    onClicked: view.s.shadowed ? se.show({ name: view.s.name, source: "project" }) : se.edit(true)
                }
                CloseButton { objectName: "skillClose"; onClicked: se.closed() }
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line }
            ColumnLayout {
                id: viewHead
                Layout.fillWidth: true
                Layout.margins: 20
                Layout.bottomMargin: 6
                spacing: 8
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: view.s.description || ""
                    color: Ui.text
                    font.pixelSize: Ui.fontBody
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 6
                    readonly property var s: view.s
                    Chip { implicitHeight: 18; text: parent.s.source === "system" ? qsTr("built-in, read-only") : qsTr("project"); tint: parent.s.source === "system" ? Ui.muted : Ui.ok }
                    Chip { implicitHeight: 18; visible: !!parent.s.overrides; text: qsTr("replaces the built-in"); tint: Ui.warn }
                    Chip { implicitHeight: 18; visible: !!parent.s.shadowed; text: qsTr("replaced by the project's"); tint: Ui.warn }
                    Chip { implicitHeight: 18; visible: !!parent.s.arguments; text: qsTr("arguments: %1").arg(parent.s.arguments || ""); tint: Ui.muted }
                    Chip {
                        implicitHeight: 18
                        objectName: "skillOriginLink"
                        visible: !!parent.s.origin
                        icon: "link"
                        text: qsTr("from GitHub") + (parent.s.adapted ? qsTr(" · adapted") : "")
                        tint: Ui.accent
                        clickable: se.originUrl(parent.s.origin) !== ""
                        tip: (parent.s.adapted ? qsTr("Imported from %1, and changed since. Open the original on GitHub") : qsTr("Imported from %1. Open it on GitHub")).arg(parent.s.origin || "")
                        onClicked: backend.openLink(se.originUrl(parent.s.origin))
                    }
                    CopyButton { // (the long source folds into the chip; its full link copies from here)
                        objectName: "skillOriginCopy"
                        visible: !!parent.s.origin
                        height: 18; iconSize: 12
                        text: se.originUrl(parent.s.origin) || parent.s.origin || ""
                        word: qsTr("Copy the source's link")
                    }
                    Chip {
                        implicitHeight: 18
                        visible: parent.s.source === "project" && !!parent.s.updated_by
                        text: parent.s.updated_by === "user" ? qsTr("last changed by you") : qsTr("last changed by an agent (%1), with your approval").arg(parent.s.updated_by || "")
                        tint: Ui.muted
                    }
                }
            }
            ScrollView {
                id: viewScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                Column {
                    id: viewBody
                    width: viewScroll.availableWidth
                    SkillFileList { // (in the scroll: a long list doesn't push the instructions away)
                        objectName: "skillViewFiles"
                        x: 20
                        width: parent.width - 40
                        files: view.s.files || []
                        onOpened: (path) => viewer.showFrom(se.url(view.s.name) + "/files/" + path.split("/").map(encodeURIComponent).join("/"), view.s.name + "/" + path)
                    }
                    Item { width: 1; height: 6; visible: (view.s.files || []).length > 0 }
                    TextEdit {
                        width: parent.width
                        padding: 20
                        topPadding: 6
                        text: (theme.accent, markdown.revision, markdown.render(se.open ? se.open.body : "", Ui.fontBody))
                        textFormat: TextEdit.RichText
                        color: Ui.text
                        font.pixelSize: Ui.fontBody
                        wrapMode: Text.Wrap
                        readOnly: true
                        selectByMouse: true
                        selectionColor: Ui.selection
                        onLinkActivated: (link) => backend.openLink(link)
                        LinkCursor {}
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                Layout.margins: 20
                visible: se.err !== "" && se.mode === "view"
                text: se.err
                color: Ui.bad
                font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
        }
    }

    // ---- create or edit ----
    Item {
        anchors.fill: parent
        opacity: se.mode === "edit" ? 1 : 0
        visible: se.mode === "edit" || opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        transform: Translate { x: se.mode === "edit" ? 0 : 24; Behavior on x { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            anchors.topMargin: 0
            anchors.bottomMargin: 60 + 20
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 56
                Layout.maximumHeight: 56
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: !se.isNew ? qsTr("Edit /%1").arg(nameField.text) : se.open ? qsTr("Copy /%1 to the project").arg(se.open.name) : qsTr("New skill")
                    color: Ui.strong
                    font.pixelSize: Ui.fontLarge
                    font.weight: Font.Bold
                    elide: Text.ElideRight
                }
            }
            Text {
                Layout.fillWidth: true
                visible: se.isNew && !!se.open
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Keep the name to replace the built-in skill in this project, or pick a new one for a skill of your own.")
                color: Ui.secondary
                font.pixelSize: Ui.fontSmall
            }
            FieldLabel { text: qsTr("Name") }
            Field {
                id: nameField
                Layout.fillWidth: true
                enabled: se.isNew
                placeholderText: "release-notes"
                font.family: Ui.mono
                validator: RegularExpressionValidator { regularExpression: /[a-z0-9-]{0,40}/ }
            }
            Text {
                visible: se.nameError !== ""
                text: se.nameError
                color: Ui.bad
                font.pixelSize: Ui.fontSmall
                textFormat: Text.PlainText
            }
            FieldLabel { text: qsTr("Description") }
            Field {
                id: descField
                Layout.fillWidth: true
                maximumLength: 1024
                placeholderText: qsTr("What it does and when to use it: agents choose skills by this line")
            }
            Text {
                Layout.alignment: Qt.AlignRight
                text: qsTr("%1/1024").arg(descField.text.length)
                color: descField.text.length > 180 ? Ui.warn : Ui.secondary
                font.pixelSize: Ui.fontSmall - 1
                textFormat: Text.PlainText
            }
            FieldLabel { text: qsTr("Arguments (optional)") }
            Field {
                id: argsField
                Layout.fillWidth: true
                maximumLength: 100
                placeholderText: qsTr("What may follow /name, e.g. a version number")
            }
            FieldLabel { text: qsTr("Instructions") }
            CodeArea {
                id: bodyArea
                Layout.fillWidth: true
                Layout.fillHeight: true
                maxHeight: 100000
                wrapMode: TextEdit.Wrap
                placeholder: qsTr("Markdown: the steps, what to check, what to deliver")
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Plain text agents follow like your own words. Never put secrets here; refer to them by name.")
                color: Ui.secondary
                font.pixelSize: Ui.fontSmall
            }
            Text {
                Layout.fillWidth: true
                visible: se.err !== "" && se.mode === "edit"
                text: se.err
                color: Ui.bad
                font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
        }
        Rectangle { y: 56; width: parent.width; height: 1; color: Ui.line }
        ModalFooter {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: implicitHeight
            main: [
                PrimaryButton { text: qsTr("Cancel"); quiet: true; enabled: !se.saving; onClicked: { se.mode = se.open ? "view" : "list"; se.err = "" } },
                PrimaryButton { text: qsTr("Save"); enabled: se.canSave; busy: se.saving; onClicked: se.save() }
            ]
        }
    }
    // "github.com/o/r/path@sha" → "o/r/path @ abc1234", and its page
    function originText(o) {
        const m = /^github\.com\/(.+)@([0-9a-f]{7})[0-9a-f]{33}$/.exec(o)
        return m ? m[1] + " @ " + m[2] : o
    }
    function originUrl(o) {
        const m = /^github\.com\/([^/]+)\/([^/]+?)(?:\/(.+))?@([0-9a-f]{40})$/.exec(o || "")
        return m ? "https://github.com/" + m[1] + "/" + m[2] + "/tree/" + m[4] + (m[3] ? "/" + m[3].split("/").map(encodeURIComponent).join("/") : "") : ""
    }
    SkillFileViewer { id: viewer }

    // ---- import from GitHub: only the skill's folder, looked at before installing ----
    Item {
        anchors.fill: parent
        opacity: se.mode === "import" ? 1 : 0
        visible: se.mode === "import" || opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        transform: Translate { x: se.mode === "import" ? 0 : 24; Behavior on x { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 56
                Layout.leftMargin: 20
                Layout.rightMargin: 12
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: qsTr("Import a skill from GitHub")
                    color: Ui.strong
                    font.pixelSize: Ui.fontLarge
                    font.weight: Font.Bold
                }
                CloseButton { objectName: "importClose"; visible: !se.saving; onClicked: { se.dropImport(); se.closed() } }
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line }
            Flickable {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentHeight: icol.implicitHeight + 40
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ColumnLayout {
                    id: icol
                    x: 20; y: 20
                    width: parent.width - 40
                    spacing: 12
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: qsTr("Paste the link to the skill's folder (or its SKILL.md). Only that folder is fetched, at its current commit; you see every file before installing it.")
                        color: Ui.secondary
                        font.pixelSize: Ui.fontSmall + 1
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Field {
                            id: importField
                            objectName: "importUrl"
                            Layout.fillWidth: true
                            placeholderText: "https://github.com/owner/repo/tree/main/skills/name"
                            onAccepted: se.fetchImport()
                        }
                        PrimaryButton {
                            objectName: "importFetch"
                            text: se.fetching ? qsTr("Fetching…") : qsTr("Fetch")
                            busy: se.fetching
                            quiet: !!se.imp // (Install is the one to press then)
                            enabled: importField.text.trim() !== "" && !se.fetching
                            onClicked: se.fetchImport()
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: se.err !== "" && se.mode === "import"
                        text: se.err
                        color: Ui.bad
                        font.pixelSize: Ui.fontSmall
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }
                    // what was fetched
                    Rectangle {
                        id: preview
                        objectName: "importPreview"
                        visible: !!se.imp
                        Layout.fillWidth: true
                        implicitHeight: pcol.implicitHeight + 24
                        radius: Math.max(Ui.radius, 10)
                        color: Ui.surface
                        border.color: Ui.line
                        readonly property var i: se.imp || ({})
                        ColumnLayout {
                            id: pcol
                            x: 12; y: 12
                            width: parent.width - 24
                            spacing: 8
                            RowLayout {
                                spacing: 8
                                SkillChip { name: preview.i.name || ""; prefix: "" }
                                Chip { implicitHeight: 18; visible: !!preview.i.exists; text: qsTr("replaces the project's"); tint: Ui.warn }
                                Chip { implicitHeight: 18; visible: !!preview.i.overrides; text: qsTr("replaces the built-in"); tint: Ui.warn }
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText // the repository's words
                                wrapMode: Text.Wrap
                                text: preview.i.description || ""
                                color: Ui.text
                                font.pixelSize: Ui.fontSmall + 1
                            }
                            Chip {
                                implicitHeight: 18
                                icon: "link"
                                text: se.originText(preview.i.origin || "")
                                tint: Ui.accent
                                clickable: true
                                tip: qsTr("Open this folder at this commit on GitHub")
                                onClicked: backend.openLink(preview.i.url)
                            }
                            SkillFindings {
                                objectName: "importFindings"
                                Layout.fillWidth: true
                                findings: preview.i.findings || []
                                more: Number(preview.i.findings_more) || 0
                                onOpened: (path) => viewer.showFrom("/projects/" + backend.projectId + "/skill-imports/" + se.imp.id + "/files/" + path.split("/").map(encodeURIComponent).join("/"), (se.imp.name || "") + "/" + path)
                            }
                            Rectangle { // scripts run in agents' containers
                                visible: !!preview.i.scripts
                                Layout.fillWidth: true
                                implicitHeight: warnText.implicitHeight + 14
                                radius: Math.max(Ui.smallRadius, 6)
                                color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.1)
                                border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.45)
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 7
                                    spacing: 7
                                    Icon { Layout.alignment: Qt.AlignTop; name: "triangle-alert"; size: 13; color: Ui.warn }
                                    Text {
                                        id: warnText
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        wrapMode: Text.Wrap
                                        text: qsTr("It has scripts. Agents can run them in their containers when the skill says to; read them first.")
                                        color: Ui.text
                                        font.pixelSize: Ui.fontSmall
                                    }
                                }
                            }
                            SkillFileList {
                                objectName: "importFiles"
                                Layout.fillWidth: true
                                files: [{ path: "SKILL.md", size: se.utf8Size(preview.i.raw || preview.i.body || ""), text: true }].concat(preview.i.files || [])
                                onOpened: (path) => viewer.showFrom("/projects/" + backend.projectId + "/skill-imports/" + se.imp.id + "/files/" + path.split("/").map(encodeURIComponent).join("/"), (se.imp.name || "") + "/" + path)
                            }
                            Text {
                                visible: (preview.i.skipped || []).length > 0
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                text: qsTr("Left out (hidden files): %1").arg((preview.i.skipped || []).join(", "))
                                color: Ui.secondary
                                font.pixelSize: Ui.fontSmall
                            }
                        }
                    }
                }
            }
            ModalFooter {
                id: importFoot
                main: [
                    PrimaryButton { text: qsTr("Cancel"); quiet: true; enabled: !se.saving; onClicked: se.dropImport() },
                    PrimaryButton {
                        objectName: "importInstall"
                        visible: !!se.imp
                        text: se.imp && se.imp.exists ? qsTr("Replace /%1").arg(se.imp.name) : qsTr("Install")
                        busy: se.saving
                        enabled: !se.saving
                        onClicked: se.installImport()
                    }
                ]
            }
        }
    }

    Shortcut { sequence: "Ctrl+S"; enabled: se.visible && se.mode === "edit" && !(se.Window.window && se.Window.window.saveKeyTaken); onActivated: se.save() }
}
