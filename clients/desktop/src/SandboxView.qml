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
WebEngineView {
    id: view
    property string kind: "html"   // html | mermaid
    property string source: ""
    readonly property bool themedPage: kind === "html" && preview.optsIn(source)
    signal linkRequested(string url)

    profile: preview.profile
    backgroundColor: kind === "mermaid" || themedPage ? Ui.bg : "white"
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
    property string pushedTheme: "" // the theme the page has (baked in, or pushed last)
    function reload() {
        pushedTheme = themedPage ? preview.themeScript(theme) : ""
        pageUrl = preview.page(page(), kind)
        url = pageUrl
    }
    // source and kind are set together on creation: render once
    onSourceChanged: Qt.callLater(reload)
    onKindChanged: Qt.callLater(reload)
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
                Qt.callLater(view.reload)
            else
                Qt.callLater(view.pushTheme)
        }
    }
    // (a theme change while the page was loading reaches it once it has loaded)
    onLoadingChanged: (info) => { if (info.status === WebEngineLoadingInfo.LoadSucceededStatus) pushTheme() }

    onNavigationRequested: (request) => {
        if (request.url.toString() === view.pageUrl.toString() && request.navigationType !== WebEngineNavigationRequest.LinkClickedNavigation)
            return // the page itself
        const u = request.url.toString()
        if (request.isMainFrame && u.startsWith(view.pageUrl.toString().replace(/#.*$/, "") + "#"))
            return // a link within the page (a plan's "see Risks"): it only scrolls, nothing loads
        request.reject()
        if (/^https?:\/\//.test(u) && request.isMainFrame)
            view.linkRequested(u)
        // another artifact (a plan's link to its spec): only on a click, never a script's own
        else if (/^artifact:/i.test(u) && request.isMainFrame && request.navigationType === WebEngineNavigationRequest.LinkClickedNavigation)
            view.linkRequested(u)
    }
    onNewWindowRequested: (request) => {
        const u = request.requestedUrl.toString()
        if (/^https?:\/\//.test(u))
            view.linkRequested(u)
    }
    onPermissionRequested: (permission) => permission.deny()
    onFileDialogRequested: (request) => { request.accepted = true; request.dialogReject() }
    onJavaScriptDialogRequested: (request) => { request.accepted = true; request.dialogReject() }
    onContextMenuRequested: (request) => { request.accepted = true }
}
