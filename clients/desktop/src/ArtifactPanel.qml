import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts

// The open artifact, in the large view over the window (ArtifactViewer): read it, step through
// versions, edit and save, download, delete it. Markdown renders natively; HTML, mermaid diagrams and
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
                IconButton { // the version shown, as a file: a menu of its formats, and Save as…
                    id: downloadButton
                    objectName: "artifactDownload"
                    icon: "download"
                    visible: !panel.editing && !panel.deleteArmed
                    tip: qsTr("Download")
                    onClicked: panel.openDownloadMenu()
                    Popup {
                        id: downloadMenu
                        objectName: "artifactDownloadMenu"
                        property var formats: []
                        y: downloadButton.height + 6
                        x: downloadButton.width - width
                        width: 250
                        padding: 6
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                        enter: Transition {
                            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
                            NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
                        }
                        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
                        background: Rectangle { radius: Math.max(Ui.radius, 8); color: Ui.raised; border.color: Ui.line }
                        // (its formats are the artifact's it was opened for)
                        Connections { target: backend; function onArtifactChanged() { downloadMenu.close() } }
                        contentItem: Column {
                            spacing: 2
                            Repeater {
                                model: downloadMenu.formats.length + 1 // the formats, then Save as…
                                Rectangle {
                                    id: item
                                    required property int index
                                    readonly property bool saveAs: index === downloadMenu.formats.length
                                    readonly property string label: saveAs ? qsTr("Save as…")
                                        : downloadMenu.formats[index].label.replace("(*.", "(.")
                                    objectName: saveAs ? "downloadSaveAs" : "downloadFormat"
                                    width: downloadMenu.availableWidth
                                    height: 32
                                    radius: Math.max(Ui.smallRadius, 5)
                                    color: ih.hovered ? Ui.selection : "transparent"
                                    Accessible.role: Accessible.MenuItem
                                    Accessible.name: label
                                    Accessible.onPressAction: item.choose()
                                    function choose() {
                                        downloadMenu.close()
                                        if (saveAs)
                                            panel.saveAsDialog()
                                        else
                                            panel.downloadAs(index)
                                    }
                                    HoverHandler { id: ih; cursorShape: Qt.PointingHandCursor }
                                    TapHandler { onTapped: item.choose() }
                                    Rectangle { // (Save as… is set apart)
                                        visible: item.saveAs
                                        width: parent.width; height: 1; y: -1
                                        color: Ui.line
                                    }
                                    Row {
                                        anchors.verticalCenter: parent.verticalCenter
                                        x: 10
                                        spacing: 10
                                        Icon { name: item.saveAs ? "folder" : "download"; size: 14; color: Ui.muted; anchors.verticalCenter: parent.verticalCenter }
                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            textFormat: Text.PlainText
                                            text: item.label
                                            color: Ui.strong
                                            font.pixelSize: Ui.fontSmall + 1
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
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

    Toast { id: toastHint; objectName: "artifactToast" }

    // ---- download ----
    // Every artifact is one self-contained file already (the sandbox lets a page load nothing:
    // its styles, scripts, fonts and pictures are all in it), so a download is that file, as the
    // version shown: no zip. A plan is the page it shows as (or its Markdown), a diagram its
    // picture (or its Mermaid source). The menu's formats save straight to the Downloads folder
    // under a name nothing there has yet; Save as… asks where.
    FileDialog {
        id: saveDialog
        objectName: "artifactSaveDialog"
        property var formats: []
        property string taken: "" // the artifact and version it was opened for
        title: qsTr("Download “%1”").arg(panel.a.title || "")
        fileMode: FileDialog.SaveFile
        nameFilters: formats.map(f => f.label)
        // (a name typed without an extension gets the file type's: "plan" is plan.html, which
        // the dialog then asks before replacing)
        defaultSuffix: formats.length ? formats[Math.max(0, Math.min(selectedNameFilter.index, formats.length - 1))].ext : ""
        currentFolder: StandardPaths.writableLocation(StandardPaths.DownloadLocation)
        // (the artifact shown changed while the dialog was open: its text is no longer what was asked for)
        onAccepted: {
            if (taken !== panel.a.id + "@" + panel.a.version)
                toastHint.show(qsTr("Not saved: the artifact changed. Download it again."))
            else
                panel.saveAs(selectedFile.toString(), selectedNameFilter.index)
        }
    }
    // what the open artifact downloads as, the first the default: { label, ext, from } where from
    // is "content", "page" (a plan's) or "svg" (the diagram, drawn again as a standalone picture)
    function downloadFormats() {
        const html = { label: qsTr("Web page (*.html)"), ext: "html" }
        const md = { label: qsTr("Markdown (*.md)"), ext: "md", from: "content" }
        switch (a.kind) {
        case "html":
            return [Object.assign({ from: "content" }, html)]
        case "plan":
            return (a.page ? [Object.assign({ from: "page" }, html)] : []).concat([md])
        case "mermaid":
            return (pageLoader.item ? [{ label: qsTr("SVG picture (*.svg)"), ext: "svg", from: "svg" }] : [])
                .concat([{ label: qsTr("Mermaid diagram (*.mmd)"), ext: "mmd", from: "content" }])
        case "markdown":
            return [md]
        default: { // code: the title's own extension when it is source or text, else text
            const name = backend.artifactFileName(a.title || "", "")
            const ext = name.slice(name.lastIndexOf(".") + 1)
            return [{ label: qsTr("%1 file (*.%2)").arg(ext.toUpperCase()).arg(ext), ext: ext, from: "content" }]
        }
        }
    }
    // the file name: the title, with the version when it isn't the newest (before the extension)
    function downloadName(ext) {
        return backend.artifactFileName(a.title || "", ext, (a.version || 1) < (a.latest || 1) ? a.version : 0)
    }
    function openDownloadMenu() {
        if (!hasArtifact)
            return
        downloadMenu.formats = downloadFormats()
        downloadMenu.open()
    }
    // A format from the menu: straight to the Downloads folder, under a name nothing there has.
    function downloadAs(index) {
        const formats = downloadFormats()
        const f = formats[Math.max(0, Math.min(index, formats.length - 1))]
        const taken = a.id + "@" + a.version
        fileText(f, (text) => {
            if (taken !== a.id + "@" + a.version) {
                toastHint.show(qsTr("Not saved: the artifact changed. Download it again."))
                return
            }
            const file = backend.downloadPath(downloadName(f.ext))
            const err = backend.saveText(file, text)
            const name = decodeURIComponent(file.slice(file.lastIndexOf("/") + 1))
            if (err)
                toastHint.show(qsTr("Not saved: %1").arg(err))
            else
                toastHint.show(qsTr("Saved %1 to Downloads").arg(name), qsTr("Show in folder"), () => backend.showInFolder(file))
        })
    }
    function saveAsDialog() {
        if (!hasArtifact)
            return
        const formats = downloadFormats()
        saveDialog.formats = formats
        saveDialog.taken = a.id + "@" + a.version
        // (the name as a path in the URL: a "#" or "?" in a title is part of the name)
        saveDialog.selectedFile = saveDialog.currentFolder + "/" + encodeURIComponent(downloadName(formats[0].ext))
        saveDialog.open()
    }
    // Saves to file (a file:// URL) as the format picked; a name that ends in another format's
    // extension is saved as that one, a name without one gets the format's. The name the dialog
    // confirmed is the only one replaced: with an extension added, a file already there under
    // the new name is kept, and the save takes a new name beside it.
    function saveAs(file, index) {
        const formats = downloadFormats()
        let f = formats[Math.max(0, Math.min(index, formats.length - 1))]
        const dot = file.lastIndexOf("."), slash = file.lastIndexOf("/")
        const typed = dot > slash ? file.slice(dot + 1).toLowerCase() : ""
        const match = formats.find(x => x.ext === typed)
        if (match)
            f = match
        else // (none, or one this artifact doesn't save as: "flow.svg" as Mermaid source is flow.svg.mmd)
            file = backend.newFile(file + "." + f.ext)
        fileText(f, (text) => {
            const err = backend.saveText(file, text)
            const name = decodeURIComponent(file.slice(file.lastIndexOf("/") + 1))
            toastHint.show(err ? qsTr("Not saved: %1").arg(err) : qsTr("Saved %1").arg(name))
        })
    }
    // The file's text for a format, to done(text); an error is a toast and no call.
    // An HTML artifact keeps the sandbox's policy (PreviewSandbox::exportPage): opened from the
    // disk, it runs only its own code and loads nothing, as it did in the app.
    function fileText(f, done) {
        if (f.from === "page")
            done(a.page || "")
        else if (f.from !== "svg")
            done(a.kind === "html" ? preview.exportPage(a.content || "") : (a.content || ""))
        else
            exportSvg(done)
    }
    // A diagram as a standalone picture: drawn again in the preview's page with text labels
    // (no HTML inside: other programs don't draw it), its size set, on the page's background.
    // The same script as Android's mermaidSvgScript. Its answer is polled (the drawing is async);
    // a page that was loading, or loaded again meanwhile (a theme change), is asked again.
    function exportSvg(done) {
        const v = pageLoader.item
        if (!v) {
            toastHint.show(qsTr("Not saved: the diagram isn't drawn. Save it as Mermaid source instead."))
            return
        }
        svgPoll.view = v
        svgPoll.taken = a.id + "@" + a.version
        svgPoll.token = "sbx" + Math.random().toString(36).slice(2)
        svgPoll.script = mermaidSvgScript(a.content || "", svgPoll.token)
        svgPoll.done = done
        svgPoll.tries = 0
        svgPoll.asked = false
        svgPoll.restart()
    }
    function mermaidSvgScript(source, token) {
        return "(function(){var k=" + JSON.stringify(token) + ";window.__sbx=null;if(typeof mermaid==='undefined'){window.__sbx={k:k,err:'no diagram'};return}try{"
            + "var cfg=mermaid.mermaidAPI.getConfig();"
            + "mermaid.initialize(Object.assign({},cfg,{htmlLabels:false,flowchart:Object.assign({},cfg.flowchart||{},{htmlLabels:false})}));"
            + "mermaid.render(k," + JSON.stringify(source) + ").then(function(r){"
            + "var s=new DOMParser().parseFromString(r.svg,'image/svg+xml').documentElement;var n='http://www.w3.org/2000/svg';"
            + "var vb=(s.getAttribute('viewBox')||'').trim().split(/[\\s,]+/).map(Number);"
            + "if(vb.length===4&&vb.every(isFinite)){s.setAttribute('width',vb[2]);s.setAttribute('height',vb[3]);"
            + "var b=s.ownerDocument.createElementNS(n,'rect');b.setAttribute('x',vb[0]);b.setAttribute('y',vb[1]);"
            + "b.setAttribute('width',vb[2]);b.setAttribute('height',vb[3]);b.setAttribute('fill',getComputedStyle(document.body).backgroundColor);"
            + "s.insertBefore(b,s.firstChild)}"
            + "s.style.removeProperty('max-width');"
            // (a label's words are pieces with their spaces in them: kept, as browsers keep them)
            + "s.querySelectorAll('text').forEach(function(t){t.setAttributeNS('http://www.w3.org/XML/1998/namespace','xml:space','preserve')});"
            + "window.__sbx={k:k,svg:'<?xml version=\"1.0\" encoding=\"UTF-8\"?>\\n'+new XMLSerializer().serializeToString(s)}"
            + "}).catch(function(e){window.__sbx={k:k,err:String(e&&e.message||e)}}).finally(function(){mermaid.initialize(cfg)})}catch(e){try{if(cfg)mermaid.initialize(cfg)}catch(_){}window.__sbx={k:k,err:String(e&&e.message||e)}}})()"
    }
    Timer {
        id: svgPoll
        property var view: null
        property string token: ""
        property var done: null
        property string script: ""
        property string taken: "" // the artifact and version it draws
        property bool asked: false // the script ran in the page there is now
        property int tries: 0
        interval: 100
        repeat: true
        triggeredOnStart: true
        onTriggered: {
            if (++tries > 100 || !view) { // (10 s)
                stop()
                toastHint.show(qsTr("Not saved: the diagram couldn't be drawn as a picture."))
                return
            }
            if (taken !== a.id + "@" + a.version) { // (another one opened: not its page)
                stop()
                toastHint.show(qsTr("Not saved: the artifact changed. Download it again."))
                return
            }
            if (view.loading) {
                asked = false
                return
            }
            if (!asked) {
                asked = true
                view.runJavaScript(script)
                return
            }
            view.runJavaScript("JSON.stringify(window.__sbx === undefined ? 'gone' : window.__sbx)", (r) => {
                const x = typeof r === "string" ? JSON.parse(r) : null
                if (x === "gone") // (a new page: the script again)
                    svgPoll.asked = false
                if (!svgPoll.running || !x || x.k !== svgPoll.token)
                    return
                svgPoll.stop()
                if (x.svg)
                    svgPoll.done(x.svg)
                else
                    toastHint.show(qsTr("Not saved: %1").arg(x.err || qsTr("the diagram couldn't be drawn as a picture.")))
            })
        }
    }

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
