import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The project's skills: instructions agents load when a task matches one, or that the user
// runs with /name in the chat. Built-in skills ship with Switchboard and are read-only
// ("Copy to project" makes an editable copy that replaces it); the project's own are created,
// edited and deleted here, and git on the server keeps every version.
Item {
    id: se
    signal useSkill(string name) // put "/name " in the composer

    property var skills: []
    property string err: ""
    property int gen: 0
    // the open skill: {name, source, description, arguments, body, overrides, shadowed, updated_by}
    property var open: null
    property string mode: "list" // list | view | edit
    property bool isNew: false
    property bool saving: false

    function load() {
        if (!backend.projectId) return
        const g = ++gen
        backend.request("GET", "/projects/" + backend.projectId + "/skills", null, (e, r) => {
            if (g !== gen) return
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
                                    && descField.text.length <= 200 && bodyArea.text.trim() !== ""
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
    function remove() {
        backend.request("DELETE", url(open.name), null, (e) => {
            if (e) { err = e; return }
            open = null
            mode = "list"
            load()
        })
    }

    readonly property string pid: backend.projectId
    onPidChanged: { ++gen; open = null; mode = "list"; skills = []; if (visible) load() }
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
        visible: opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        transform: Translate { x: se.mode === "list" ? 0 : -24; Behavior on x { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            Text {
                Layout.fillWidth: true
                Layout.margins: 14
                Layout.bottomMargin: 8
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Instructions agents load when a task matches one. Run one yourself by starting a message with /name.")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
            ListView {
                id: slist
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: se.skills
                spacing: 2
                delegate: Rectangle {
                    id: srow
                    required property var modelData
                    width: slist.width
                    height: 62
                    color: sh.hovered ? Ui.selection : "transparent"
                    opacity: modelData.shadowed ? 0.55 : 1
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 12
                        spacing: 11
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
                                Item { Layout.fillWidth: true }
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: srow.modelData.description
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall + 1
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                        }
                        Icon { name: "chevron-right"; size: 14; color: sh.hovered ? Ui.text : Ui.muted }
                    }
                    HoverHandler { id: sh; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: se.show(srow.modelData) }
                }
            }
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 14
                visible: se.err !== "" && se.mode === "list"
                text: se.err
                color: Ui.bad
                font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
            PrimaryButton {
                Layout.margins: 14
                text: qsTr("New skill")
                icon: "plus"
                quiet: true
                onClicked: se.create()
            }
        }
    }

    // ---- one skill ----
    Item {
        id: view
        anchors.fill: parent
        opacity: se.mode === "view" ? 1 : 0
        visible: opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        transform: Translate { x: se.mode === "view" ? 0 : se.mode === "list" ? 24 : -24; Behavior on x { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
        readonly property var s: se.open || ({})
        readonly property bool system: s.source === "system"
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 8
                Layout.leftMargin: 6
                spacing: 4
                IconButton { icon: "chevron-left"; tip: qsTr("All skills"); onClicked: { se.mode = "list"; se.err = "" } }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: "/" + (view.s.name || "")
                    color: Ui.strong
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.DemiBold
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
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: 16
                Layout.bottomMargin: 6
                spacing: 6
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
                TextEdit {
                    width: parent.width
                    padding: 16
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
            Text {
                Layout.fillWidth: true
                Layout.margins: 14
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
        visible: opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        transform: Translate { x: se.mode === "edit" ? 0 : 24; Behavior on x { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                IconButton { icon: "chevron-left"; tip: qsTr("Cancel"); onClicked: { se.mode = se.open ? "view" : "list"; se.err = "" } }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: !se.isNew ? qsTr("Edit /%1").arg(nameField.text) : se.open ? qsTr("Copy /%1 to the project").arg(se.open.name) : qsTr("New skill")
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
            }
            Text {
                Layout.fillWidth: true
                visible: se.isNew && !!se.open
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Keep the name to replace the built-in skill in this project, or pick a new one for a skill of your own.")
                color: Ui.muted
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
                maximumLength: 200
                placeholderText: qsTr("What it does and when to use it: agents choose skills by this line")
            }
            Text {
                Layout.alignment: Qt.AlignRight
                text: qsTr("%1/200").arg(descField.text.length)
                color: descField.text.length > 180 ? Ui.warn : Ui.muted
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
                color: Ui.muted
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
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true }
                PrimaryButton { text: qsTr("Cancel"); quiet: true; onClicked: { se.mode = se.open ? "view" : "list"; se.err = "" } }
                PrimaryButton { text: qsTr("Save"); enabled: se.canSave; busy: se.saving; onClicked: se.save() }
            }
        }
    }
    Shortcut { sequence: "Ctrl+S"; enabled: se.visible && se.mode === "edit" && !(se.Window.window && se.Window.window.saveKeyTaken); onActivated: se.save() }
}
