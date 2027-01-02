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
    // a plan shows as the page the server builds for it; one that isn't in the plan
    // format has none and renders natively
    readonly property bool planPage: a.kind === "plan" && !!a.page
    readonly property bool previewable: a.kind === "html" || a.kind === "mermaid" || planPage
    property bool saving: false
    property string editingId: ""  // the artifact being edited
    property int baseVersion: 0    // the version the edit started from (conflict check)
    // A design canvas (an HTML page that says so over the sb-canvas bridge): its comment pop-up
    // (CanvasComposer). The page says which part was clicked and where it is; everything sent
    // is written in the app.
    property bool canvas: false
    property bool canvasImage: false // the page draws an artboard as a picture (its ready line says can: image)
    property bool canvasPart: false  // it draws a section of one too (can: part; an older server's page doesn't)
    property var canvasBoards: []
    property string canvasTool: "pan" // the page's tool: Esc leaves comment mode first
    property string canvasOf: ""   // the artifact the comments belong to
    property var sentLog: ({ order: [], byId: {} }) // what was sent on this canvas: the pins, in order
    property var pick: null        // the part the pop-up is open on: {id, label, version, uid} (the version it was picked on; uid: the waiting comment it edits, "" for a new one)
    property var pickR: null       // where that part is on screen, [x, y, w, h] (null: not known); kept after a close
    property var pickArea: null    // the canvas area there, [x, y, w, h]
    property var shown: ({ id: "", label: "" }) // the part the pop-up shows (kept while it fades out)
    property string pickMissing: "" // the version shown hasn't the part picked
    // Esc and Back are the user's way out, whatever the page says: once the app has taken the
    // comment tool off (Esc), the next Esc closes the view, until the user clicks or types in it
    // again (a page can fake its tool and its picks, never a click or a key: the app sees those
    // itself). And once the user has put the pop-up away (or Esc took the tool off), every pick
    // the page sends is dropped until the app sees a real press on the canvas, so a page can't
    // bring it back, however long it waits.
    property bool escFree: false
    property bool pickGated: false
    property bool backToList: false // the pop-up edits a comment from the review list: the list comes back after it
    property bool showing: true    // the view it's in is open (not closing; set by ArtifactViewer)
    // where the comments go (target(): read again as the chats change)
    readonly property var commentTo: (backend.rawThreads, target())
    readonly property bool commentOpen: pick !== null
    // the version shown isn't the one the part was picked on (and has it): the comment says which
    readonly property string pickedOn: pick && !pickMissing && (a.version || 1) !== pick.version
        ? qsTr("On v%1, where it was picked.").arg(pick.version) : ""
    // the pins: the parts commented on, sent or waiting, in the order they were
    readonly property var marks: sentLog.order.concat(comments.items.map(c => c.id).filter((id, i, all) => all.indexOf(id) === i && !sentLog.byId[id]))
    onMarksChanged: page("mark", marks)
    // comments wait, or one is being written: an agent's new version doesn't take the canvas away
    readonly property bool holding: hasArtifact && a.canvas === 2 && (commentOpen || comments.count > 0)
    Binding { target: backend; property: "artifactHeld"; value: panel.holding }
    // Esc is the canvas's while the pop-up is open or the comment tool is on (the view's own
    // Esc waits until then)
    readonly property bool escTaken: visible && (queueList.open || canvas && !editing && !showSource && !escFree && (commentOpen || canvasTool === "comment"))
    color: Ui.sidebar
    clip: true
    onVisibleChanged: {
        if (!visible) {
            showSource = false; pendingLink = ""; deleteArmed = false
            queueList.open = false
        } else {
            // (the pop-up's field can hold the keys while the view was closed: the page takes them back)
            Qt.callLater(() => {
                if (!commentOpen && composer.inputFocused && pageLoader.item)
                    pageLoader.item.forceActiveFocus()
            })
        }
    }

    // A different artifact (or none) leaves edit mode, so its text can never be saved
    // into another artifact.
    onAChanged: {
        // (the page goes when its source does: SandboxView reloads only then. A new version
        // with the same content keeps it, and its pop-up; one the server doesn't say is a
        // canvas isn't hosted any more)
        if (a.canvas !== 2)
            pageGone()
        if (canvasOf !== (a.id || "")) { // another artifact: its pins don't carry over; its comments wait on this computer
            keepField()
            queueList.open = false
            backToList = false
            canvasOf = a.id || ""
            pickGated = false
            comments.load(canvasOf)
            sentLog = ({ order: [], byId: {} })
            const typing = composer.inputFocused
            pick = null
            shown = ({ id: "", label: "" })
            pickMissing = ""
            composer.load("", [])
            if (typing && pageLoader.item) // (the pop-up's field doesn't keep the keys once it's gone)
                pageLoader.item.forceActiveFocus()
            // (the same content under another id keeps its page: the other one's pins and pick go)
            page("unpick")
            page("mark", marks)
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
        function onArtifactSaved(version, refused) {
            panel.saving = false
            panel.editing = false
            // a canvas the server's check refused is kept, as a plain page (not hosted): why
            if (refused)
                toastHint.show(qsTr("Saved as a plain page: %1").arg(refused))
        }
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
                IconButton {
                    icon: "code"
                    visible: panel.previewable && !panel.editing
                    active: panel.showSource
                    tip: panel.showSource ? qsTr("Show the preview") : qsTr("Show the source")
                    onClicked: panel.showSource = !panel.showSource
                }
                IconButton { objectName: "artifactStepOlder"; icon: "chevron-left"; tip: qsTr("Older version"); visible: !panel.editing && !panel.deleteArmed; enabled: (panel.a.version || 1) > 1; opacity: enabled ? 1 : 0.3; onClicked: backend.openArtifact(panel.a.id, panel.a.version - 1) }
                Text { textFormat: Text.PlainText; visible: !panel.deleteArmed; text: "v" + (panel.a.version || 1) + (panel.a.version < panel.a.latest ? " / " + panel.a.latest : ""); color: Ui.text; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                IconButton { objectName: "artifactStepNewer"; icon: "chevron-right"; tip: qsTr("Newer version"); visible: !panel.editing && !panel.deleteArmed; enabled: panel.a.version < panel.a.latest; opacity: enabled ? 1 : 0.3; onClicked: backend.openArtifact(panel.a.id, panel.a.version + 1) }
                IconButton { // a design canvas: a part of it, or all, as a picture or a PDF
                    id: imageButton
                    objectName: "canvasCopyImage"
                    icon: pictures.busy ? "loader" : "image"
                    visible: panel.canvas && panel.canvasImage && !panel.editing && !panel.deleteArmed && !panel.showSource
                    tip: imageMenu.visible ? "" : qsTr("Copy or save as an image or PDF") // (not over its open menu's first item)
                    onClicked: panel.openImageMenu()
                    CanvasImageMenu {
                        id: imageMenu
                        objectName: "canvasImageMenu"
                        y: imageButton.height + 6
                        x: imageButton.width - width
                        onCopyRequested: pictures.copy(what || panel.inView, brand)
                        onPngRequested: pictures.savePng(what || panel.inView, brand)
                        onPdfRequested: scope === "canvas" ? pictures.savePdf(boards, "", brand) : pictures.savePdf([board || panel.inView], (board || panel.inView).file, brand)
                        Connections { target: backend; function onArtifactChanged() { imageMenu.close() } }
                    }
                }
                IconButton { // the version shown, as a file: a menu of its formats, and Save as…
                    id: downloadButton
                    objectName: "artifactDownload"
                    icon: "download"
                    visible: !panel.editing && !panel.deleteArmed
                    tip: downloadMenu.visible ? "" : qsTr("Download")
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
                        focus: true // (Esc reaches it at once)
                        enter: Transition {
                            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
                            NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
                        }
                        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
                        background: Glass {}
                        // (its formats are the artifact's it was opened for)
                        Connections { target: backend; function onArtifactChanged() { downloadMenu.close() } }
                        contentItem: Column {
                            spacing: 2
                            Repeater {
                                model: downloadMenu.formats.length + 1 // the formats, then Save as…
                                PickedRow {
                                    id: item
                                    required property int index
                                    readonly property bool saveAs: index === downloadMenu.formats.length
                                    readonly property string label: saveAs ? qsTr("Save as…")
                                        : downloadMenu.formats[index].label.replace("(*.", "(.")
                                    objectName: saveAs ? "downloadSaveAs" : "downloadFormat"
                                    width: downloadMenu.availableWidth
                                    height: 32
                                    lit: ih.hovered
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
                                    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: item.choose() }
                                    KeyPress { onPressed: item.choose() }
                                    Rectangle { // (Save as… is set apart)
                                        visible: item.saveAs
                                        width: parent.width; height: 1; y: -1
                                        color: Ui.line
                                    }
                                    Row {
                                        anchors.verticalCenter: parent.verticalCenter
                                        x: 10
                                        spacing: 10
                                        Icon { name: item.saveAs ? "folder" : "download"; size: 14; color: Ui.mutedOn(item.lit); anchors.verticalCenter: parent.verticalCenter }
                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            textFormat: Text.PlainText
                                            text: item.label
                                            color: Ui.strong
                                            font.pixelSize: Ui.fontBody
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
                    tip: panel.editing ? qsTr("Save") : qsTr("Edit")
                    keys: panel.editing ? "Ctrl+S" : ""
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

        // preview (HTML, diagrams): created only while shown; a design canvas's comment pop-up over it
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: pageLoader.active
            Loader {
                id: pageLoader
                objectName: "artifactPage"
                anchors.fill: parent
                active: panel.previewable && !panel.showSource && !panel.editing && panel.visible
                visible: active
                onItemChanged: panel.pageGone()
                sourceComponent: SandboxView {
                    kind: panel.planPage ? "html" : panel.a.kind
                    source: (panel.planPage ? panel.a.page : panel.a.content) || ""
                    onLinkRequested: (url) => { if (/^artifact:/i.test(url)) backend.openLink(url); else panel.pendingLink = url }
                    onJavaScriptConsoleMessage: (level, message, line, sourceId) => { if (panel.planPage) panel.planAnswer(message); else panel.bridge(message) }
                    onSourceChanged: panel.pageGone()
                    onKindChanged: panel.pageGone()
                    onPageUrlChanged: panel.pageGone() // (loaded again, too: the same source)
                    // Esc the page left alone (it didn't preventDefault it): the view closes, as
                    // from anywhere else in it, unless an edit would be lost. (Only
                    // while the page has the keys; a page using Esc itself keeps it.)
                    onEscapeUnhandled: if (activeFocus && panel.visible && !panel.escTaken && !panel.editing) panel.dismissRequested()
                    // a key the user pressed in the page (seen by the app, not said by the page):
                    // Esc is the canvas's again (C after Esc turned the tool off is comment mode)
                    onKeyPressed: panel.escFree = false
                }
            }
            Item { // a click or a tap on the canvas is the user's (seen, never taken: the page gets it)
                anchors.fill: pageLoader
                z: 3
                visible: panel.canvas
                PointHandler { onActiveChanged: if (active) { panel.escFree = false; panel.pickGated = false } }
            }
            CanvasComposer {
                id: composer
                anchors.fill: pageLoader
                z: 2
                open: panel.commentOpen
                regionId: panel.shown.id
                label: panel.shown.label
                r: panel.pickR
                area: panel.pickArea || [0, 0, width, height]
                history: panel.sentLog.byId[panel.shown.id] || []
                toTitle: panel.commentTo.title
                models: true
                coordinator: panel.commentTo.coordinator
                chatModel: panel.commentTo.model
                queueing: true
                editing: !!panel.pick && panel.pick.uid !== ""
                waiting: comments.onPart(panel.shown.id).filter(c => !panel.pick || c.uid !== panel.pick.uid)
                              .map(c => ({ uid: c.uid, text: c.text, locked: comments.locked(c.uid) }))
                missing: panel.pickMissing || panel.pickedOn
                onSendRequested: (text) => panel.addComment()
                onCancelRequested: panel.closeComposer(true)
                onEditRequested: (uid) => panel.editComment(uid)
                onAnotherRequested: panel.openComposer(panel.pick.id, panel.pick.label, panel.pickR, panel.pickArea, "")
                onUserActed: panel.escFree = false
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
                    Text { width: parent.width; text: panel.pendingLink; color: Ui.strong; font.pixelSize: Ui.fontBody; font.family: Ui.mono; elide: Text.ElideMiddle; textFormat: Text.PlainText }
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
                    visible: readBar.size < 1
                    implicitWidth: 6
                    radius: width / 2
                    color: Qt.rgba(Ui.text.r, Ui.text.g, Ui.text.b, readBar.pressed ? 0.55 : readBar.hovered ? 0.42 : 0.28)
                }
            }
            Column {
                id: reading
                // (a column that stays readable on a wide screen; by the view's width, not the parent's:
                // a text that wraps again while ScrollView sets that one keeps its old height there)
                width: Math.min(readView.availableWidth, 980)
                x: (readView.availableWidth - width) / 2
                readonly property bool rich: panel.a.kind === "markdown" || panel.a.kind === "plan"
                // (only while shown: hidden, it was laid out for nothing, as a plan's is behind its
                // page. Kept while an edit hides what showed, the read view or the source, so its
                // place is kept.)
                // (worked out from the artifact itself, never from readView.visible or previewable:
                // a binding can run before those caught up with a new artifact, and a design
                // canvas's whole page landed here for a moment, laid out for seconds)
                function shownText(asRich) {
                    const k = panel.a.kind
                    const page = k === "html" || k === "mermaid" || (k === "plan" && !!panel.a.page)
                    if (panel.a.id === undefined || !panel.visible || asRich !== (k === "markdown" || k === "plan"))
                        return ""
                    if ((page && !panel.showSource) || (panel.editing && !asRich))
                        return ""
                    return panel.a.content || ""
                }
                MarkdownText {
                    objectName: "artifactReadText"
                    visible: reading.rich
                    width: parent.width
                    padding: 28
                    md: reading.shownText(true)
                    keep: false
                    onLinkActivated: (link) => backend.openLink(link)
                }
                TextEdit {
                    objectName: "artifactReadSource"
                    visible: !reading.rich
                    width: parent.width
                    padding: 28
                    text: reading.shownText(false)
                    textFormat: TextEdit.PlainText
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontBody
                    color: Ui.text
                    wrapMode: Text.Wrap
                    readOnly: true
                    selectByMouse: true
                    selectionColor: Ui.selection
                }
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
                topPadding: 18 // (the style sets its own)
                Keys.onTabPressed: (e) => Ui.tabOn(editor, true, e) // (on to the buttons, not a tab in the text)
                Keys.onBacktabPressed: (e) => Ui.tabOn(editor, false, e)
                font.family: Ui.mono
                font.pixelSize: Ui.fontBody
                color: Ui.strong
                wrapMode: TextEdit.Wrap
                background: Rectangle { color: Ui.bg }
                selectionColor: Ui.selection
            }
        }

        CanvasQueueBar {
            id: queueBar
            objectName: "canvasQueueBar"
            Layout.fillWidth: true
            visible: comments.count > 0 && !panel.editing
            queue: comments
            onReviewRequested: panel.review()
        }

        Rectangle {
            id: olderBar
            Layout.fillWidth: true
            implicitHeight: 34
            visible: panel.a.version < panel.a.latest && !panel.editing
            color: Ui.fill
            Row {
                anchors.centerIn: parent
                spacing: 10
                Text { objectName: "artifactOlder"; textFormat: Text.PlainText; text: panel.holding ? qsTr("v%1 is ready. You're still on v%2.").arg(panel.a.latest).arg(panel.a.version) : qsTr("Viewing an older version — newest is v%1").arg(panel.a.latest); color: Ui.text; font.pixelSize: Ui.fontSmall }
                Text { visible: panel.holding; textFormat: Text.PlainText; text: qsTr("Show"); color: Ui.accentInk; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold }
            }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: backend.openArtifact(panel.a.id) }
            KeyPress { onPressed: backend.openArtifact(panel.a.id) }
        }
    }

    CanvasQueue {
        id: comments
        objectName: "canvasQueue"
        title: panel.a.title || ""
        to: panel.commentTo
        writer: composer
        onSent: (of, items, toTitle) => {
            const said = items.length === 1 ? qsTr("Comment sent to %1").arg(toTitle) : qsTr("%1 comments sent to %2").arg(items.length).arg(toTitle)
            if (of === panel.canvasOf && panel.visible && panel.showing)
                toastHint.show(said)
            else
                backend.toast(said)
            if (of !== panel.canvasOf)
                return
            const log = { order: panel.sentLog.order.slice(), byId: Object.assign({}, panel.sentLog.byId) }
            for (const c of items) {
                if (!log.byId[c.id])
                    log.order.push(c.id)
                log.byId[c.id] = (log.byId[c.id] || []).concat([{ text: c.text, version: c.version }])
            }
            panel.sentLog = log
            panel.escFree = false
            queueList.open = false
            if (!panel.commentOpen) // (a new one may be half typed by now)
                panel.pageKeys()
        }
        onFailed: (of, count, why, kept) => { // (the list says it; closed meanwhile, the window does)
            if (of === panel.canvasOf && queueList.open)
                return
            const said = (count === 1 ? qsTr("Comment not sent: %1.") : qsTr("%1 comments not sent: %2.").arg(count)).arg(why.replace(/\.\s*$/, ""))
            backend.toast(!kept ? said : said + " " + (count === 1 ? qsTr("It is kept.") : qsTr("They are kept.")))
        }
        onSaid: (message) => toastHint.show(message)
        onDiscarded: if (panel.pick && panel.pick.uid !== "") panel.dropComposer() // (the one being edited went too; a new one stays)
    }
    CanvasQueueList {
        id: queueList
        objectName: "canvasQueueList"
        anchors.fill: parent
        anchors.topMargin: 52 // (the header)
        z: 5
        queue: comments
        latest: panel.a.latest || 1
        keepClear: (queueBar.visible ? queueBar.height : 0) + (olderBar.visible ? olderBar.height : 0)
        onCloseRequested: panel.closeList()
        onEditRequested: (uid) => { panel.editComment(uid); panel.backToList = true }
    }
    Connections {
        target: backend
        function onArtifactsGone(ids) {
            ids.forEach(panel.dropUndo)
            if (!ids.includes(panel.canvasOf))
                return
            comments.forget()
            panel.dropComposer()
        }
    }
    Connections { // (quitting with a comment half written keeps it, as closing the view does)
        target: Qt.application
        function onAboutToQuit() { panel.keepField() }
    }

    // Esc closes the pop-up (what was typed waits with the others), else leaves comment mode, before it closes the view
    // (not while the pop-up's models list is open: Esc closes the list first)
    Shortcut { sequence: "Escape"; enabled: panel.escTaken && !composer.mentionListOpen; onActivated: panel.canvasEscape() }
    // after the app took the comment tool off: Esc is the view's, whatever the page says or has
    // open
    Shortcut {
        sequence: "Escape"
        enabled: panel.canvas && panel.escFree && panel.visible && !panel.editing && !queueList.open
        onActivated: { panel.closeComposer(true); panel.dismissRequested() }
    }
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
    readonly property int oldVersion: (a.version || 1) < (a.latest || 1) ? a.version : 0
    // the file name: the title, with the version when it isn't the newest (before the extension)
    function downloadName(ext) {
        return backend.artifactFileName(a.title || "", ext, oldVersion)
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

    // ---- a canvas as pictures ----
    // An artboard as the menu and CanvasPictures know it: { id, name: "A · Home", file: "A Home" }
    function boardWhat(id, title) {
        return { id: id, name: title, file: (id + " " + partLabel(id)).trim() }
    }
    readonly property var inView: ({ id: "", name: "", file: qsTr("artboard") }) // (the page hasn't said which: it draws the one in view)
    function openImageMenu() {
        if (!canvas || !canvasImage || pictures.stillDrawing())
            return
        const picked = pick ? pick.id : ""
        imageMenu.boards = canvasBoards.map(b => boardWhat(b.id, b.title))
        imageMenu.board = null
        imageMenu.sections = []
        imageMenu.section = ""
        imageMenu.scope = "board"
        page("inView", undefined, (r) => {
            if (!r || typeof r !== "object" || typeof r.id !== "string")
                return
            imageMenu.board = imageMenu.boards.find(b => b.id === r.id) || null
            if (canvasPart && imageMenu.board)
                page("parts", r.id, (list) => panel.sectionsOf(r.id, list, picked))
        })
        imageMenu.open()
    }
    // the page's word on an artboard's sections, checked; the one picked on the canvas is the one offered first
    function sectionsOf(board, list, picked) {
        if (!imageMenu.board || imageMenu.board.id !== board)
            return
        const parts = JSON.parse(JSON.stringify(list || [])) // (a list from the page is no JavaScript array yet)
        imageMenu.sections = (Array.isArray(parts) ? parts : []).slice(0, 999)
            .filter((p, i, all) => p && typeof p.id === "string" && /^[A-Z][0-9]{1,3}$/.test(p.id) && p.id[0] === board
                && all.findIndex(q => q && q.id === p.id) === i)
            .map(p => {
                const label = partLabel(p.id, p.label)
                return { id: p.id, label: label, name: label ? p.id + " · " + label : p.id, file: (p.id + " " + label).trim() }
            })
        const on = imageMenu.sections.some(s => s.id === picked)
        imageMenu.section = on ? picked : imageMenu.sections.length ? imageMenu.sections[0].id : ""
        if (on)
            imageMenu.scope = "section"
    }
    CanvasPictures {
        id: pictures
        objectName: "canvasPictures"
        page: pageLoader.item
        shown: panel.a.id + "@" + panel.a.version
        fileName: (part, ext) => backend.artifactFileName(part ? backend.partTitle(panel.a.title || "", part) : panel.a.title || "", ext, panel.oldVersion)
        onSaid: (message, action, run, stay) => {
            if (panel.showing)
                toastHint.show(message, action, run, stay)
            else // (closed while it drew: the window says so)
                backend.toast(message)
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
            backend.artifactsAreGone([id]) // (its card in the chat; the server's event says the same)
        })
    }

    // ---- the design canvas bridge ----
    // The page's console lines "sb-canvas {json}": {t:"ready", v:2, boards} once it's up; then
    // {t:"pick", id, board, label, r, vp} when the user clicks a part of the design with the
    // comment tool (or its pin), {t:"at", id, r, vp} as that part moves on screen, {t:"dismiss"}
    // when the user lets it go on the page, {t:"tool", tool}. It's the page's word, so it's
    // checked and only shown or used to place the pop-up: ids like A3 (or A, a whole artboard),
    // short labels, boxes of four numbers. An older canvas (v 1) isn't hosted: it keeps its own
    // Feedback panel and copyable text.
    function bridge(message) {
        if (typeof message !== "string" || !message.startsWith("sb-canvas ") || a.kind !== "html" || message.length > 20000)
            return
        let m
        try { m = JSON.parse(message.slice(10)) } catch (e) { return }
        if (!m || typeof m !== "object")
            return
        const partOk = (x) => typeof x === "string" && /^[A-Z]([0-9]{1,3})?$/.test(x)
        const box = (x) => Array.isArray(x) && x.length === 4 && x.every(n => typeof n === "number" && isFinite(n))
            ? x.map(n => Math.max(-100000, Math.min(100000, n))) : null
        if (m.t === "ready") {
            // (only a canvas the server says it built: "canvas": 2 on the version shown. Any other
            // page saying so isn't hosted, whatever its markup carries. A server without the
            // field is older than the comments, and its canvases never say v 2: no fallback.)
            if (!(typeof m.v === "number" && m.v >= 2) || a.canvas !== 2)
                return
            canvasBoards = (Array.isArray(m.boards) ? m.boards : []).slice(0, 26)
                .filter(b => b && typeof b.id === "string" && /^[A-Z]$/.test(b.id))
                .map(b => ({ id: b.id, title: (typeof b.title === "string" ? b.title.slice(0, 60) : "") || b.id }))
            canvas = true
            canvasImage = Array.isArray(m.can) && m.can.indexOf("image") >= 0
            canvasPart = canvasImage && m.can.indexOf("part") >= 0
            canvasTool = "pan"
            page("hosted", 2)
            // its keys (H, V, C) work at once, without a click on it first; not while a field
            // has the keyboard (the list's filter: a new version can arrive mid-word)
            const f = panel.Window.activeFocusItem
            if (pageLoader.item && !pick && !(f && "cursorPosition" in f))
                pageLoader.item.forceActiveFocus()
            page("mark", marks)
            if (pick) { // (the pop-up stayed open over a reload: where its part is now comes next)
                pickR = null
                pickOnPage(pick.id)
            }
        } else if (!canvas) {
            return
        } else if (m.t === "pick" && partOk(m.id)) {
            if (pickGated || queueList.open) { // (put away by the user: back only with a press of theirs)
                page("unpick")
                return
            }
            openPart(m.id, partLabel(m.id, m.label), box(m.r), box(m.vp))
        } else if (m.t === "at" && pick && m.id === pick.id) {
            pickR = box(m.r)
            pickArea = box(m.vp) || pickArea
        } else if (m.t === "dismiss") {
            closeComposer()
        } else if (m.t === "tool") {
            canvasTool = m.tool === "comment" ? "comment" : "pan"
        }
    }
    // a part's name, one line of at most 80 characters: a region's as the page gave it, a whole
    // artboard's its title (without the letter it usually starts with: "A · Sign-up")
    function partLabel(id, label) {
        let l = typeof label === "string" ? label.slice(0, 400) : ""
        if (id.length === 1) {
            const b = canvasBoards.find(x => x.id === id)
            l = (b ? b.title : "").replace(new RegExp("^" + id + "\\s*[·:\\-–—]\\s*"), "")
            if (l === id)
                l = ""
        }
        return l.replace(/\s+/g, " ").trim().slice(0, 80)
    }
    // the page went away (a new version, the source view, another artifact): an open pop-up
    // stays, and finds its part again when the next page is ready
    function pageGone() {
        canvas = false
        canvasImage = false
        canvasPart = false
        imageMenu.close()
        canvasTool = "pan"
    }
    // a call into the page's window.sbCanvas (only ids, a level, a tool name go in, as JSON);
    // done(result) gets what it answered
    function page(fn, arg, done) {
        if (!pageLoader.item || !canvas)
            return
        const allowed = ["hosted", "focus", "pick", "unpick", "mark", "tool", "inView", "parts"]
        if (!allowed.includes(fn))
            return
        const code = "window.sbCanvas && window.sbCanvas." + fn + "(" + (arg === undefined ? "" : JSON.stringify(arg)) + ")"
        if (done)
            pageLoader.item.runJavaScript(code, done)
        else
            pageLoader.item.runJavaScript(code)
    }
    // The chat the comments go to: the one that made the canvas, else the one open: {id, title,
    // coordinator, model} (coordinator: a mention starts an agent there, core leanChat; model:
    // its model, "this chat" in the @ list).
    function target() {
        const to = (t, title) => ({ id: t.id, title: t.title || title, coordinator: t.kind === "orchestrator" && !t.parent_id, model: t.model_id || "" })
        const own = a.thread_id ? backend.threadRow(a.thread_id) : ({})
        if (own.id && !own.archived)
            return to(own, qsTr("its chat"))
        // (the open chat only when it's of the canvas's project: another project's agent can't
        // read the canvas, and the comment isn't its to see)
        const pid = a.project_id || backend.projectId
        const open = backend.threadId ? backend.threadRow(backend.threadId) : ({})
        return open.id && (!pid || !open.project_id || open.project_id === pid) ? to(open, qsTr("this chat")) : { id: "", title: "", coordinator: false, model: "" }
    }
    // ---- a plan's answers ----
    // A click on an answer in a plan's page is the console line sb-plan {"t":"answer","q":0,"a":1}:
    // numbers only. The server has the words: it sends the message and marks the plan
    // (switchboard-core: internal/core/plananswer.go).
    property bool answering: false
    function planAnswer(message) {
        const m = /^sb-plan \{"t":"answer","q":([0-9]),"a":([0-9])\}$/.exec(message)
        if (!m)
            return
        const id = a.id, version = a.version || 1, to = target()
        const retry = () => pageLoader.item.runJavaScript("sbPlan.retry()")
        if (answering) { // (another plan's answer is still on its way)
            retry()
            return
        }
        if (!to.id) {
            backend.toast(qsTr("Not sent: open a chat of this project first."))
            retry()
            return
        }
        answering = true
        backend.request("POST", "/artifacts/" + id + "/answer", { version: version, q: Number(m[1]), a: Number(m[2]), thread_id: to.id }, (err, plan) => {
            panel.answering = false
            if (!err)
                backend.toast(qsTr("Answer sent to %1").arg(to.title))
            else
                backend.toast(err === "version conflict" ? qsTr("Not sent: the plan changed or was answered meanwhile.") : qsTr("Not sent: %1").arg(err))
            if (panel.a.id !== id || (panel.a.version || 1) !== version)
                return
            const page = pageLoader.item
            if (!err) {
                if (page)
                    page.inPlace = true
                backend.showAnswered(plan)
                if (!page || !page.inPlace)
                    return
                page.inPlace = false // (sent, but the plan isn't marked: the same page)
            }
            if (page)
                retry()
            if (err)
                backend.openArtifact(id, 0, false, false)
        })
    }
    // A click on a part: its one waiting comment opens for a change; with more, or none, a new one
    // (the pop-up lists the ones that wait).
    function openPart(id, label, r, area) {
        if (pick && pick.id === id) { // (what's typed stays as it is)
            pickR = r
            pickArea = area || pickArea
            Qt.callLater(composer.focusInput)
            return
        }
        backToList = false
        const mine = comments.onPart(id)
        openComposer(id, label, r, area, mine.length === 1 && !comments.locked(mine[0].uid) ? mine[0].uid : "")
    }
    // The pop-up on a part, for a new comment or the waiting one `uid`. What another one had in its
    // field waits with the rest.
    function openComposer(id, label, r, area, uid) {
        keepField()
        const c = comments.items[comments.at(uid)]
        pick = { id: id, label: c ? c.label : label, version: c ? c.version : (a.version || 1), uid: c ? c.uid : "" }
        pickR = r
        pickArea = area
        shown = { id: id, label: pick.label }
        pickMissing = ""
        composer.load(c ? c.text : "", c ? c.mentions : [])
        Qt.callLater(composer.focusInput)
    }
    // a waiting comment in the pop-up, on its part (from the list, or the part's own pop-up)
    function editComment(uid) {
        const c = comments.items[comments.at(uid)]
        if (!c || comments.locked(uid))
            return
        queueList.open = false
        openComposer(c.id, c.label, pick && pick.id === c.id ? pickR : null, pickArea, uid)
        pickOnPage(c.id)
    }
    // the page shows the open pop-up's part as picked; a version shown that hasn't it says so
    // (the comment stays on the version it was picked on)
    function pickOnPage(id) {
        const of = canvasOf, ver = a.version || 1
        pickMissing = ""
        page("pick", id, (found) => {
            // (a page that isn't the same one by now says nothing)
            if (found === false && panel.pick && panel.pick.id === id && panel.canvasOf === of && (panel.a.version || 1) === ver && ver !== panel.pick.version)
                panel.pickMissing = qsTr("%1 isn't in v%2: the comment is on v%3, where it was picked.").arg(id).arg(ver).arg(panel.pick.version)
        })
    }
    // What the pop-up's field has, into the queue → the new comment's uid ("" for none, or an edit).
    // The field is the pop-up's again after it: nothing is kept twice.
    function keepField() {
        if (!pick)
            return ""
        const p = pick, text = composer.text, tokens = composer.tokensNow()
        pick = null
        if (p.uid === "")
            return comments.add(p, text, tokens)
        comments.save(p.uid, text, tokens)
        if (text.trim() === "" && !(backToList && comments.count > 0)) { // (emptied: gone, and back with a click; the list has its own Undo)
            const of = canvasOf, was = comments.removed
            undoOf = of
            toastHint.show(qsTr("Comment on %1 removed").arg(p.id), qsTr("Undo"), () => comments.undo(was, of))
        }
        return ""
    }
    property string undoOf: "" // the canvas the toast's Undo is about
    function dropUndo(id) {
        if (id !== undoOf || toastHint.actionText !== qsTr("Undo"))
            return
        toastHint.onAction = null // (a click as it fades does nothing)
        toastHint.shown = false
    }
    // Enter, Add or Save
    function addComment() {
        if (!pick)
            return
        if (pick.uid === "" && comments.count >= comments.most) {
            toastHint.show(qsTr("%1 comments wait already: send these first.").arg(comments.count))
            return
        }
        closeComposer(false)
    }
    // byUser: Esc, Back or its close button (a pick straight after is dropped)
    function closeComposer(byUser) {
        if (!pick)
            return
        if (byUser)
            pickGated = true
        keepField()
        pickMissing = ""
        composer.load("", [])
        page("unpick")
        if (backToList && comments.count > 0)
            queueList.open = true
        else
            pageKeys()
        backToList = false
    }
    function dropComposer() {
        pick = null
        pickGated = true
        pickMissing = ""
        backToList = false
        composer.load("", [])
        page("unpick")
    }
    function pageKeys() { // (H, C and Esc go to the canvas again)
        if (pageLoader.item && visible)
            pageLoader.item.forceActiveFocus()
    }
    // "Review and send": the list; a comment still open is added first, so it's in it
    function review() {
        backToList = false
        const open = commentOpen
        queueList.justAdded = keepField()
        if (open) {
            pickGated = true
            composer.load("", [])
            page("unpick")
        }
        queueList.open = comments.count > 0
        if (queueList.open && comments.removed)
            dropUndo(canvasOf) // (the list has its own)
    }
    // the view closes: the comments stay on this computer, and it says so
    function leaving() {
        closeComposer(true)
        queueList.open = false
        if (comments.count > 0 && !comments.sending)
            backend.toast(comments.count === 1 ? qsTr("1 comment kept, not sent") : qsTr("%1 comments kept, not sent").arg(comments.count))
    }
    function closeList() {
        queueList.open = false
        pageKeys()
    }
    // Esc on the canvas: the pop-up goes, else the comment tool (the app says so, whatever the
    // page answers), and the next Esc is the view's
    function canvasEscape() {
        if (queueList.open) {
            closeList()
        } else if (commentOpen) {
            closeComposer(true)
        } else {
            page("tool", "pan")
            canvasTool = "pan"
            escFree = true
            pickGated = true
        }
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
