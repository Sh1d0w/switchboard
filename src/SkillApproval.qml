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
    // approving needs everything shown: all of the instructions, and an inbox import's details
    readonly property bool read: action === "skill_delete" || ((!bodyBox.tall || seenAll) && !(needsDetail && !detail))
    readonly property string action: meta.action || "skill_save"
    property string projectId: "" // the inbox item's project (the inbox spans projects)
    readonly property string pid: projectId || backend.projectId
    // an import as fetched (the inbox's copy names it only: its details come from the server)
    // (only while it waits for an answer: once answered the copy is gone, and the card says so)
    readonly property bool needsDetail: action === "skill_import" && meta.files === undefined && !!meta.import_id && pending
    property var detail: null
    property string detailErr: ""
    property int detailReq: 0
    readonly property var m: Object.assign({}, meta, detail || {})
    function fetchDetail() {
        detail = null; detailErr = ""
        if (!needsDetail || !pid) return
        const r = ++detailReq
        backend.request("GET", "/projects/" + pid + "/skill-imports/" + meta.import_id, null, (e, res) => {
            if (r !== card.detailReq) return
            if (e) card.detailErr = e; else card.detail = res
        })
    }
    onMetaChanged: fetchDetail()
    onPidChanged: fetchDetail()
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
    function has(list, p) { return !!list && Array.prototype.indexOf.call(list, p) >= 0 }
    // the files it changes: the event's list, or the inbox's path → content (with exec)
    readonly property var fileRows: {
        const f = m.files
        let rows = []
        if (f && typeof f === "object" && f.length !== undefined) rows = Array.prototype.slice.call(f) // (the event's list: a sequence, not always an Array)
        else if (typeof f === "string" && f !== "") {
            let map = {}, exec = {}
            try { map = JSON.parse(f) || {}; exec = m.exec ? JSON.parse(m.exec) || {} : {} } catch (err) { return [] }
            rows = Object.keys(map).sort().map(p => ({ path: p, size: utf8Size(map[p]), exec: !!exec[p], text: true, removed: map[p] === "" }))
        }
        if (action !== "skill_import") return rows
        // an import the agent adapted: what it changed, and the original's files it left out
        rows = rows.map(r => Object.assign({}, r, { changed: has(m.changed, r.path) }))
        const gone = m.removed ? Array.prototype.slice.call(m.removed) : []
        return rows.concat(gone.map(p => ({ path: p, size: 0, text: true, removed: true })))
    }
    // the automatic checks: the event's list, or the inbox's JSON text
    readonly property var findingRows: {
        const f = m.findings
        if (f && typeof f === "object" && f.length !== undefined) return Array.prototype.slice.call(f)
        if (typeof f === "string" && f !== "") { try { return JSON.parse(f) || [] } catch (err) { return [] } }
        return null
    }
    readonly property bool adapted: action === "skill_import" && !!((m.changed && m.changed.length > 0) || (m.removed && m.removed.length > 0))
    readonly property bool scripts: !!m.scripts || fileRows.some(f => f.exec && !f.removed)
    readonly property string verb: action === "skill_import" ? (m.exists ? qsTr("The agent wants to replace a skill with one from GitHub") : qsTr("The agent wants to install a skill from GitHub"))
                                  : action === "skill_delete" ? qsTr("The agent wants to delete a skill")
                                  : m.exists ? qsTr("The agent wants to change a skill")
                                  : m.overrides ? qsTr("The agent wants to replace a built-in skill")
                                  : qsTr("The agent wants to add a skill")
    function openFile(path) {
        if (!pending) return // (the copy it would open is gone once answered)
        if (action === "skill_import") {
            viewer.showFrom("/projects/" + pid + "/skill-imports/" + m.import_id + "/files/" + path.split("/").map(encodeURIComponent).join("/"), (m.name || "") + "/" + path)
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
            maximumWidth: col.width
            elide: Text.ElideMiddle // (keeps the commit)
            icon: "link"
            text: (card.m.origin || "").replace(/^github\.com\//, "").replace(/@([0-9a-f]{7})[0-9a-f]*$/, " @ $1") + (card.adapted ? qsTr(" · adapted by the agent") : "")
            tint: Ui.accent
            clickable: !!card.m.url
            tip: text + "\n" + qsTr("Open this folder at this commit on GitHub")
            onClicked: backend.openLink(card.m.url)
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
            readonly property int n: Number(card.m.files) || 0 // (the event's number, the inbox's string)
            text: (n > 0 ? (n === 1 ? qsTr("Its one file goes too.") : qsTr("Its %1 files go too.").arg(n)) + " " : "")
                  + (card.m.restores === true || card.m.restores === "1" ? qsTr("The built-in skill of that name comes back.") : qsTr("Git on the server keeps its history."))
            color: Ui.text
            font.pixelSize: Ui.fontSmall + 1
        }
        RowLayout { // an inbox import whose details didn't load: nothing to approve yet
            visible: card.needsDetail && !card.detail
            Layout.fillWidth: true
            spacing: 8
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: card.detailErr !== "" ? qsTr("Couldn't load what it would install: %1").arg(card.detailErr) : qsTr("Loading what it would install…")
                color: card.detailErr !== "" ? Ui.bad : Ui.muted
                font.pixelSize: Ui.fontSmall
            }
            PrimaryButton { visible: card.detailErr !== ""; text: qsTr("Retry"); quiet: true; onClicked: card.fetchDetail() }
        }
        Rectangle { // the agent's own account of it: its opinion, apart from the automatic checks
            objectName: "skillReview"
            visible: card.action === "skill_import" && !!card.m.review
            Layout.fillWidth: true
            implicitHeight: revCol.implicitHeight + 16
            radius: Math.max(Ui.smallRadius, 6)
            color: Ui.sidebar
            border.color: Ui.line
            ColumnLayout {
                id: revCol
                x: 9; y: 8
                width: parent.width - 18
                spacing: 4
                RowLayout {
                    spacing: 6
                    Icon { name: "bot"; size: 13; color: Ui.muted }
                    Text { textFormat: Text.PlainText; text: qsTr("The agent's review (its own words)"); color: Ui.muted; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold }
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText // agent-written
                    wrapMode: Text.Wrap
                    text: card.m.review || ""
                    color: Ui.text
                    font.pixelSize: Ui.fontSmall + 1
                }
            }
        }
        SkillFindings {
            objectName: "approvalFindings"
            visible: card.action !== "skill_delete" && card.findingRows !== null
            Layout.fillWidth: true
            findings: card.findingRows || []
            more: Number(card.m.findings_more) || 0
            canOpen: card.pending
            onOpened: (path) => card.openFile(path)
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
                KeyPress { inset: false; corner: 12; onPressed: card.expanded = !card.expanded }
            }
        }
        SkillFileList {
            objectName: "approvalFiles"
            Layout.fillWidth: true
            visible: card.action !== "skill_delete" && card.fileRows.length > 0
            files: card.fileRows
            canOpen: card.pending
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
