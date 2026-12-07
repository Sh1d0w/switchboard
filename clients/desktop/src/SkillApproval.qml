import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// An agent asks to save a project skill (with any files), to install one from GitHub, or to
// delete one. Agents follow skills like the user's own words, so nothing changes until the
// user has read it here and approved: the instructions, every file (a text file opens), and
// whether it has scripts.
Rectangle {
    id: card
    property var meta: ({})
    property bool pending: false
    property string status: "pending"
    property bool expanded: false
    property bool seenAll: false // opened once: all of the instructions were shown
    onExpandedChanged: if (expanded) seenAll = true
    readonly property bool read: action === "skill_delete" || !bodyBox.tall || seenAll
    readonly property string action: meta.action || "skill_save"
    // an import as fetched (the inbox's copy names it only: its details come from the server)
    property var detail: null
    readonly property var m: Object.assign({}, meta, detail || {})
    onMetaChanged: {
        detail = null
        if (action === "skill_import" && !meta.files && meta.import_id && backend.projectId)
            backend.request("GET", "/projects/" + backend.projectId + "/skill-imports/" + meta.import_id, null, (e, r) => { if (!e) card.detail = r })
    }
    // the files it changes: the event's list, or the inbox's path → content (with exec)
    readonly property var fileRows: {
        const f = m.files
        if (f && typeof f === "object" && f.length !== undefined) return Array.prototype.slice.call(f) // (the event's list: a sequence, not always an Array)
        if (typeof f !== "string" || f === "") return []
        let map = {}, exec = {}
        try { map = JSON.parse(f) || {}; exec = m.exec ? JSON.parse(m.exec) || {} : {} } catch (err) { return [] }
        return Object.keys(map).sort().map(p => ({ path: p, size: map[p].length, exec: !!exec[p], text: true, removed: map[p] === "" }))
    }
    readonly property bool scripts: !!m.scripts || fileRows.some(f => f.exec && !f.removed)
    readonly property string verb: action === "skill_import" ? (m.exists ? qsTr("The agent wants to replace a skill with one from GitHub") : qsTr("The agent wants to install a skill from GitHub"))
                                  : action === "skill_delete" ? qsTr("The agent wants to delete a skill")
                                  : m.exists ? qsTr("The agent wants to change a skill")
                                  : m.overrides ? qsTr("The agent wants to replace a built-in skill")
                                  : qsTr("The agent wants to add a skill")
    function openFile(path) {
        if (action === "skill_import") {
            viewer.showFrom("/projects/" + backend.projectId + "/skill-imports/" + m.import_id + "/files/" + path.split("/").map(encodeURIComponent).join("/"), (m.name || "") + "/" + path)
            return
        }
        const it = backend.inbox.find(i => i.id === meta.id) // (the content the agent sent, as it will be saved)
        let files = {}
        try { files = JSON.parse(JSON.parse(it.body).files) || {} } catch (err) {}
        if (files[path] !== undefined) viewer.showText((m.name || "") + "/" + path, files[path])
    }
    SkillFileViewer { id: viewer }
    implicitHeight: col.implicitHeight + 28
    radius: Math.max(Ui.radius, 12)
    color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, pending ? 0.08 : 0.035)
    border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, pending ? 0.5 : 0.2)
    Behavior on color { ColorAnimation { duration: Ui.normal } }
    Behavior on border.color { ColorAnimation { duration: Ui.normal } }

    ColumnLayout {
        id: col
        x: 16; y: 14
        width: parent.width - 32
        spacing: 9
        RowLayout {
            spacing: 8
            Icon { name: card.action === "skill_delete" ? "trash-2" : card.action === "skill_import" ? "download" : "wand-sparkles"; size: 15; color: Ui.warn }
            Text {
                textFormat: Text.PlainText
                text: card.verb
                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            SkillChip { name: card.m.name || ""; prefix: "" }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText // agent-written
                text: card.m.description || ""
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                wrapMode: Text.Wrap
            }
        }
        Chip { // where an import comes from, at which commit
            visible: card.action === "skill_import" && !!card.m.origin
            implicitHeight: 18
            icon: "link"
            text: (card.m.origin || "").replace(/^github\.com\//, "").replace(/@([0-9a-f]{7})[0-9a-f]*$/, " @ $1")
            tint: Ui.accent
            clickable: !!card.m.url
            tip: qsTr("Open this folder at this commit on GitHub")
            onClicked: Qt.openUrlExternally(card.m.url)
        }
        Text {
            visible: !!card.m.reason
            Layout.fillWidth: true
            textFormat: Text.PlainText // agent-written
            wrapMode: Text.Wrap
            text: qsTr("Why: %1").arg(card.m.reason || "")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
        }
        Text { // a delete: what goes with it
            visible: card.action === "skill_delete"
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: (card.m.files > 0 ? (card.m.files === 1 ? qsTr("Its one file goes too.") : qsTr("Its %1 files go too.").arg(card.m.files)) + " " : "")
                  + (card.m.restores ? qsTr("The built-in skill of that name comes back.") : qsTr("Git on the server keeps its history."))
            color: Ui.text
            font.pixelSize: Ui.fontSmall + 1
        }
        Rectangle { // scripts run in agents' containers
            visible: card.scripts
            Layout.fillWidth: true
            implicitHeight: scriptWarn.implicitHeight + 14
            radius: Math.max(Ui.smallRadius, 6)
            color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.1)
            border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.45)
            RowLayout {
                anchors.fill: parent
                anchors.margins: 7
                spacing: 7
                Icon { Layout.alignment: Qt.AlignTop; name: "triangle-alert"; size: 13; color: Ui.warn }
                Text {
                    id: scriptWarn
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("It has scripts. Agents can run them in their containers when the skill says to; read them first.")
                    color: Ui.text
                    font.pixelSize: Ui.fontSmall
                }
            }
        }
        Text {
            visible: !!card.m.arguments
            textFormat: Text.PlainText
            text: qsTr("Arguments: %1").arg(card.m.arguments || "")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            Layout.fillWidth: true
            elide: Text.ElideRight
        }
        // the instructions, folded to a few lines until opened
        Rectangle {
            Layout.fillWidth: true
            visible: card.action !== "skill_delete"
            id: bodyBox
            readonly property real full: bodyText.implicitHeight + 20
            readonly property bool tall: full > 168
            implicitHeight: card.expanded || !tall ? full : 168
            radius: Math.max(Ui.smallRadius, 8)
            color: Ui.sidebar
            border.color: Ui.line
            clip: true
            Behavior on implicitHeight { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
            TextEdit {
                id: bodyText
                x: 12; y: 10
                width: parent.width - 24
                textFormat: TextEdit.PlainText // agent-written
                text: card.m.raw || card.m.body || "" // (an import's whole SKILL.md when it holds more: what agents read)
                readOnly: true
                selectByMouse: true
                selectionColor: Ui.selection
                wrapMode: TextEdit.Wrap
                color: Ui.text
                font.family: Ui.mono
                font.pixelSize: Ui.fontSmall + 1
            }
            Rectangle { // fade into the fold
                visible: parent.tall && !card.expanded
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 1
                height: 56
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.rgba(Ui.sidebar.r, Ui.sidebar.g, Ui.sidebar.b, 0) }
                    GradientStop { position: 1; color: Ui.sidebar }
                }
            }
            Rectangle {
                visible: parent.tall
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                width: moreRow.implicitWidth + 20; height: 24; radius: 12
                color: moreHover.hovered ? Ui.selection : Ui.surface
                border.color: Ui.line
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Row {
                    id: moreRow
                    anchors.centerIn: parent
                    spacing: 5
                    Icon { name: card.expanded ? "chevron-up" : "chevron-down"; size: 12; color: Ui.muted; anchors.verticalCenter: parent.verticalCenter }
                    Text { textFormat: Text.PlainText; text: card.expanded ? qsTr("Fold") : qsTr("Read all"); color: Ui.text; font.pixelSize: Ui.fontSmall }
                }
                HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: card.expanded = !card.expanded }
            }
        }
        SkillFileList {
            objectName: "approvalFiles"
            Layout.fillWidth: true
            visible: card.action !== "skill_delete" && card.fileRows.length > 0
            files: card.fileRows
            onOpened: (path) => card.openFile(path)
        }
        RowLayout {
            visible: card.pending
            spacing: 8
            PrimaryButton { // approving what was read: all of it
                objectName: "skillApprove"
                text: card.action === "skill_import" ? qsTr("Install skill") : card.action === "skill_delete" ? qsTr("Delete skill") : qsTr("Save skill")
                icon: card.action === "skill_delete" ? "trash-2" : "check"
                enabled: card.read
                onClicked: backend.answer(card.meta.id, "approve")
            }
            PrimaryButton { text: qsTr("Decline"); quiet: true; onClicked: backend.answer(card.meta.id, "deny") }
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 6
                textFormat: Text.PlainText
                text: card.action === "skill_delete" ? "" : card.read ? qsTr("Agents follow skills like your own instructions.") : qsTr("Read it all first (Read all): agents follow skills like your own instructions.")
                color: Ui.muted; font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
            }
        }
        Row {
            visible: !card.pending
            spacing: 6
            Icon {
                name: card.status === "approved" ? "check" : card.status === "declined" ? "x" : "circle-dot"
                size: 13
                color: card.status === "approved" ? Ui.ok : Ui.muted
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                textFormat: Text.PlainText
                text: card.status === "approved" ? (card.action === "skill_import" ? qsTr("Installed") : card.action === "skill_delete" ? qsTr("Deleted") : qsTr("Saved"))
                    : card.status === "declined" ? qsTr("Declined") : qsTr("Answered")
                color: card.status === "approved" ? Ui.ok : Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
        }
    }
}
