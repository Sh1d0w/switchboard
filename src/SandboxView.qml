import QtQuick
import QtWebEngine

// Shows an HTML artifact or a mermaid diagram in the preview sandbox (PreviewSandbox): no
// network, no local files, no storage, no popups, no permissions. A page can't open
// anything by itself: a link it navigates to is only offered (linkRequested), and the
// user decides in the app's own UI.
//
// An HTML page that asks for the app's theme (<meta name="switchboard-theme" content="app">)
// gets its colours as CSS variables (PreviewSandbox::themed) and the theme's background; a
// theme change is pushed into the open page, one way, without reloading it, so a running
// page (a game) keeps its state. Other pages keep their own look, on white.
//
// Nothing half-drawn shows. A cover in the page's own background sits over the view from the
// moment a page is asked for until the page has drawn a whole frame (two animation frames after
// it loaded), then fades out: a large page is painted while it is still being read, and the
// first frames showed it raw. And when the window stops drawing (another workspace, minimised,
// hidden), the view is hidden with it and shown again behind the cover when the window draws
// again: the frame it had is gone by then, and it showed black until the page changed.
WebEngineView {
    id: view
    property string kind: "html"   // html | mermaid | pr (a request's description: the app's look, its media)
    property string source: ""
    readonly property bool themedPage: kind === "html" && preview.optsIn(source)
    readonly property bool covered: cover.opacity > 0 // (tests: the page isn't shown yet)
    property bool parked: false // hidden while the window doesn't draw
    property string paintToken: "" // the page's "drawn" line asked for last
    property bool framed: false // the page asked for last has drawn a frame of its own
    property bool overdue: false // covered for the longest while, not drawn yet: shown at its first frame
    property int framesToGo: 0 // the window's frames still to wait before the cover goes
    signal linkRequested(string url)
    signal escapeUnhandled() // Esc in the page, and the page didn't use it (preventDefault)
    signal keyPressed()      // another key the user pressed in the page
    property string keyToken: "" // the key and height scripts' lines for the page loaded last (keyScript)
    property real pageHeight: 0 // a "pr" page's own height (on a busy machine contentsSize can stay the view's for good)

    profile: preview.profile
    backgroundColor: kind === "mermaid" || kind === "pr" || themedPage ? Ui.bg : "white"
    settings.localContentCanAccessRemoteUrls: false
    settings.localContentCanAccessFileUrls: false
    settings.localStorageEnabled: false
    settings.javascriptCanOpenWindows: false
    settings.javascriptCanAccessClipboard: false
    settings.javascriptCanPaste: false
    settings.allowRunningInsecureContent: false
    settings.pluginsEnabled: false
    settings.pdfViewerEnabled: false
    settings.screenCaptureEnabled: false
    settings.webGLEnabled: false
    settings.navigateOnDropEnabled: false
    settings.unknownUrlSchemePolicy: WebEngineSettings.DisallowUnknownUrlSchemes
    // Each document says when it has drawn its first frame (its address, so an older page's
    // line counts for nothing): until then the view still shows the page before it.
    userScripts.collection: scripts("")
    function scripts(token) {
        const frame = {
            name: "sb-frame",
            sourceCode: "requestAnimationFrame(function(){requestAnimationFrame(function(){console.info('sb-frame '+location.href)})})",
            injectionPoint: WebEngineScript.DocumentCreation,
            worldId: WebEngineScript.MainWorld
        }
        return token === "" ? [frame] : kind === "pr" ? [frame, keyScript(token), heightScript(token)] : [frame, keyScript(token)]
    }
    // The user's keys in the page, as the app sees them: Esc the page didn't take for itself (a
    // page's own handlers run first, the window's last: whether it was taken is known once the
    // event is done), and any other key. The page can't say either: the script runs in its own
    // world (the page's scripts can't reach its code or the token), counts only events the
    // browser made from a real key (isTrusted), and signs its lines with a token new for every
    // load. In the main frame only (user scripts aren't run in frames): a canvas or a page has
    // its keys there.
    function keyScript(token) {
        return {
            name: "sb-keys",
            sourceCode: "addEventListener('keydown',function(e){if(!e.isTrusted)return;"
                + "if(e.key==='Escape'){if(!e.repeat&&!e.ctrlKey&&!e.altKey&&!e.metaKey&&!e.shiftKey)setTimeout(function(){if(!e.defaultPrevented)console.info('sb-escape " + token + "')},0)}"
                + "else console.info('sb-key " + token + "')},true)",
            injectionPoint: WebEngineScript.DocumentCreation,
            worldId: WebEngineScript.ApplicationWorld
        }
    }

    // The page's height, at first and whenever it changes (a picture loaded, the view's width).
    function heightScript(token) {
        return {
            name: "sb-height",
            sourceCode: "new ResizeObserver(function(){console.info('sb-height " + token + " '+Math.round(document.documentElement.getBoundingClientRect().height))}).observe(document.documentElement)",
            injectionPoint: WebEngineScript.DocumentReady,
            worldId: WebEngineScript.ApplicationWorld
        }
    }

    function esc(s) { return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }

    function page() {
        if (kind !== "mermaid")
            return themedPage ? preview.themed(source, theme) : source
        const c = (x) => x.toString()
        return "<!doctype html><meta charset=utf-8><style>html,body{margin:0;background:" + c(Ui.bg) + ";color:" + c(Ui.text) + ";font-family:sans-serif}"
            + "#d{padding:20px}#d pre{margin:0;text-align:center}#d svg{height:auto}"
            + "#e{color:" + c(Ui.bad) + ";padding:20px;white-space:pre-wrap;font:13px monospace}</style>"
            + "<div id=d><pre class=mermaid>" + esc(source) + "</pre></div><div id=e></div>"
            + "<script src=\"/mermaid.min.js\"></script><script>"
            + "mermaid.initialize({startOnLoad:false,securityLevel:'strict',theme:'base',themeVariables:{"
            + "darkMode:true,background:'" + c(Ui.bg) + "',primaryColor:'" + c(Ui.surface) + "',primaryTextColor:'" + c(Ui.strong)
            + "',primaryBorderColor:'" + c(Ui.accent) + "',lineColor:'" + c(Ui.muted) + "',textColor:'" + c(Ui.text)
            + "',edgeLabelBackground:'" + c(Ui.surface) + "',fontSize:'15px',fontFamily:'sans-serif'}});"
            + "mermaid.run({querySelector:'.mermaid'}).catch(err=>{document.getElementById('e').textContent=String(err&&err.message||err)})"
            + "</script>"
    }

    property url pageUrl
    property bool inPlace: false // the next source is the open plan's next version: its page takes it without a load
    property string pushedTheme: "" // the theme the page has (baked in, or pushed last)
    function reload() {
        stopped = false
        framed = false
        overdue = false
        coverUp()
        pushedTheme = themedPage ? preview.themeScript(theme) : ""
        keyToken = Math.random().toString(36).slice(2) + Math.random().toString(36).slice(2)
        view.userScripts.collection = view.scripts(view.keyToken)
        pageUrl = preview.page(page(), kind)
        url = pageUrl
    }

    // ---- the cover ----
    // Over the view, not in it (a sibling in the same place), so it stays while the view is
    // hidden. Never takes input, except the reload offered on it when the page stopped.
    property bool stopped: false // the page's renderer ended (crashed, killed): a reload is offered
    property int settleMs: 700 // how long a loaded page may take to draw before it shows anyway (tests)
    property int longestMs: 3500 // how long anything is covered while it shows (tests)
    property bool refocus: false // the page had the keyboard when the window stopped drawing
    Rectangle {
        id: cover
        parent: view.parent
        x: view.x; y: view.y; width: view.width; height: view.height
        z: view.z + 1
        color: view.backgroundColor
        visible: opacity > 0
        Rectangle {
            objectName: "sandboxStopped"
            // (a renderer that ended; or a page that hasn't drawn its first frame by the longest
            // cover, as one stuck in a script: lifting the cover would show the page before it)
            visible: view.stopped || (view.overdue && !view.parked)
            anchors.centerIn: parent
            width: stoppedRow.implicitWidth + 32
            height: stoppedRow.implicitHeight + 24
            radius: Ui.cardCorner
            color: Ui.raised
            border.color: Ui.line
            Row {
                id: stoppedRow
                anchors.centerIn: parent
                spacing: 14
                Icon { name: "circle-alert"; size: 16; color: Ui.warn; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: view.stopped ? qsTr("The page stopped working.") : qsTr("The page is still loading.")
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                }
                PrimaryButton {
                    objectName: "sandboxReload"
                    anchors.verticalCenter: parent.verticalCenter
                    quiet: true
                    icon: "refresh-cw"
                    text: qsTr("Reload")
                    onClicked: view.reload()
                }
            }
        }
    }
    NumberAnimation { id: reveal; target: cover; property: "opacity"; to: 0; duration: 140; easing.type: Easing.OutCubic }
    // Covered from now until the page has drawn. Not for longer than a few seconds while it
    // shows (a load that never ends: what it has drawn shows), but never before its first frame
    // of its own (a page busy in a long script: the view would show the page before it).
    function coverUp() {
        reveal.stop()
        cover.opacity = 1
        paintToken = ""
        framesToGo = 0
        settle.stop()
        if (parked || stopped)
            longest.stop()
        else
            longest.restart()
    }
    // the page has loaded (or came back): uncovered once it has drawn a frame, or after a
    // while however it went (a page busy in a loop still shows). Not while hidden: nothing
    // draws then, and its return asks again.
    function whenDrawn() {
        if (parked || stopped)
            return
        const token = Math.random().toString(36).slice(2)
        paintToken = token
        settle.restart()
        view.runJavaScript("requestAnimationFrame(function(){requestAnimationFrame(function(){console.info('sb-painted " + token + "')})})")
    }
    // (never while hidden: the view would come back to no cover and show black)
    function uncover() {
        if (parked || stopped)
            return
        settle.stop()
        longest.stop()
        paintToken = ""
        framesToGo = 0
        overdue = false
        if (cover.opacity > 0 && !reveal.running)
            reveal.start()
    }
    // The page has drawn: the window takes a few frames more to show that frame instead of the
    // one before (another page's, when one replaces another), then the cover goes.
    function uncoverSoon() {
        if (parked || stopped)
            return
        settle.stop()
        framesToGo = 3
        const w = view.Window.window
        if (w)
            w.update()
    }
    Connections {
        target: view.framesToGo > 0 ? view.Window.window : null
        function onFrameSwapped() {
            if (--view.framesToGo === 0)
                view.uncover()
            else
                view.Window.window.update()
        }
    }
    Timer { id: settle; interval: view.settleMs; onTriggered: view.uncover() }
    Timer {
        id: longest
        interval: view.longestMs
        onTriggered: {
            if (view.framed)
                view.uncover()
            else
                view.overdue = true
        }
    }
    function samePage(url) {
        return url.toString().replace(/#.*$/, "") === pageUrl.toString().replace(/#.*$/, "")
    }
    Connections { // (its target is its parent, the view)
        function onJavaScriptConsoleMessage(level, message, line, sourceId) {
            if (view.paintToken !== "" && message === "sb-painted " + view.paintToken) {
                view.uncoverSoon()
            } else if (view.keyToken !== "" && message === "sb-escape " + view.keyToken) {
                view.escapeUnhandled()
            } else if (view.keyToken !== "" && message === "sb-key " + view.keyToken) {
                view.keyPressed()
            } else if (view.keyToken !== "" && message.startsWith("sb-height " + view.keyToken + " ")) {
                view.pageHeight = Number(message.split(" ")[2])
            } else if (message.startsWith("sb-frame ") && view.samePage(message.slice(9))) {
                view.framed = true
                if (view.overdue && view.covered && !view.parked && !view.stopped) {
                    view.overdue = false
                    view.uncoverSoon()
                }
            }
        }
    }
    onRenderProcessTerminated: (status, code) => {
        stopped = true
        coverUp()
    }
    // The window stops drawing: the view goes hidden with it (Chromium is told), and comes back
    // on the window's first frame after. A stop while the window still shows (it happens: an
    // output turned off and on, a window covering it) ends on the next frame the same way, so
    // the page is never left hidden in a window that draws.
    Connections {
        target: view.Window.window
        function onSceneGraphAboutToStop() {
            if (view.parked)
                return
            view.refocus = view.activeFocus
            view.parked = true
            view.coverUp()
            view.visible = false
            // (the signal comes from the render thread, queued: the window may be back already,
            // and drawing nothing new. A frame is asked for, so the view comes back with it.)
            const w = view.Window.window
            if (w)
                w.update()
        }
    }
    Connections {
        target: view.parked ? view.Window.window : null
        function onAfterAnimating() {
            view.parked = false
            view.coverUp() // (before it shows: its old frame is gone)
            view.visible = true
            if (view.refocus) {
                view.refocus = false
                view.forceActiveFocus()
            }
            if (!view.loading)
                view.whenDrawn()
        }
    }
    // while hidden, a frame is asked for now and then: a window that draws ends it at once
    Timer {
        running: view.parked
        interval: 1000
        repeat: true
        onTriggered: if (view.Window.window) view.Window.window.update()
    }
    // source and kind are set together on creation: render once (a timer, not Qt.callLater:
    // it goes with the view, so a view closed meanwhile isn't called)
    Timer { id: reloadSoon; interval: 0; onTriggered: view.reload() }
    Timer { id: pushSoon; interval: 0; onTriggered: view.pushTheme() }
    onSourceChanged: {
        if (!inPlace) {
            reloadSoon.restart()
            return
        }
        inPlace = false
        const next = source
        runJavaScript("sbPlan.update(" + JSON.stringify(next) + ")", (took) => { if (took !== true && source === next) reloadSoon.restart() })
    }
    onKindChanged: reloadSoon.restart()
    function pushTheme() {
        // While loading, the new document may not exist yet and the push would be lost: it
        // waits for LoadSucceeded. And a push counts only once the page took it (the script
        // answers true when it found the page's theme), so one that missed is tried again.
        if (!themedPage || loading)
            return
        const js = preview.themeScript(theme)
        if (js !== pushedTheme)
            runJavaScript(js, function(took) { if (took === true && preview.themeScript(theme) === js) view.pushedTheme = js })
    }
    Connections {
        target: theme
        function onChanged() {
            if (view.kind === "mermaid")
                reloadSoon.restart()
            else
                pushSoon.restart()
        }
    }
    // (a theme change while the page was loading reaches it once it has loaded)
    // (a load of a page replaced since says nothing about the one asked for now)
    onLoadingChanged: (info) => {
        if (!samePage(info.url))
            return
        if (info.status === WebEngineLoadingInfo.LoadSucceededStatus) {
            pushTheme()
            whenDrawn()
        } else if (info.status === WebEngineLoadingInfo.LoadFailedStatus || info.status === WebEngineLoadingInfo.LoadStoppedStatus) {
            uncover()
        }
    }

    onNavigationRequested: (request) => {
        if (request.url.toString() === view.pageUrl.toString() && request.navigationType !== WebEngineNavigationRequest.LinkClickedNavigation)
            return // the page itself
        const u = request.url.toString()
        if (request.isMainFrame && u.startsWith(view.pageUrl.toString().replace(/#.*$/, "") + "#"))
            return // a link within the page (a plan's "see Risks"): it only scrolls, nothing loads
        request.reject()
        // a web or artifact link: only right after the user's own input, never a script's own (it
        // could raise or swap the offer unasked; WebEngine calls a script's navigation a link click too)
        if (/^(https?:\/\/|artifact:)/i.test(u) && request.isMainFrame && request.navigationType === WebEngineNavigationRequest.LinkClickedNavigation && preview.userJustActed())
            view.linkRequested(u)
    }
    onNewWindowRequested: (request) => {
        const u = request.requestedUrl.toString()
        if (/^https?:\/\//.test(u) && request.userInitiated)
            view.linkRequested(u)
    }
    onPermissionRequested: (permission) => permission.deny()
    onFileDialogRequested: (request) => { request.accepted = true; request.dialogReject() }
    onJavaScriptDialogRequested: (request) => { request.accepted = true; request.dialogReject() }
    onContextMenuRequested: (request) => { request.accepted = true }
}
