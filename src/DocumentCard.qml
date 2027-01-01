import QtQuick
import QtQuick.Pdf

// A document in the transcript (PDF, Word, PowerPoint…, switchboard-core:
// docs/site/reference/client-contract.md, "Document previews"): its first page, its page count,
// its name, and a Download button. The server keeps a PDF of it (the preview): the card draws
// that PDF's first page itself (QtPdf, from the app's cache; nothing in the PDF runs, and its
// links are never followed), and a click opens it in the page viewer (DocumentViewer). While
// the server makes it, "Preparing preview…"; when it couldn't, or the PDF won't open here,
// "No preview: …", and the card is the file chip it was (a click opens the file).
// file: {sha, name, mime, size, preview: {state, sha, pages, unit, size, error}, path, from}
Rectangle {
    id: card
    objectName: "documentCard"
    property var file: ({})
    property real maxWidth: 260
    signal openDocument(var doc)

    readonly property var preview: file && file.preview ? file.preview : ({})
    readonly property bool slides: preview.unit === "slide"
    readonly property string unitWord: slides ? qsTr("slide") : qsTr("page")
    // a preview this big waits for a click before it's downloaded
    readonly property real autoLimit: 25 * 1024 * 1024
    readonly property bool big: preview.state === "ready" && Number(preview.size || 0) > autoLimit
    property bool asked: false // (a big one: the user asked for it, and it's here)
    property string pdfUrl: ""
    property string pdfSha: "" // (the preview pdfUrl holds)
    property string fetchError: ""
    property bool fetching: false
    property var alive: ({ yes: true }) // (a download answering after the card went sets nothing)
    Component.onDestruction: alive.yes = false

    DownloadInfo { // a big preview the user asked for
        id: arriving
        kind: "Pages"
        file: card.big ? { sha: card.preview.sha, name: card.pdfName, size: card.preview.size, mime: "application/pdf" } : ({})
        onPhaseChanged: if (phase === "done" && card.pdfUrl === "") { card.asked = true; card.pdfSha = sha; card.pdfUrl = info.url }
    }
    DownloadInfo { id: original; file: card.phase === "failed" ? card.file : ({}) } // (no preview: a click opens the file)

    // pending | ready | big (not downloaded yet) | coming (on its way, stopped or failed) | loading | failed
    readonly property string phase: {
        if (preview.state === "pending") return "pending"
        if (preview.state !== "ready" || !preview.sha) return "failed"
        if (fetchError !== "" || docStatus === PdfDocument.Error) return "failed"
        if (big && !asked && pdfUrl === "") return arriving.phase !== "" && arriving.phase !== "done" && arriving.info.opened ? "coming" : "big"
        if (docStatus === PdfDocument.Ready && firstPage.item && firstPage.item.status === Image.Ready) return "ready"
        return "loading"
    }
    readonly property string failure: {
        if (phase !== "failed") return ""
        if (preview.state === "ready" && preview.sha) {
            if (fetchError !== "") return qsTr("No preview: couldn't download it (%1)").arg(fetchError)
            return qsTr("No preview: this PDF can't be opened")
        }
        return preview.error ? qsTr("No preview: %1").arg(preview.error) : qsTr("No preview")
    }
    readonly property int pages: Number(preview.pages) > 0 ? Number(preview.pages) : docStatus === PdfDocument.Ready ? doc.pageCount : 0
    readonly property string pagesText: pages <= 0 ? "" : slides ? (pages === 1 ? qsTr("1 slide") : qsTr("%1 slides").arg(pages))
                                                                 : (pages === 1 ? qsTr("1 page") : qsTr("%1 pages").arg(pages))
    readonly property string ext: {
        const n = String(file.name || ""), i = n.lastIndexOf(".")
        return i > 0 && n.length - i <= 6 ? n.slice(i + 1).toUpperCase() : ""
    }
    // the cache's name for the preview PDF (the file's own name for a PDF)
    readonly property string pdfName: {
        const n = String(file.name || "document"), i = n.lastIndexOf(".")
        return (i > 0 ? n.slice(0, i) : n) + ".pdf"
    }
    // what the viewer gets: the file, the PDF here, and where comments on it go
    function documentInfo() {
        return Object.assign({}, file, { pdfUrl: pdfUrl, pdfName: pdfName, thread: file.thread || backend.threadId })
    }

    function fetch() {
        if (fetching || pdfUrl !== "" || preview.state !== "ready" || !preview.sha)
            return
        fetching = true
        fetchError = ""
        const a = alive, sha = preview.sha
        backend.fetchDocument(sha, pdfName, (url, err) => {
            if (!a.yes)
                return
            card.fetching = false
            if (sha !== card.preview.sha) // (another preview meanwhile: its own fetch)
                return card.fetch()
            if (url) {
                card.pdfSha = sha
                card.pdfUrl = url
            } else
                card.fetchError = err || qsTr("unknown error")
        })
    }
    // a new preview (made, or the file sent again): start again
    onPreviewChanged: {
        if (pdfUrl !== "" && preview.state === "ready" && preview.sha === pdfSha)
            return
        pdfUrl = ""
        pdfSha = ""
        fetchError = ""
        asked = false
        if (preview.state === "ready" && (!big || asked))
            fetch()
    }
    Component.onCompleted: if (preview.state === "ready" && !big) fetch()

    function open() {
        if (phase === "ready" || phase === "loading")
            card.openDocument(documentInfo())
        else if (phase === "big" || phase === "coming")
            arriving.start()
        else
            original.start() // (no preview: the file itself, as its chip did)
    }

    // (its source only ever changes to another file, never to "": QtPdf warns on that)
    PdfDocument { id: doc }
    property string docLoaded: "" // (the pdfUrl the PdfDocument was last given)
    onPdfUrlChanged: if (pdfUrl !== "") { doc.source = pdfUrl; docLoaded = pdfUrl }
    readonly property int docStatus: pdfUrl !== "" && docLoaded === pdfUrl ? doc.status : PdfDocument.Null

    readonly property real thumbW: Math.min(maxWidth, 260) - 2
    // the first page's shape (a slide is wide, a page tall), cut at 190 px high
    readonly property real aspect: {
        if (docStatus === PdfDocument.Ready && doc.pageCount > 0) {
            const s = doc.pagePointSize(0)
            if (s.width > 0) return Math.max(0.35, Math.min(1.6, s.height / s.width))
        }
        return slides ? 9 / 16 : 1.294
    }
    // the first page's width over its height, as the PDF says (uncut: what its picture is drawn by)
    readonly property real firstRatio: {
        if (docStatus === PdfDocument.Ready && doc.pageCount > 0) {
            const s = doc.pagePointSize(0)
            if (s.width > 0 && s.height > 0) return s.width / s.height
        }
        return 1
    }
    readonly property real thumbH: phase === "ready" || phase === "loading" ? Math.min(190, Math.round(thumbW * aspect)) : phase === "coming" ? 168 : 86

    implicitWidth: thumbW + 2
    implicitHeight: thumbArea.height + footer.height + 1
    radius: Ui.cardCorner
    color: hover.hovered ? Qt.tint(Ui.raised, Ui.lit) : Ui.raised
    border.color: hover.hovered ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.45) : Ui.line
    clip: true
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Behavior on border.color { ColorAnimation { duration: Ui.fast } }
    scale: tap.pressed ? 0.985 : 1
    Behavior on scale { NumberAnimation { duration: Ui.fast } }
    Accessible.role: Accessible.Button
    Accessible.name: (file.name || "") + (pagesText ? ", " + pagesText : "")
    Accessible.description: phase === "pending" ? qsTr("Preparing preview…") : phase === "failed" ? failure
                          : phase === "coming" ? arriving.status : phase === "big" ? qsTr("Show the preview (%1)").arg(Ui.fileSize(preview.size)) : ""
    Accessible.onPressAction: card.open()

    Item { // the first page, or what's happening to it
        id: thumbArea
        objectName: "documentThumb"
        x: 1; y: 1
        width: card.thumbW
        height: card.thumbH
        clip: true
        Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        Rectangle { anchors.fill: parent; color: Ui.light ? "#f4f4f2" : Qt.rgba(1, 1, 1, 0.05) }
        Rectangle { // the paper (a page is drawn on nothing)
            anchors.fill: firstPage
            color: "white"
            visible: card.phase === "ready"
        }
        Loader { // (only with a PDF to draw: an image without one asks for a URL that isn't there)
            id: firstPage
            width: parent.width
            height: Math.round(parent.width * card.aspect)
            active: card.docStatus === PdfDocument.Ready
            sourceComponent: PdfPageImage {
                objectName: "documentFirstPage"
                document: doc
                currentFrame: 0
                asynchronous: true
                // (twice the card's width, and never over 2 million pixels: a PDF sets its page's
                // shape, and one far taller than wide would be a huge picture)
                sourceSize.width: Math.max(1, Math.floor(Math.min(firstPage.width * 2, Math.sqrt(2000000 * card.firstRatio))))
                fillMode: Image.PreserveAspectFit
                opacity: status === Image.Ready ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
            }
        }
        Rectangle { // the page's edge against the card when it's cut
            anchors.bottom: parent.bottom
            width: parent.width; height: 1
            color: Ui.line
        }
        Column { // preparing, too big to fetch unasked, or no preview
            anchors.centerIn: parent
            width: parent.width - 28
            spacing: 6
            visible: card.phase !== "ready" && card.phase !== "coming"
            Spinner {
                anchors.horizontalCenter: parent.horizontalCenter
                size: 16
                running: card.phase === "pending" || card.phase === "loading"
                visible: running
            }
            Icon {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: card.phase === "failed" || card.phase === "big"
                name: card.phase === "failed" ? "circle-alert" : "download"
                size: 18
                color: card.phase === "failed" ? Ui.muted : Ui.accentInk
            }
            Text {
                objectName: "documentState"
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                visible: text !== ""
                text: card.phase === "pending" ? qsTr("Preparing preview…")
                    : card.phase === "failed" ? card.failure
                    : card.phase === "big" ? qsTr("Show the preview (%1)").arg(Ui.fileSize(card.preview.size)) : ""
                color: card.phase === "big" ? Ui.accentInk : Ui.muted
                font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideRight
            }
        }
    }

    Column { // the pages on their way
        objectName: "documentComing"
        anchors.centerIn: thumbArea
        width: thumbArea.width - 28
        spacing: 8
        visible: card.phase === "coming"
        DownloadRing { anchors.horizontalCenter: parent.horizontalCenter; download: arriving; size: 52 }
        Column {
            width: parent.width
            spacing: 2
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                text: arriving.sizes
                color: Ui.strong
                font.pixelSize: Ui.fontSmall
                font.weight: Font.Medium
                font.features: ({ "tnum": 1 })
            }
            Text {
                objectName: "documentComingState"
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                text: arriving.phase === "running" && arriving.pace !== "" ? arriving.pace : arriving.status
                color: arriving.phase === "failed" ? Ui.bad : Ui.muted
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
                font.features: ({ "tnum": 1 })
            }
        }
        PrimaryButton {
            objectName: "documentComingButton"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: arriving.active || !!arriving.info.resumable
            implicitHeight: 28
            quiet: arriving.phase !== "failed"
            icon: arriving.active ? "x" : "rotate-ccw"
            text: arriving.active ? qsTr("Stop") : arriving.again
            onClicked: arriving.active ? arriving.stop() : arriving.start()
        }
    }

    Item {
        id: footer
        x: 1
        anchors.top: thumbArea.bottom
        width: card.thumbW
        height: 52
        Rectangle { // the type badge
            id: badge
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            width: 32; height: 32
            radius: Ui.rowCorner
            readonly property color tint: card.slides ? Ui.warn : Ui.link
            color: "transparent"
            Icon { anchors.centerIn: parent; name: card.slides ? "presentation" : "file-text"; size: 19; color: badge.tint }
        }
        Column {
            anchors.left: badge.right
            anchors.leftMargin: 10
            anchors.right: dl.left
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                objectName: "documentName"
                width: parent.width
                textFormat: Text.PlainText
                text: card.file.name || ""
                elide: Text.ElideMiddle
                color: Ui.strong
                font.pixelSize: Ui.fontBody
                font.weight: Font.Medium
            }
            Text {
                objectName: "documentFacts"
                width: parent.width
                textFormat: Text.PlainText
                text: original.showing || original.phase === "failed" ? [original.status, original.sizes].filter((s) => s !== "").join(" · ") : [card.pagesText, card.ext, Ui.fileSize(card.file.size || 0)].filter((s) => s !== "").join(" · ")
                elide: Text.ElideRight
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
        IconButton {
            id: dl
            objectName: "documentDownload"
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            icon: save.icon
            iconSize: save.showing ? 11 : 15
            tint: save.ended ? Ui.ok : Ui.muted
            tip: save.tip
            onClicked: save.click(() => save.start())
            SaveState { id: save; file: card.file }
        }
    }

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { id: tap; onTapped: card.open() }
}
