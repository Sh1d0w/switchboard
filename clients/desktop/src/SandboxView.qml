import QtQuick
import QtWebEngine

// Shows an HTML artifact or a mermaid diagram in the preview sandbox: no network, no local
// files, no storage, no popups, no permissions; links open in the browser only when clicked.
WebEngineView {
    id: view
    property string kind: "html"   // html | mermaid
    property string source: ""
    readonly property url base: "qrc:/preview/page.html"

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

    // A content security policy as the page's first element: it can only be tightened by
    // the page, never loosened. The request interceptor enforces the same in C++.
    readonly property string csp: "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; "
        + "script-src 'unsafe-inline' 'unsafe-eval' qrc:; style-src 'unsafe-inline'; img-src data:; font-src data:\">"

    function esc(s) { return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }

    function page() {
        if (kind !== "mermaid")
            return csp + source
        const c = (x) => x.toString()
        return csp + "<style>html,body{margin:0;background:" + c(Ui.bg) + ";color:" + c(Ui.text) + ";font-family:sans-serif}"
            + "#d{padding:20px}#d pre{margin:0;text-align:center}#d svg{height:auto}#e{color:" + c(Ui.bad) + ";padding:20px;white-space:pre-wrap;font:13px monospace}</style>"
            + "<div id=d><pre class=mermaid>" + esc(source) + "</pre></div><div id=e></div>"
            + "<script src=\"qrc:/preview/mermaid.min.js\"></script><script>"
            + "mermaid.initialize({startOnLoad:false,securityLevel:'strict',theme:'base',themeVariables:{"
            + "darkMode:true,background:'" + c(Ui.bg) + "',primaryColor:'" + c(Ui.surface) + "',primaryTextColor:'" + c(Ui.strong)
            + "',primaryBorderColor:'" + c(Ui.accent) + "',lineColor:'" + c(Ui.muted) + "',textColor:'" + c(Ui.text)
            + "',edgeLabelBackground:'" + c(Ui.surface) + "',fontSize:'15px',fontFamily:'sans-serif'}});"
            + "mermaid.run({querySelector:'.mermaid'}).catch(err=>{document.getElementById('e').textContent=String(err&&err.message||err)})"
            + "</script>"
    }

    function reload() { loadHtml(page(), base) }
    onSourceChanged: reload()
    onKindChanged: reload()
    Component.onCompleted: reload()
    Connections { target: theme; function onChanged() { if (view.kind === "mermaid") view.reload() } }

    onNavigationRequested: (request) => {
        const u = request.url.toString()
        if (request.navigationType !== WebEngineNavigationRequest.LinkClickedNavigation
                && (u === view.base.toString() || u.startsWith("data:")))
            return // the page itself (loadHtml)
        request.reject()
        if (request.navigationType === WebEngineNavigationRequest.LinkClickedNavigation)
            backend.openLink(request.url.toString()) // http(s) only; anything else is refused
    }
    onNewWindowRequested: (request) => {
        if (request.userInitiated)
            backend.openLink(request.requestedUrl.toString())
    }
    onPermissionRequested: (permission) => permission.deny()
    onFileDialogRequested: (request) => { request.accepted = true; request.dialogReject() }
    onJavaScriptDialogRequested: (request) => { request.accepted = true; request.dialogReject() }
    onContextMenuRequested: (request) => { request.accepted = true }
}
