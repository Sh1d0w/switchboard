import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The open artifact, in the large view over the window (ArtifactViewer): read it, step through
// versions, edit and save, delete it. Markdown renders natively; HTML, mermaid diagrams and
// plans (the page the server builds for one) render in the preview sandbox (SandboxView), with
// their source a click away; code shows as source.
Rectangle {
    id: panel
    property bool fullWindow: false // the large view fills the window (ArtifactViewer binds it)
    signal dismissRequested()      // the large view's close button
    signal fullWindowRequested()   // the large view's "fill the window" (the design canvas)
    property bool deleteArmed: false // the first click on delete: the second deletes
    property bool deleting: false
    readonly property var a: backend.artifact
    readonly property bool hasArtifact: a.id !== undefined
    property bool editing: false
    property bool showSource: false
    property string pendingLink: "" // a link the preview asked to open, waiting for the user
    // a plan shows as the page the server builds for it (sections, tables, flows): an older
    // server sends none, and the plan renders natively as before
    readonly property bool planPage: a.kind === "plan" && !!a.page
    readonly property bool previewable: a.kind === "html" || a.kind === "mermaid" || planPage
    property bool saving: false
    property string editingId: ""  // the artifact being edited
    property int baseVersion: 0    // the version the edit started from (conflict check)
    // A design canvas (an HTML page that says so over the sb-canvas bridge): its Feedback
    // panel. The page reports what is picked; everything sent is written in the app.
    property bool canvas: false
    property var canvasBoards: []
    property bool feedbackOpen: false
    property string canvasOf: ""   // the artifact the notes belong to
    property var keepPicked: []    // regions to pick again once a reloaded page is ready
    readonly property bool feedbackDirty: feedback.dirty
    color: Ui.sidebar
    clip: true
    onVisibleChanged: if (!visible) { showSource = false; pendingLink = ""; deleteArmed = false }

    // A different artifact (or none) leaves edit mode, so its text can never be saved
    // into another artifact.
    onAChanged: {
        pageGone()
        if (canvasOf !== (a.id || "")) { // another artifact: its notes don't carry over
            canvasOf = a.id || ""
            keepPicked = []
            feedback.reset()
            feedbackOpen = false
        }
        pendingLink = ""
        deleteArmed = false
        if (editing && a.id !== editingId) {
            editing = false
            saving = false
        }
    }
    // The editor holds the text only while editing: a large page (a design canvas is ~600 KB)
    // kept in a hidden TextArea froze the window for seconds on every open.
    onEditingChanged: if (!editing) editor.text = ""

    Connections {
        target: backend
        function onArtifactSaved(version) { panel.saving = false; panel.editing = false }
        function onArtifactSaveFailed(error, latest) {
            panel.saving = false
            if (latest > panel.baseVersion) {
                panel.baseVersion = latest
                toastHint.show(qsTr("The agent saved v%1 while you were editing. Your text is kept: save again to keep yours.").arg(latest))
            } else {
                toastHint.show(qsTr("Not saved: %1").arg(error))
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: panel.hasArtifact

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 52
            color: "transparent"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 8
                spacing: 6
                Column {
                    Layout.fillWidth: true
                    Text { textFormat: Text.PlainText; width: parent.width; text: panel.a.title || ""; color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold; elide: Text.ElideRight }
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("%1 · edited by %2").arg(panel.canvas ? qsTr("Design canvas") : (panel.a.kind || "")).arg(panel.a.author === "user" ? qsTr("you") : (backend.threadRow(panel.a.author || "").title || qsTr("an agent")))
                        color: Ui.muted; font.pixelSize: Ui.fontSmall
                    }
                }
                IconButton { // the canvas's Feedback panel
                    objectName: "canvasFeedbackToggle"
                    icon: "message-square-text"
                    visible: panel.canvas && !panel.showSource && !panel.editing
                    active: panel.feedbackOpen
                    tip: panel.feedbackOpen ? qsTr("Hide feedback (Ctrl+.)") : qsTr("Feedback (Ctrl+.)")
                    onClicked: panel.feedbackOpen = !panel.feedbackOpen
                    Rectangle { // picked regions, while the panel is closed
                        visible: !panel.feedbackOpen && feedback.regions.length > 0
                        anchors { right: parent.right; top: parent.top; rightMargin: 2; topMargin: 2 }
                        width: 14; height: 14; radius: 7
                        color: Ui.accent
                        Text { anchors.centerIn: parent; textFormat: Text.PlainText; text: feedback.regions.length; color: Ui.accentText; font.pixelSize: 9; font.weight: Font.Bold }
                    }
                }
                IconButton {
                    icon: "code"
                    visible: panel.previewable && !panel.editing
                    active: panel.showSource
                    tip: panel.showSource ? qsTr("Show the preview") : qsTr("Show the source")
                    onClicked: panel.showSource = !panel.showSource
                }
                IconButton { icon: "chevron-left"; tip: qsTr("Older version"); visible: !panel.editing && !panel.deleteArmed; enabled: (panel.a.version || 1) > 1; opacity: enabled ? 1 : 0.3; onClicked: backend.openArtifact(panel.a.id, panel.a.version - 1) }
                Text { textFormat: Text.PlainText; visible: !panel.deleteArmed; text: "v" + (panel.a.version || 1) + (panel.a.version < panel.a.latest ? " / " + panel.a.latest : ""); color: Ui.text; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                IconButton { icon: "chevron-right"; tip: qsTr("Newer version"); visible: !panel.editing && !panel.deleteArmed; enabled: panel.a.version < panel.a.latest; opacity: enabled ? 1 : 0.3; onClicked: backend.openArtifact(panel.a.id, panel.a.version + 1) }
                IconButton {
                    objectName: "artifactDelete"
                    icon: "trash-2"
                    visible: !panel.editing && !panel.deleteArmed
                    hoverTint: Ui.bad
                    tip: qsTr("Delete this artifact")
                    onClicked: { panel.deleteArmed = true; disarm.restart() }
                }
                PrimaryButton { // the second click deletes it, with all its versions
                    objectName: "artifactDeleteConfirm"
                    visible: panel.deleteArmed && !panel.editing
                    text: qsTr("Delete for good")
                    tone: Ui.bad
                    busy: panel.deleting
                    onClicked: panel.remove()
                    Timer { id: disarm; interval: 3500; onTriggered: panel.deleteArmed = false }
                }
                IconButton { // leave an edit without saving: the text goes back to the version shown
                    objectName: "artifactDiscard"
                    icon: "x"
                    visible: panel.editing && !panel.saving
                    tip: qsTr("Discard your changes")
                    onClicked: panel.editing = false
                }
                IconButton {
                    visible: !panel.deleteArmed
                    icon: panel.saving ? "loader" : panel.editing ? "check" : "pencil"
                    tip: panel.editing ? qsTr("Save (Ctrl+S)") : qsTr("Edit")
                    active: panel.editing
                    onClicked: panel.toggleEdit()
                }
                IconButton { // the large view fills the whole window: room for a design canvas
                    objectName: "artifactFullWindow"
                    icon: "app-window"
                    visible: !panel.editing && !panel.deleteArmed
                    active: panel.fullWindow
                    tip: panel.fullWindow ? qsTr("Back to the large view") : qsTr("Full window")
                    onClicked: panel.fullWindowRequested()
                }
                CloseButton { // the modal's close: the artifact goes with it
                    objectName: "artifactClose"
                    visible: !panel.editing
                    onClicked: panel.dismissRequested()
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line }
        }

        // preview (HTML, diagrams): created only while shown
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: pageLoader.active
            spacing: 0
            Loader {
                id: pageLoader
                objectName: "artifactPage"
                Layout.fillWidth: true
                Layout.fillHeight: true
                active: panel.previewable && !panel.showSource && !panel.editing && panel.visible
                visible: active
                onItemChanged: panel.pageGone()
                sourceComponent: SandboxView {
                    kind: panel.planPage ? "html" : panel.a.kind
                    source: (panel.planPage ? panel.a.page : panel.a.content) || ""
                    onLinkRequested: (url) => { if (/^artifact:/i.test(url)) backend.openLink(url); else panel.pendingLink = url }
                    onJavaScriptConsoleMessage: (level, message, line, sourceId) => panel.bridge(message)
                }
            }
            CanvasFeedback {
                id: feedback
                objectName: "canvasFeedback"
                Layout.fillHeight: true
                Layout.preferredWidth: implicitWidth
                visible: panel.canvas && panel.feedbackOpen
                boards: panel.canvasBoards
                targetId: panel.target().id
                targetTitle: panel.target().title
                onFocusRegion: (id) => panel.page("focus", id)
                onRemoveRegion: (id) => panel.page("deselect", id)
                onClearAll: { panel.page("clear"); feedback.reset() }
                onSendRequested: panel.sendFeedback()
                onOpenChat: (id) => { backend.selectThread(id); panel.dismissRequested() }
            }
        }

        Rectangle { // the preview never opens links itself: the user sees the address first
            Layout.fillWidth: true
            implicitHeight: linkRow.implicitHeight + 16
            visible: panel.pendingLink !== ""
            color: Ui.surface
            Rectangle { width: parent.width; height: 1; color: Ui.line }
            RowLayout {
                id: linkRow
                anchors.fill: parent
                anchors.margins: 8
                anchors.leftMargin: 14
                spacing: 8
                Column {
                    Layout.fillWidth: true
                    Text { textFormat: Text.PlainText; text: qsTr("The page wants to open:"); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                    Text { width: parent.width; text: panel.pendingLink; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono; elide: Text.ElideMiddle; textFormat: Text.PlainText }
                }
                PrimaryButton { text: qsTr("Open in browser"); onClicked: { backend.openLink(panel.pendingLink); panel.pendingLink = "" } }
                IconButton { icon: "x"; tip: qsTr("Ignore"); onClicked: panel.pendingLink = "" }
            }
        }

        // read view (its scroll bar stays in sight while there's more than fits)
        ScrollView {
            id: readView
            objectName: "artifactRead"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !panel.editing && !(panel.previewable && !panel.showSource)
            contentWidth: availableWidth
            ScrollBar.vertical: ScrollBar {
                id: readBar
                parent: readView
                x: readView.width - width - 2
                y: 4
                height: readView.height - 8
                policy: readView.contentHeight > readView.availableHeight ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
                contentItem: Rectangle {
                    implicitWidth: 6
                    radius: 3
                    color: Qt.rgba(Ui.text.r, Ui.text.g, Ui.text.b, readBar.pressed ? 0.55 : readBar.hovered ? 0.42 : 0.28)
                }
            }
            TextEdit {
                objectName: "artifactReadText"
                // (a column that stays readable on a wide screen)
                width: Math.min(parent.width, 980)
                x: (parent.width - width) / 2
                padding: 28
                // (only while shown: hidden, it was laid out for nothing, as a plan's is behind its
                // page. Kept while an edit hides what showed, the read view or the source, so its
                // place is kept.)
                readonly property bool kept: readView.visible || ((panel.a.kind === "markdown" || panel.a.kind === "plan") && panel.editing && (!panel.previewable || panel.showSource))
                text: !kept ? "" : (panel.a.kind === "markdown" || panel.a.kind === "plan") ? (theme.accent, markdown.revision, markdown.render(panel.a.content || "", Ui.fontBody)) : (panel.a.content || "")
                textFormat: (panel.a.kind === "markdown" || panel.a.kind === "plan") ? TextEdit.RichText : TextEdit.PlainText
                font.family: (panel.a.kind === "markdown" || panel.a.kind === "plan") ? Qt.application.font.family : Ui.mono
                font.pixelSize: Ui.fontBody
                color: Ui.text
                wrapMode: Text.Wrap
                readOnly: true
                selectByMouse: true
                selectionColor: Ui.selection
                onLinkActivated: (link) => backend.openLink(link)
                LinkCursor {}
            }
        }

        // edit view
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: panel.editing
            TextArea {
                id: editor
                objectName: "artifactEditor"
                padding: 18
                font.family: Ui.mono
                font.pixelSize: Ui.fontBody
                color: Ui.strong
                wrapMode: TextEdit.Wrap
                background: Rectangle { color: Ui.bg }
                selectionColor: Ui.selection
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 34
            visible: panel.a.version < panel.a.latest && !panel.editing
            color: Ui.accentSoft
            Text { textFormat: Text.PlainText; anchors.centerIn: parent; text: qsTr("Viewing an older version — newest is v%1").arg(panel.a.latest); color: Ui.accent; font.pixelSize: Ui.fontSmall }
            TapHandler { onTapped: backend.openArtifact(panel.a.id) }
        }
    }

    Shortcut { sequence: "Ctrl+."; enabled: panel.canvas && panel.visible && !panel.editing; onActivated: panel.feedbackOpen = !panel.feedbackOpen }
    Shortcut { sequences: ["Ctrl+Return", "Ctrl+Enter"]; enabled: feedback.visible && feedback.canSend; onActivated: panel.sendFeedback() }
    Shortcut { sequence: "Ctrl+S"; enabled: panel.editing && panel.visible && !(panel.Window.window && panel.Window.window.saveKeyTaken); onActivated: panel.toggleEdit() }

    Toast { id: toastHint }

    // Deletes the artifact for good, with all its versions (as the Artifacts browser does); the
    // server's artifacts_deleted event closes it everywhere.
    function remove() {
        if (deleting || !hasArtifact) return
        deleting = true
        const id = a.id
        backend.request("POST", "/projects/" + backend.projectId + "/artifacts/delete", { ids: [id] }, (err) => {
            panel.deleting = false
            panel.deleteArmed = false
            if (err) { toastHint.show(qsTr("Couldn't delete: %1").arg(err)); return }
            if (backend.artifact.id === id) backend.closeArtifact()
        })
    }

    // ---- the design canvas bridge ----
    // The page's console lines "sb-canvas {json}": {t:"ready", v, boards} once it's up, then
    // {t:"sel", regions} on every change. It's the page's word, so it's checked and only
    // shown: ids like A1, short labels, nothing that is sent on its own.
    function bridge(message) {
        if (typeof message !== "string" || !message.startsWith("sb-canvas ") || a.kind !== "html" || message.length > 20000)
            return
        let m
        try { m = JSON.parse(message.slice(10)) } catch (e) { return }
        if (!m || typeof m !== "object")
            return
        const idOk = (x) => typeof x === "string" && /^[A-Z][0-9]{1,3}$/.test(x)
        const short = (x, n) => typeof x === "string" ? x.slice(0, n) : ""
        if (m.t === "ready") {
            canvasBoards = (Array.isArray(m.boards) ? m.boards : []).slice(0, 26)
                .filter(b => b && typeof b.id === "string" && /^[A-Z]$/.test(b.id))
                .map(b => ({ id: b.id, title: short(b.title, 60) || b.id }))
            canvas = true
            page("hosted")
            if (keepPicked.length)
                page("select", keepPicked)
        } else if (m.t === "sel" && canvas) {
            const before = feedback.regions.map(r => r.id)
            const regions = (Array.isArray(m.regions) ? m.regions : []).slice(0, 200)
                .filter(r => r && idOk(r.id))
                .map(r => ({ id: r.id, board: idOk(r.board + "0") ? r.board : r.id.charAt(0), label: short(r.label, 80) }))
            const added = regions.filter(r => !before.includes(r.id))
            if (added.length === 1 && keepPicked.length === 0)
                feedback.focusId = added[0].id
            feedback.regions = regions
            keepPicked = []
            if (regions.length > 0 && before.length === 0 && !feedbackOpen)
                feedbackOpen = true
        }
    }
    // the page went away (a new version, the source view, another artifact): what was picked
    // is picked again when the next page is ready
    function pageGone() {
        if (canvas && feedback.regions.length)
            keepPicked = feedback.regions.map(r => r.id)
        canvas = false
        feedback.regions = []
    }
    // a call into the page's window.sbCanvas (only ids go in, as JSON)
    function page(fn, arg) {
        if (!pageLoader.item || !canvas)
            return
        const allowed = ["hosted", "focus", "select", "deselect", "clear"]
        if (!allowed.includes(fn))
            return
        pageLoader.item.runJavaScript("window.sbCanvas && window.sbCanvas." + fn + "(" + (arg === undefined ? "" : JSON.stringify(arg)) + ")")
    }
    // the chat the feedback goes to: the one that made the canvas, else the one open
    function target() {
        const own = a.thread_id ? backend.threadRow(a.thread_id) : ({})
        if (own.id && !own.archived)
            return { id: own.id, title: own.title || qsTr("its chat") }
        const open = backend.threadId ? backend.threadRow(backend.threadId) : ({})
        return open.id ? { id: open.id, title: open.title || qsTr("this chat") } : { id: "", title: "" }
    }
    function sendFeedback() {
        if (!feedback.canSend)
            return
        const to = target()
        const text = feedback.compose(a.title || "", a.id, a.version || 1)
        feedback.busy = true
        backend.request("POST", "/threads/" + to.id + "/messages", { text: text, grant: { push: false, pr: false } }, (err) => {
            feedback.busy = false
            if (err) { toastHint.show(qsTr("Not sent: %1").arg(err)); return }
            feedback.reset()
            page("clear")
            feedback.showSent(to.title, to.id)
        })
    }

    // Stays in edit mode until the server confirms the save; a failed save keeps the text.
    function toggleEdit() {
        if (saving)
            return
        if (editing) {
            if (editor.text === (a.content || "") && baseVersion === a.version) {
                editing = false
                return
            }
            saving = true
            backend.saveArtifact(editor.text, baseVersion)
        } else {
            if (a.version < a.latest) { backend.openArtifact(a.id); return }
            editor.text = a.content || ""
            editingId = a.id
            baseVersion = a.version
            editing = true
            editor.forceActiveFocus()
        }
    }
}
