import QtQuick
import QtQuick.Controls
import QtQuick.Pdf
import QtQuick.Shapes

// The page viewer for a document in the chat (a PDF, or the PDF the server made of a Word or
// PowerPoint file; switchboard-core: docs/site/reference/client-contract.md, "Document
// previews"). Pages one under the other, at the view's width; zoom (Ctrl+wheel, +/-, Ctrl+0 for
// the width); the pages' thumbnails on the left; Select (V) picks text to copy (Ctrl+C); Comment
// (C) comments on a page (a click) or on a part of it (drag a box), sent to the agent as a
// message it can act on, with the exact command that reads that part:
//
//   Feedback on report.docx, page 3, the part 10% from the left, 30% from the top, 50% wide, 12% high (`sbdoc text '/work/.attachments/ab12cd34ef56/report.docx' --pages 3 --box 0.10,0.30,0.50,0.12`):
//
//   the comment
//
// Pages are drawn by QtPdf from the PDF in the app's cache: nothing in the PDF runs, and its links
// are never followed (no link layer at all). Pins (numbered per page) stay for the session.
Rectangle {
    id: viewer
    objectName: "documentViewer"
    // DocumentCard.documentInfo(): {sha, name, size, preview, path, from, agentFile, thread, pdfUrl, pdfName}
    property var doc: ({})
    property bool shown: false
    property string pdfUrl: ""
    property string loadError: ""
    property string tool: "select" // select | comment
    property real zoom: 1          // 1: the pages as wide as the view
    readonly property real minZoom: 0.25
    readonly property real maxZoom: 4
    property real renderZoom: 1    // what the pages are drawn at (zoom, once it settles)
    property int current: 0        // the page in view (0-based)
    property Item returnFocus: null

    readonly property var preview: doc && doc.preview ? doc.preview : ({})
    readonly property bool slides: preview.unit === "slide"
    // (the PDF's source only ever changes to another file, never to "": QtPdf warns on that. A
    // document whose PDF isn't there yet shows nothing of the one before)
    property string pdfLoaded: "" // (the pdfUrl the PdfDocument was last given)
    readonly property bool pdfHere: pdfUrl !== "" && pdfLoaded === pdfUrl
    readonly property int pdfStatus: pdfHere ? pdf.status : PdfDocument.Null
    readonly property int pageCount: pdfStatus === PdfDocument.Ready ? pdf.pageCount : 0
    readonly property bool failed: loadError !== "" || pdfStatus === PdfDocument.Error

    // ---- the message a comment sends (the same text as Android's) ----

    // The file's name as the message names it: one line, no brackets or backticks, at most 120
    // characters.
    function cleanName(name) {
        let n = String(name || "").replace(/\s+/g, " ").replace(/[\[\]`]/g, "").trim()
        if (n.length > 120)
            n = n.slice(0, 119).trim() + "…"
        return n
    }
    // A path for the shell, in single quotes.
    function shellQuote(p) { return "'" + String(p).replace(/'/g, "'\\''") + "'" }
    // Markdown inline code: a run of backticks one longer than any inside, padded, when needed.
    function codeSpan(s) {
        let longest = 0
        for (const run of (String(s).match(/`+/g) || []))
            longest = Math.max(longest, run.length)
        if (longest === 0)
            return "`" + s + "`"
        const fence = "`".repeat(longest + 1)
        return fence + " " + s + " " + fence
    }
    // A box drawn on a page, [x, y, w, h] as fractions of the page from its top left, as the
    // message gives it (the contract's rule, the same steps as Android's DocComments.norm): the
    // corner kept on the page and the box cut at the page's right and bottom edges; under 1% wide
    // or high it's no box (a comment on the page); then whole percents, half up, the width and
    // height cut again so the rounded box still ends on the page (12.5% + 87.5% is 13% + 87%).
    function normBox(b) {
        if (!b || b.length !== 4)
            return null
        const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, Number(v) || 0))
        const x = clamp(b[0], 0, 1), y = clamp(b[1], 0, 1)
        const w = clamp(b[2], 0, 1 - x), h = clamp(b[3], 0, 1 - y)
        if (w < 0.01 || h < 0.01)
            return null
        const pc = (v) => Math.floor(v * 100 + 0.5)
        const px = pc(x), py = pc(y)
        const pw = Math.min(pc(w), 100 - px), ph = Math.min(pc(h), 100 - py)
        if (pw < 1 || ph < 1)
            return null
        return [px / 100, py / 100, pw / 100, ph / 100]
    }
    // Where the agent has the file: the user's upload in its workspace (the server's
    // AttachmentPath), an agent's file where it attached it ("" from an older server: then the
    // message names no command).
    function agentPath(d) {
        if (d.agentFile)
            return String(d.path || "")
        if (!/^[0-9a-f]{64}$/.test(String(d.sha || "")))
            return ""
        return "/work/.attachments/" + d.sha.slice(0, 12) + "/" + d.name
    }
    // page: 1-based; box: normBox's, or null for the whole page.
    function compose(name, unit, page, box, path, note) {
        const word = unit === "slide" ? "slide" : "page"
        let head = "Feedback on " + cleanName(name) + ", " + word + " " + page
        let cmd = "sbdoc text " + shellQuote(path) + " --pages " + page
        if (box) {
            const pct = (v) => Math.round(v * 100)
            head += ", the part " + pct(box[0]) + "% from the left, " + pct(box[1]) + "% from the top, "
                    + pct(box[2]) + "% wide, " + pct(box[3]) + "% high"
            cmd += " --box " + box.map((v) => v.toFixed(2)).join(",")
        }
        if (path !== "")
            head += " (" + codeSpan(cmd) + ")"
        return head + ":\n\n" + String(note || "").trim()
    }
    // Where comments go: the agent that made the file (while its chat is there), else the chat
    // the file is in.
    function target() {
        const from = doc.from || ""
        if (from !== "" && backend.knowsThread(from))
            return { id: from, title: backend.chatTitle(from) || qsTr("its agent") }
        const own = doc.thread || ""
        return own !== "" ? { id: own, title: backend.chatTitle(own) || qsTr("this chat") } : { id: "", title: "" }
    }

    // ---- showing ----

    function show(d) {
        if (shown && doc.sha === d.sha && pdfUrl !== "") {
            forceActiveFocus()
            return
        }
        closeComposer(false)
        doc = d || ({})
        loadError = ""
        tool = "select"
        zoom = 1
        renderZoom = 1
        current = 0
        selPage = -1
        pdfUrl = ""
        let waits = false
        if (doc.pdfUrl)
            pdfUrl = doc.pdfUrl
        else if (preview.state === "ready" && preview.sha) {
            waits = true
        } else
            loadError = preview.error || qsTr("there is no preview")
        if (!shown)
            returnFocus = viewer.Window.activeFocusItem
        shown = true
        if (waits)
            arriving.start()
        flick.contentY = 0
        flick.contentX = 0
        viewer.forceActiveFocus()
    }
    DownloadInfo { // the pages on their way (they go on when the viewer closes)
        id: arriving
        kind: "Pages"
        file: viewer.shown && viewer.preview.state === "ready" && !viewer.doc.pdfUrl
            ? { sha: viewer.preview.sha, name: viewer.doc.pdfName || "document.pdf", size: viewer.preview.size, mime: "application/pdf" } : ({})
        onInfoChanged: viewer.arrived()
    }
    function arrived() {
        if (arriving.info.phase === "done" && arriving.info.url && pdfUrl === "")
            pdfUrl = arriving.info.url
    }
    function hide() {
        if (!shown)
            return
        closeComposer(false)
        shown = false
        if (returnFocus && viewer.activeFocus)
            returnFocus.forceActiveFocus()
        returnFocus = null
    }
    // Esc: the pop-up first, then the comment tool, then the viewer.
    function back() {
        if (composer.open)
            closeComposer(true)
        else if (tool === "comment")
            tool = "select"
        else
            hide()
    }

    // ---- zoom and moving about ----

    readonly property real fitW: Math.max(200, flick.width - 48)
    readonly property real colW: Math.round(fitW * zoom)
    function setZoom(z) {
        z = Math.max(minZoom, Math.min(maxZoom, z))
        if (Math.abs(z - zoom) < 0.001)
            return
        // the point in the middle of the view stays there
        const midY = (flick.contentY + flick.height / 2) / Math.max(1, flick.contentHeight)
        zoom = z
        renderTimer.restart()
        // (the pages laid out at their new size now, not at the next frame: the view is placed by
        // what it holds now, and a pointer already on a page stays on the same spot of it)
        pageCol.forceLayout()
        flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, midY * flick.contentHeight - flick.height / 2))
        flick.contentX = Math.max(0, (flick.contentWidth - flick.width) / 2)
    }
    function zoomIn() { setZoom(zoom * 1.25) }
    function zoomOut() { setZoom(zoom / 1.25) }
    Timer { id: renderTimer; interval: 180; onTriggered: viewer.renderZoom = viewer.zoom }

    // How wide a page is drawn, in pixels: the width wanted, but no more than maxPixels in all. A
    // PDF sets its pages' shape: one a hundred times taller than wide, drawn 4000 px wide, would be
    // a picture of gigabytes.
    function drawWidth(want, pts, maxPixels) {
        const w = Math.max(1, pts.width), h = Math.max(1, pts.height)
        return Math.max(1, Math.floor(Math.min(want, Math.sqrt(maxPixels * w / h))))
    }
    function pageItem(i) { return pages.itemAt(i) }
    function goTo(i) {
        if (pageCount === 0)
            return
        i = Math.max(0, Math.min(pageCount - 1, i))
        const it = pageItem(i)
        if (!it)
            return
        flick.contentY = Math.max(0, Math.min(Math.max(0, flick.contentHeight - flick.height), pageCol.y + it.y - 12))
        current = i
    }
    function updateCurrent() {
        const probe = flick.contentY + flick.height / 3 - pageCol.y
        for (let i = 0; i < pageCount; i++) {
            const it = pageItem(i)
            if (it && it.y + it.height + pageCol.spacing > probe) {
                current = i
                return
            }
        }
    }
    function scrollBy(dx, dy) {
        flick.contentY = Math.max(0, Math.min(Math.max(0, flick.contentHeight - flick.height), flick.contentY + dy))
        flick.contentX = Math.max(0, Math.min(Math.max(0, flick.contentWidth - flick.width), flick.contentX + dx))
    }

    // ---- text selection ----

    property int selPage: -1   // the page with the selection (-1: none)
    property string selText: ""
    property var selItem: null
    function copySelection() {
        if (selItem && selText !== "") {
            selItem.copyToClipboard()
            backend.toast(qsTr("Copied"))
        }
    }

    // ---- comments: pins per document, for the session ----

    // sha -> [{key, n, page, box, history: [{text}], draft}]
    property var pinStore: ({})
    property int pinRev: 0
    property int keySeq: 0
    property var pick: null        // the pin the pop-up is on
    property bool commentBusy: false
    property bool commentSent: false
    property string commentError: ""
    property var clientIds: ({})    // pin key -> {text, id}
    readonly property var pins: (pinRev, pinStore[doc.sha || ""] || [])
    function pinsOn(page) { return pins.filter((p) => p.page === page) }
    function savePins(list) {
        const s = Object.assign({}, pinStore)
        s[doc.sha || ""] = list
        pinStore = s
        pinRev++
    }
    function pinLabel(p) {
        if (!p) return ""
        const where = (slides ? qsTr("Slide %1") : qsTr("Page %1")).arg(p.page + 1)
        return p.box ? qsTr("Part of %1").arg(where.toLowerCase()) : where
    }
    // A new comment: on page (0-based), on box or the whole page.
    function openNew(page, box) {
        if (commentBusy)
            return
        closeComposer(true)
        const n = pinsOn(page).length + 1
        pick = { key: "k" + (++keySeq), n: n, page: page, box: normBox(box), history: [], draft: "", isNew: true }
        openComposer()
    }
    function openPin(p) {
        if (commentBusy)
            return
        closeComposer(true)
        pick = p
        openComposer()
    }
    function openComposer() {
        commentError = ""
        commentSent = false
        composer.load(pick.draft || "")
        composer.open = true
        Qt.callLater(composer.focusInput)
    }
    // keep: an unsent text stays as a draft pin (an empty new one goes)
    function closeComposer(keep) {
        if (!pick) {
            composer.open = false
            return
        }
        const text = composer.text
        const p = pick
        pick = null
        composer.open = false
        if (shown)
            viewer.forceActiveFocus() // (the keys are the viewer's again)
        if (!keep || commentSent)
            return
        const list = pins.slice()
        const at = list.findIndex((q) => q.key === p.key)
        if (text.trim() === "" && p.history.length === 0) {
            if (at >= 0) {
                list.splice(at, 1)
                savePins(renumber(list))
            }
            return
        }
        const kept = Object.assign({}, p, { draft: text, isNew: false })
        if (at >= 0) list[at] = kept
        else list.push(kept)
        savePins(list)
    }
    function renumber(list) { // (numbers per page, in order)
        const per = {}
        return list.map((p) => Object.assign({}, p, { n: (per[p.page] = (per[p.page] || 0) + 1) }))
    }
    function sendComment(text) {
        const note = String(text || "").trim()
        const to = target()
        if (!pick || commentBusy || note === "" || !to.id)
            return
        const p = pick, sha = doc.sha
        const msg = compose(doc.name, preview.unit, p.page + 1, p.box, agentPath(doc), note)
        commentBusy = true
        commentError = ""
        // (one client id per comment: a Retry of the same text after an answer that never came
        // isn't posted twice; an edited one is another message)
        const kept = clientIds[p.key]
        const cid = kept && kept.text === msg ? kept.id : ("dc-" + Date.now().toString(36) + "-" + Math.random().toString(36).slice(2, 10))
        clientIds[p.key] = { text: msg, id: cid }
        backend.request("POST", "/threads/" + to.id + "/messages", { text: msg, grant: { push: false, pr: false }, client_id: cid }, (err) => {
            viewer.commentBusy = false
            if (!err)
                delete viewer.clientIds[p.key]
            const here = viewer.shown && viewer.doc.sha === sha
            if (err) {
                const where = (viewer.slides ? qsTr("slide %1") : qsTr("page %1")).arg(p.page + 1)
                if (!here) { // (the viewer was closed meanwhile: it says so where the user is, the text waits on its pin)
                    backend.toast(qsTr("Comment on %1 not sent: %2").arg(where).arg(err))
                    viewer.keepDraft(sha, p, note)
                    return
                }
                if (!viewer.pick || viewer.pick.key !== p.key) {
                    viewer.pick = p
                    viewer.openComposer()
                    composer.text = note
                }
                viewer.commentError = qsTr("Not sent: %1").arg(err)
                return
            }
            const list = (viewer.pinStore[sha] || []).slice()
            const at = list.findIndex((q) => q.key === p.key)
            const done = Object.assign({}, at >= 0 ? list[at] : p, { draft: "", isNew: false })
            done.history = (done.history || []).concat([{ text: note, version: 1 }])
            if (at >= 0) list[at] = done
            else list.push(done)
            const s = Object.assign({}, viewer.pinStore)
            s[sha] = list
            viewer.pinStore = s
            viewer.pinRev++
            if (viewer.pick && viewer.pick.key === p.key) {
                viewer.pick = done
                viewer.commentSent = true // (the pop-up shows "Sent", then goes)
            }
        })
    }
    function keepDraft(sha, p, text) {
        const list = (pinStore[sha] || []).slice()
        const at = list.findIndex((q) => q.key === p.key)
        const kept = Object.assign({}, p, { draft: text, isNew: false })
        if (at >= 0) list[at] = kept
        else list.push(kept)
        const s = Object.assign({}, pinStore)
        s[sha] = list
        pinStore = s
        pinRev++
    }

    // ---- the window ----

    anchors.fill: parent
    color: Ui.sidebar
    opacity: shown ? 1 : 0
    visible: opacity > 0
    z: 190
    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Pages of %1").arg(doc.name || "")
    // (it covers the window: clicks don't reach what's under it)
    // (takes the hover too, so nothing under the viewer lights up or shows its tip)
    MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }

    PdfDocument { id: pdf }
    onPdfUrlChanged: if (pdfUrl !== "") { pdf.source = pdfUrl; pdfLoaded = pdfUrl }

    Keys.onPressed: (e) => {
        const ctrl = e.modifiers & Qt.ControlModifier
        if (e.key === Qt.Key_Escape) viewer.back()
        else if (ctrl && e.key === Qt.Key_C) viewer.copySelection()
        else if (ctrl && (e.key === Qt.Key_0)) viewer.setZoom(1)
        else if (e.key === Qt.Key_Plus || e.key === Qt.Key_Equal) viewer.zoomIn()
        else if (e.key === Qt.Key_Minus) viewer.zoomOut()
        else if (ctrl) return
        else if (e.key === Qt.Key_C && !viewer.doc.viewOnly) viewer.tool = viewer.tool === "comment" ? "select" : "comment"
        else if (e.key === Qt.Key_V) viewer.tool = "select"
        else if (e.key === Qt.Key_PageDown || e.key === Qt.Key_Right) viewer.goTo(viewer.current + 1)
        else if (e.key === Qt.Key_PageUp || e.key === Qt.Key_Left) viewer.goTo(viewer.current - 1)
        else if (e.key === Qt.Key_Home) viewer.goTo(0)
        else if (e.key === Qt.Key_End) viewer.goTo(viewer.pageCount - 1)
        else if (e.key === Qt.Key_Down) viewer.scrollBy(0, 60)
        else if (e.key === Qt.Key_Up) viewer.scrollBy(0, -60)
        else return
        e.accepted = true
    }
    onToolChanged: {
        if (tool !== "comment" && composer.open)
            closeComposer(true)
        if (tool === "comment") { // (a selection isn't what a comment is on)
            selPage = -1
            selText = ""
            selItem = null
        }
    }

    Rectangle { // the bar: the file, the page, the tools
        id: bar
        objectName: "documentBar"
        width: parent.width
        height: 48
        color: Ui.surface
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line }
        Row {
            id: titleRow
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Rectangle {
                width: 28; height: 28; radius: Ui.rowCorner
                anchors.verticalCenter: parent.verticalCenter
                readonly property color tint: viewer.slides ? Ui.warn : Ui.link
                color: "transparent"
                Icon { anchors.centerIn: parent; name: viewer.slides ? "presentation" : "file-text"; size: 18; color: parent.tint }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    objectName: "documentTitle"
                    width: Math.min(implicitWidth, Math.max(120, bar.width - tools.width - 120))
                    textFormat: Text.PlainText
                    text: viewer.doc.name || ""
                    elide: Text.ElideMiddle
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.DemiBold
                }
                Text {
                    objectName: "documentPageLabel"
                    textFormat: Text.PlainText
                    text: viewer.pageCount === 0 ? "" : (viewer.slides ? qsTr("Slide %1 of %2") : qsTr("Page %1 of %2")).arg(viewer.current + 1).arg(viewer.pageCount)
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
        }
        Row {
            id: tools
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            IconButton {
                objectName: "documentCopy"
                visible: viewer.selText !== ""
                icon: "copy"
                tip: qsTr("Copy the selected text"); keys: "Ctrl+C"
                onClicked: viewer.copySelection()
            }
            IconButton {
                objectName: "documentSelectTool"
                icon: "text-cursor"
                active: viewer.tool === "select"
                tip: qsTr("Select text"); keys: "V"
                onClicked: viewer.tool = "select"
            }
            IconButton {
                objectName: "documentCommentTool"
                visible: !viewer.doc.viewOnly
                icon: "message-square-plus"
                active: viewer.tool === "comment"
                tip: qsTr("Comment on a page or a part of it"); keys: "C"
                onClicked: viewer.tool = viewer.tool === "comment" ? "select" : "comment"
            }
            Rectangle { width: 1; height: 18; color: Ui.line; anchors.verticalCenter: parent.verticalCenter }
            IconButton { objectName: "documentZoomOut"; icon: "zoom-out"; tip: qsTr("Zoom out"); keys: "-"; onClicked: viewer.zoomOut() }
            Text {
                objectName: "documentZoom"
                anchors.verticalCenter: parent.verticalCenter
                width: 44
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                text: Math.round(viewer.zoom * 100) + "%"
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Zoom %1%").arg(Math.round(viewer.zoom * 100))
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
            IconButton { objectName: "documentZoomIn"; icon: "zoom-in"; tip: qsTr("Zoom in"); keys: "+"; onClicked: viewer.zoomIn() }
            IconButton { objectName: "documentFitWidth"; icon: "move-horizontal"; tip: qsTr("Fit the width"); keys: "Ctrl+0"; onClicked: viewer.setZoom(1) }
            Rectangle { width: 1; height: 18; color: Ui.line; anchors.verticalCenter: parent.verticalCenter }
            IconButton {
                objectName: "documentViewerDownload"
                icon: save.icon
                iconSize: save.showing ? 11 : 16
                tint: save.ended ? Ui.ok : Ui.text
                tip: save.tip
                onClicked: save.click(() => save.start())
                SaveState { id: save; file: viewer.doc }
            }
            IconButton {
                objectName: "documentClose"
                icon: "x"
                tip: qsTr("Close"); keys: "Esc"
                enabled: !viewer.commentBusy
                opacity: enabled ? 1 : 0.4
                onClicked: viewer.hide()
            }
        }
    }

    Rectangle { // what the comment tool does
        id: hint
        objectName: "documentHint"
        anchors.top: bar.bottom
        width: parent.width
        height: viewer.tool === "comment" ? 30 : 0
        clip: true
        color: Ui.fill
        Behavior on height { NumberAnimation { duration: Ui.fast } }
        Row {
            anchors.centerIn: parent
            spacing: 6
            Icon { name: "message-square-plus"; size: 13; color: Ui.muted; anchors.verticalCenter: parent.verticalCenter }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: (viewer.slides ? qsTr("Click a slide to comment on it, or drag a box around a part of it. The comment goes to %1.")
                                     : qsTr("Click a page to comment on it, or drag a box around a part of it. The comment goes to %1.")).arg(viewer.target().title || qsTr("this chat"))
                color: Ui.text
                font.pixelSize: Ui.fontBody
            }
        }
    }

    ListView { // the pages' thumbnails
        id: thumbs
        objectName: "documentThumbs"
        anchors.top: hint.bottom
        anchors.bottom: parent.bottom
        width: visible ? 128 : 0
        visible: viewer.pageCount > 1 && viewer.width > 720
        clip: true
        spacing: 10
        topMargin: 14
        bottomMargin: 14
        model: viewer.shown ? viewer.pageCount : 0
        currentIndex: viewer.current
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        delegate: Item {
            id: th
            required property int index
            readonly property size pts: pdf.pagePointSize(index)
            width: thumbs.width
            height: frame.height + 18
            Rectangle {
                id: frame
                objectName: "documentThumb"
                anchors.horizontalCenter: parent.horizontalCenter
                width: 88
                height: Math.round(width * Math.max(0.3, Math.min(2, th.pts.height / Math.max(1, th.pts.width))))
                color: "white"
                border.width: th.index === viewer.current ? 2 : 1
                border.color: th.index === viewer.current ? Ui.accent : Ui.line
                Accessible.role: Accessible.Button
                Accessible.name: (viewer.slides ? qsTr("Slide %1") : qsTr("Page %1")).arg(th.index + 1)
                Accessible.onPressAction: viewer.goTo(th.index)
                PdfPageImage {
                    anchors.fill: parent
                    anchors.margins: parent.border.width
                    document: pdf
                    currentFrame: th.index
                    asynchronous: true
                    sourceSize.width: viewer.drawWidth(176, th.pts, 400000)
                    fillMode: Image.PreserveAspectFit
                }
                Rectangle { // comments on it
                    readonly property int count: (viewer.pinRev, viewer.pinsOn(th.index).length)
                    visible: count > 0
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: -5
                    width: 16; height: 16; radius: height / 2
                    color: Ui.accent
                    Text { anchors.centerIn: parent; textFormat: Text.PlainText; text: parent.count; color: Ui.accentText; font.pixelSize: Ui.fontSmall; font.weight: Font.Bold }
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: viewer.goTo(th.index) }
            }
            Text {
                anchors.top: frame.bottom
                anchors.topMargin: 2
                anchors.horizontalCenter: parent.horizontalCenter
                textFormat: Text.PlainText
                text: th.index + 1
                color: th.index === viewer.current ? Ui.strong : Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
    }

    Item { // the pages
        id: pageArea
        anchors.top: hint.bottom
        anchors.bottom: parent.bottom
        anchors.left: thumbs.right
        anchors.right: parent.right

        Flickable {
            id: flick
            objectName: "documentPages"
            anchors.fill: parent
            clip: true
            // (the pointer is the tools': text selection and comment boxes. The wheel scrolls,
            // Ctrl+wheel zooms, and the scroll bars drag)
            interactive: false
            contentWidth: Math.max(width, pageCol.width + 48)
            contentHeight: pageCol.height + 48
            onContentYChanged: viewer.updateCurrent()
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

            Column {
                id: pageCol
                x: Math.max(24, (flick.width - width) / 2)
                y: 24
                spacing: 16
                Repeater {
                    id: pages
                    model: viewer.shown ? viewer.pageCount : 0
                    delegate: Item {
                        id: holder
                        required property int index
                        readonly property size pts: pdf.pagePointSize(index)
                        readonly property Item paperItem: paper
                        // (drawn only near the view)
                        readonly property bool near: y + height > flick.contentY - pageCol.y - flick.height
                                                     && y < flick.contentY - pageCol.y + 2 * flick.height
                        width: viewer.colW
                        height: paper.height
                        Rectangle {
                            id: paper
                            objectName: "documentPage"
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Math.round(viewer.colW * holder.pts.width / Math.max(1, pdf.maxPageWidth))
                            height: Math.round(width * holder.pts.height / Math.max(1, holder.pts.width))
                            color: "white"
                            border.color: Qt.rgba(0, 0, 0, 0.12)
                            readonly property real pxPerPt: width / Math.max(1, holder.pts.width)
                            // (with the Comment tool a page is a button: pressing it comments on the page)
                            Accessible.role: viewer.tool === "comment" ? Accessible.Button : Accessible.Graphic
                            Accessible.name: viewer.tool === "comment"
                                             ? (viewer.slides ? qsTr("Comment on slide %1") : qsTr("Comment on page %1")).arg(holder.index + 1)
                                             : (viewer.slides ? qsTr("Slide %1") : qsTr("Page %1")).arg(holder.index + 1)
                            Accessible.onPressAction: if (viewer.tool === "comment") viewer.openNew(holder.index, null)
                            Loader {
                                anchors.fill: parent
                                active: holder.near
                                sourceComponent: PdfPageImage {
                                    objectName: "documentPageImage"
                                    document: pdf
                                    currentFrame: holder.index
                                    asynchronous: true
                                    fillMode: Image.Stretch
                                    // (at most 4000 px wide and 12 million pixels: a 400% A3, or a
                                    // page far taller than wide, would be a huge image)
                                    sourceSize.width: viewer.drawWidth(Math.min(4000, Math.round(paper.width / viewer.zoom * viewer.renderZoom * Screen.devicePixelRatio)),
                                                                       holder.pts, 12000000)
                                }
                            }
                            // The tools' layer: the selection and the comment box being drawn. Only
                            // near the view, as the page's picture is: a PDF of thousands of pages
                            // would otherwise be thousands of these.
                            Loader {
                                anchors.fill: parent
                                active: holder.near
                                sourceComponent: Item {
                                    // (scrolled far away: its selection goes with it)
                                    Component.onDestruction: if (viewer.selItem === sel) { viewer.selPage = -1; viewer.selText = ""; viewer.selItem = null }

                                    // the selected text
                                    PdfSelection {
                                        id: sel
                                        document: viewer.selPage === holder.index ? pdf : null
                                        page: holder.index
                                        renderScale: paper.pxPerPt
                                        from: selDrag.centroid.pressPosition
                                        to: selDrag.centroid.position
                                        hold: !selDrag.active
                                        onTextChanged: if (viewer.selPage === holder.index) viewer.selText = text
                                    }
                                    Shape {
                                        anchors.fill: parent
                                        visible: viewer.selPage === holder.index
                                        ShapePath {
                                            strokeWidth: -1
                                            fillColor: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.3)
                                            scale: Qt.size(paper.pxPerPt, paper.pxPerPt)
                                            PathMultiline { paths: sel.geometry }
                                        }
                                    }
                                    DragHandler {
                                        id: selDrag
                                        target: null
                                        enabled: viewer.tool === "select"
                                        acceptedDevices: PointerDevice.Mouse | PointerDevice.Stylus | PointerDevice.TouchPad
                                        grabPermissions: PointerHandler.CanTakeOverFromAnything
                                        onActiveChanged: if (active) {
                                            viewer.selPage = holder.index
                                            viewer.selItem = sel
                                            viewer.forceActiveFocus()
                                        }
                                    }
                                    TapHandler { // a click in Select clears the selection
                                        enabled: viewer.tool === "select"
                                        onTapped: { viewer.selPage = -1; viewer.selText = ""; viewer.selItem = null; viewer.forceActiveFocus() }
                                    }

                                    // comments: the box being drawn, the one the pop-up is on, the pins
                                    DragHandler {
                                        id: boxDrag
                                        target: null
                                        enabled: viewer.tool === "comment"
                                        acceptedDevices: PointerDevice.Mouse | PointerDevice.Stylus | PointerDevice.TouchPad | PointerDevice.TouchScreen
                                        grabPermissions: PointerHandler.CanTakeOverFromAnything
                                        property point from
                                        property point to
                                        onActiveChanged: {
                                            if (active) {
                                                from = centroid.pressPosition
                                                to = centroid.position
                                                return
                                            }
                                            const x0 = Math.min(from.x, to.x), y0 = Math.min(from.y, to.y)
                                            viewer.openNew(holder.index, [x0 / paper.width, y0 / paper.height,
                                                                          Math.abs(to.x - from.x) / paper.width, Math.abs(to.y - from.y) / paper.height])
                                        }
                                        onCentroidChanged: if (active) { from = centroid.pressPosition; to = centroid.position }
                                    }
                                    TapHandler {
                                        enabled: viewer.tool === "comment"
                                        onTapped: viewer.openNew(holder.index, null)
                                    }
                                    HoverHandler { cursorShape: viewer.tool === "comment" ? Qt.CrossCursor : Qt.IBeamCursor }
                                    Rectangle { // the box being drawn
                                        visible: boxDrag.active
                                        x: Math.min(boxDrag.from.x, boxDrag.to.x)
                                        y: Math.min(boxDrag.from.y, boxDrag.to.y)
                                        width: Math.abs(boxDrag.to.x - boxDrag.from.x)
                                        height: Math.abs(boxDrag.to.y - boxDrag.from.y)
                                        color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.12)
                                        border.color: Ui.accent
                                        border.width: 2
                                    }
                                }
                            }
                            // (the pins are on every page, near the view or not: they're few)
                            Repeater { // the pins: a box comment's at its corner, a page comment's in the page's top right
                                model: (viewer.pinRev, viewer.pinsOn(holder.index).concat(viewer.pick && viewer.pick.isNew && viewer.pick.page === holder.index ? [viewer.pick] : []))
                                delegate: Item {
                                    id: pinItem
                                    required property var modelData
                                    readonly property bool picked: !!viewer.pick && viewer.pick.key === modelData.key
                                    readonly property var b: modelData.box
                                    anchors.fill: parent
                                    Rectangle { // its box
                                        visible: !!pinItem.b
                                        x: pinItem.b ? pinItem.b[0] * paper.width : 0
                                        y: pinItem.b ? pinItem.b[1] * paper.height : 0
                                        width: pinItem.b ? pinItem.b[2] * paper.width : 0
                                        height: pinItem.b ? pinItem.b[3] * paper.height : 0
                                        color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, pinItem.picked ? 0.14 : 0.06)
                                        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, pinItem.picked ? 1 : 0.5)
                                        border.width: pinItem.picked ? 2 : 1
                                    }
                                    Rectangle { // its number
                                        objectName: "documentPin"
                                        Accessible.role: Accessible.Button
                                        Accessible.name: (draft ? qsTr("Draft comment %1, %2") : qsTr("Comment %1, %2")).arg(n).arg(viewer.pinLabel(pinItem.modelData))
                                        Accessible.onPressAction: viewer.openPin(pinItem.modelData)
                                        readonly property int n: pinItem.modelData.n
                                        readonly property bool draft: (pinItem.modelData.history || []).length === 0
                                        x: pinItem.b ? pinItem.b[0] * paper.width - 11 : paper.width - 34
                                        y: pinItem.b ? pinItem.b[1] * paper.height - 11 : 12
                                        width: 22; height: 22; radius: height / 2
                                        color: draft ? Ui.raised : Ui.accent
                                        border.color: Ui.accent
                                        border.width: draft ? 2 : 0
                                        Text { anchors.centerIn: parent; textFormat: Text.PlainText; text: parent.n; color: parent.draft ? Ui.accentInk : Ui.accentText; font.pixelSize: Ui.fontSmall; font.weight: Font.Bold }
                                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                                        // (ReleaseWithinBounds: the tap is the pin's, not the page's under it too)
                                        TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: viewer.openPin(pinItem.modelData) }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        WheelHandler { // the wheel scrolls (as in the transcript), Ctrl+wheel zooms
            target: null
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                if (event.modifiers & Qt.ControlModifier) {
                    if (event.angleDelta.y !== 0)
                        viewer.setZoom(viewer.zoom * (event.angleDelta.y > 0 ? 1.1 : 1 / 1.1))
                    return
                }
                const touch = event.phase !== Qt.NoScrollPhase && (event.pixelDelta.y !== 0 || event.pixelDelta.x !== 0)
                const dy = touch ? event.pixelDelta.y : event.angleDelta.y
                const dx = touch ? event.pixelDelta.x : event.angleDelta.x
                viewer.scrollBy(-dx, -dy)
            }
        }

        Column { // no pages to show: why
            anchors.centerIn: parent
            width: Math.min(420, parent.width - 40)
            spacing: 10
            visible: (viewer.failed || viewer.pageCount === 0) && !coming.visible
            Spinner { anchors.horizontalCenter: parent.horizontalCenter; size: 18; running: !viewer.failed && viewer.pageCount === 0; visible: running }
            Icon { anchors.horizontalCenter: parent.horizontalCenter; visible: viewer.failed; name: "circle-alert"; size: 22; color: Ui.muted }
            Text {
                objectName: "documentViewerState"
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                visible: viewer.failed
                text: viewer.loadError !== "" ? qsTr("No preview: %1").arg(viewer.loadError) : qsTr("No preview: this PDF can't be opened")
                color: Ui.muted
                font.pixelSize: Ui.fontBody
                wrapMode: Text.Wrap
            }
        }

        Rectangle { // the pages on their way, or why they aren't
            id: coming
            objectName: "documentLoading"
            anchors.centerIn: parent
            visible: !viewer.failed && viewer.pageCount === 0 && !!arriving.info.opened && arriving.phase !== "" && arriving.phase !== "done"
            width: Math.min(360, parent.width - 40)
            height: comingRow.height + 28
            radius: Ui.cardCorner
            color: Ui.raised
            border.color: Ui.line
            Row {
                id: comingRow
                x: 14; y: 14
                spacing: 14
                width: parent.width - 28
                DownloadRing { id: comingRing; download: arriving; size: 52; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - comingRing.width - comingButton.width - 28
                    spacing: 3
                    Text {
                        objectName: "documentLoadingTitle"
                        width: parent.width
                        textFormat: Text.PlainText
                        text: arriving.phase === "running" ? qsTr("Loading the pages") : arriving.phase === "failed" ? qsTr("Couldn't load the pages") : arriving.status
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                    }
                    Text {
                        width: parent.width
                        textFormat: Text.PlainText
                        text: arriving.phase === "failed" ? arriving.status : arriving.sizes
                        color: arriving.phase === "failed" ? Ui.bad : Ui.muted
                        font.pixelSize: Ui.fontSmall
                        font.features: ({ "tnum": 1 })
                        wrapMode: Text.Wrap
                    }
                    Text {
                        width: parent.width
                        visible: text !== ""
                        textFormat: Text.PlainText
                        text: arriving.active ? arriving.pace : arriving.phase === "failed" && arriving.info.received > 0 ? arriving.sizes : ""
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        font.features: ({ "tnum": 1 })
                        elide: Text.ElideRight
                    }
                }
                PrimaryButton {
                    id: comingButton
                    objectName: "documentLoadingButton"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: arriving.active || !!arriving.info.resumable
                    width: visible ? implicitWidth : 0
                    implicitHeight: 30
                    quiet: arriving.phase !== "failed"
                    icon: arriving.active ? "x" : "rotate-ccw"
                    text: arriving.active ? qsTr("Stop") : arriving.again
                    onClicked: arriving.active ? arriving.stop() : arriving.start()
                }
            }
        }

        CanvasComposer {
            id: composer
            objectName: "documentComposer"
            anchors.fill: parent
            regionId: viewer.pick ? viewer.pick.key : ""
            badge: viewer.pick ? String(viewer.pick.n) : ""
            label: viewer.pinLabel(viewer.pick)
            subject: viewer.pinLabel(viewer.pick)
            history: viewer.pick ? (viewer.pick.history || []) : []
            historyNote: before.length === 1 ? qsTr("Sent") : qsTr("%1 sent").arg(before.length)
            toTitle: viewer.target().title
            busy: viewer.commentBusy
            sent: viewer.commentSent
            error: viewer.commentError
            area: [0, 0, width, height]
            // the part (or the page's top), where it is in the view now
            r: (flick.contentX, flick.contentY, viewer.colW, pageCol.x, viewer.pick, viewer.pickRect())
            onSendRequested: (text) => viewer.sendComment(text)
            onCancelRequested: viewer.closeComposer(true)
            onSentShown: { viewer.commentSent = false; viewer.closeComposer(false) }
        }
    }
    function pickRect() {
        if (!pick)
            return null
        const it = pageItem(pick.page)
        if (!it)
            return null
        const paper = it.paperItem
        const b = pick.box || [0.3, 0, 0.4, 0.04]
        const p = paper.mapToItem(composer, b[0] * paper.width, b[1] * paper.height)
        return [p.x, p.y, b[2] * paper.width, b[3] * paper.height]
    }
}
