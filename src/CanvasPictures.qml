import QtQuick

// A design canvas's sections, artboards or all of it as pictures. Its page draws each one again on
// its own as a PNG (canvas.js: no canvas marks, twice its size, optionally a Switchboard footer);
// here it is asked for, waited for, and copied or saved (Clipboard, CanvasExport check it's one).
// One at a time. It always ends with a message: done, or why not, drawMs after it was asked for
// at the latest, and at once when the page is loaded again or stops.
//   what: { id: "A" or "A3", name: as a message says it, file: as a file's name does }
Item {
    id: pics
    property var page: null     // the SandboxView the canvas is in
    property string shown: ""   // the artifact and version on it
    property var fileName: (part, ext) => part + "." + ext // the file's name for a part ("": all of it)
    property int drawMs: 20000
    readonly property bool busy: job !== null
    property var job: null      // { not, what, token, asking, done }: what is being drawn
    signal said(string message, string action, var run, bool stay)

    onShownChanged: fail(qsTr("the artifact changed."))
    onPageChanged: fail(qsTr("the page was closed."))
    Connections {
        target: pics.page
        function onPageUrlChanged() { pics.fail(qsTr("the page was loaded again. Try once more.")) }
        function onStoppedChanged() { if (pics.page.stopped) pics.fail(qsTr("the page stopped working.")) }
    }

    function copy(what, brand) {
        draw(qsTr("Not copied: %1"), what, brand, (x) => {
            const err = clipboard.copyImage(x.data, fileName(what.file, "png"))
            said(err ? qsTr("Not copied: %1").arg(err) : what.name ? qsTr("Copied %1 as an image").arg(what.name) : qsTr("Copied the artboard as an image"), "", null, false)
        })
    }
    function savePng(what, brand) {
        draw(qsTr("Not saved: %1"), what, brand, (x) => {
            const file = backend.downloadPath(fileName(what.file, "png"))
            saved(file, canvasExport.savePng(file, x.data))
        })
    }
    // one page for each of whats; part: the file's name for them all ("": the whole canvas)
    function savePdf(whats, part, brand) {
        if (stillDrawing())
            return
        const file = backend.downloadPath(fileName(part, "pdf"))
        const err = canvasExport.startPdf(file, fileName(part, "pdf").slice(0, -4))
        if (err) {
            saved(file, err)
            return
        }
        const next = (i) => {
            if (i === whats.length) {
                saved(file, canvasExport.finishPdf())
                return
            }
            if (whats.length > 1)
                said(qsTr("Drawing %1 (%2 of %3)…").arg(whats[i].name).arg(i + 1).arg(whats.length), qsTr("Cancel"), () => pics.cancel(), true)
            draw(qsTr("Not saved: %1"), whats[i], brand, (x) => {
                // (a page before scale is an older server's: it draws at twice the size)
                const why = canvasExport.addPage(x.data, typeof x.scale === "number" && x.scale > 0 ? x.scale : 2)
                if (why)
                    saved(file, why)
                else
                    next(i + 1)
            })
        }
        next(0)
    }
    function saved(file, err) {
        const name = decodeURIComponent(file.slice(file.lastIndexOf("/") + 1))
        if (err)
            said(qsTr("Not saved: %1").arg(err), "", null, false)
        else
            said(qsTr("Saved %1 to Downloads").arg(name), qsTr("Show in folder"), () => backend.showInFolder(file), false)
    }
    function stillDrawing() {
        if (job)
            said(job.what.name ? qsTr("Still drawing %1…").arg(job.what.name) : qsTr("Still drawing the artboard…"), qsTr("Cancel"), () => pics.cancel(), false)
        return job !== null
    }
    function cancel() {
        if (!job)
            return
        end()
        canvasExport.cancelPdf()
        said(qsTr("Cancelled"), "", null, false)
    }

    function draw(not, what, brand, done) {
        if (stillDrawing())
            return
        const j = { not: not, what: what, token: "", asking: true, done: done }
        job = j
        if (!page || page.stopped) {
            fail(page ? qsTr("the page stopped working.") : notDrawn)
            return
        }
        deadline.restart()
        poll.restart()
        page.runJavaScript("window.sbCanvas && window.sbCanvas.snapshot ? window.sbCanvas.snapshot(" + JSON.stringify(what.id) + "," + JSON.stringify({ brand: !!brand }) + ") : ''", (t) => {
            if (pics.job !== j) // (given up meanwhile)
                return
            if (typeof t !== "string" || !/^[a-z0-9]{1,24}$/.test(t)) {
                pics.fail(pics.notDrawn)
                return
            }
            j.token = t
            j.asking = false
        })
    }
    readonly property string notDrawn: qsTr("it couldn't be drawn.")
    function end() {
        job = null
        poll.stop()
        deadline.stop()
    }
    function fail(why) {
        if (!job)
            return
        const not = job.not
        end()
        canvasExport.cancelPdf()
        said(not.arg(why), "", null, false)
    }
    Timer { id: deadline; interval: pics.drawMs; onTriggered: pics.fail(qsTr("the page didn't answer. Try again.")) }
    Timer {
        id: poll
        interval: 100
        repeat: true
        onTriggered: {
            const j = pics.job
            if (j.asking)
                return
            j.asking = true
            pics.page.runJavaScript("JSON.stringify(window.sbCanvas.snapshotResult(" + JSON.stringify(j.token) + "))", (r) => {
                if (pics.job !== j)
                    return
                j.asking = false
                if (r === "null")
                    return
                let x = null
                try { x = JSON.parse(r) } catch (e) {}
                if (!x || !x.ok || typeof x.data !== "string") {
                    pics.fail(x && typeof x.error === "string" ? x.error.slice(0, 120) : pics.notDrawn)
                    return
                }
                pics.end()
                j.done(x)
            })
        }
    }
}
