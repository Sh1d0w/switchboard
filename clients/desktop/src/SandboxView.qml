import QtQuick
import QtWebEngine

// Shows an HTML artifact or a mermaid diagram in the preview sandbox (PreviewSandbox): no
// network, no local files, no storage, no popups, no permissions. A page can't open
// anything by itself: a link it navigates to is only offered (linkRequested), and the
// user decides in the app's own UI.
WebEngineView {
    id: view
    property string kind: "html"   // html | mermaid
    property string source: ""
    signal linkRequested(string url)

    profile: preview.profile
    backgroundColor: kind === "mermaid" ? Ui.bg : "white"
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
            return source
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
    function reload() { pageUrl = preview.page(page(), kind); url = pageUrl }
    // source and kind are set together on creation: render once
    onSourceChanged: Qt.callLater(reload)
    onKindChanged: Qt.callLater(reload)
    Connections { target: theme; function onChanged() { if (view.kind === "mermaid") Qt.callLater(view.reload) } }

    onNavigationRequested: (request) => {
        if (request.url.toString() === view.pageUrl.toString() && request.navigationType !== WebEngineNavigationRequest.LinkClickedNavigation)
            return // the page itself
        request.reject()
        const u = request.url.toString()
        if (/^https?:\/\//.test(u) && request.isMainFrame)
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
