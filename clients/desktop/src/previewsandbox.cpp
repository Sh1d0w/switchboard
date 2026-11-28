#include "previewsandbox.h"

#include <QBuffer>
#include <QFile>
#include <QMultiMap>
#include <QUrl>
#include <QUuid>
#include <QWebEngineUrlRequestInterceptor>
#include <QWebEngineUrlRequestJob>
#include <QWebEngineUrlScheme>
#include <QWebEngineUrlSchemeHandler>

static const QByteArray kScheme = "sbpreview";

namespace {
class Interceptor : public QWebEngineUrlRequestInterceptor {
public:
    using QWebEngineUrlRequestInterceptor::QWebEngineUrlRequestInterceptor;
    void interceptRequest(QWebEngineUrlRequestInfo &info) override {
        if (!PreviewSandbox::allowed(info.requestUrl()))
            info.block(true);
    }
};
} // namespace

// Serves stored pages, with the content security policy as a response header, and the
// bundled mermaid script.
class PreviewSchemeHandler : public QWebEngineUrlSchemeHandler {
public:
    PreviewSchemeHandler(PreviewSandbox *sandbox) : QWebEngineUrlSchemeHandler(sandbox), m_sandbox(sandbox) {}
    void requestStarted(QWebEngineUrlRequestJob *job) override {
        const QString path = job->requestUrl().path();
        auto *buf = new QBuffer(job);
        if (path == "/mermaid.min.js") {
            QFile f(":/preview/mermaid.min.js");
            if (!f.open(QIODevice::ReadOnly))
                return job->fail(QWebEngineUrlRequestJob::UrlNotFound);
            buf->setData(f.readAll());
            job->reply("text/javascript", buf);
            return;
        }
        const auto it = m_sandbox->m_pages.constFind(path.mid(1));
        if (it == m_sandbox->m_pages.constEnd())
            return job->fail(QWebEngineUrlRequestJob::UrlNotFound);
        buf->setData(it->first);
        QMultiMap<QByteArray, QByteArray> headers;
        headers.insert("Content-Security-Policy", PreviewSandbox::csp(it->second));
        job->setAdditionalResponseHeaders(headers);
        job->reply("text/html;charset=utf-8", buf);
    }

private:
    PreviewSandbox *m_sandbox;
};

void PreviewSandbox::registerScheme() {
    QWebEngineUrlScheme s(kScheme);
    s.setSyntax(QWebEngineUrlScheme::Syntax::Host);
    s.setFlags(QWebEngineUrlScheme::SecureScheme);
    QWebEngineUrlScheme::registerScheme(s);
    // All Chromium traffic goes to a proxy that doesn't exist (loopback included), and
    // WebRTC may only use proxied UDP: so nothing a page does leaves the process, even
    // what bypasses the interceptor and the content security policy. WebEngine is used
    // only for previews.
    QByteArray flags = qgetenv("QTWEBENGINE_CHROMIUM_FLAGS");
    flags += " --proxy-server=socks5://127.0.0.1:9 --proxy-bypass-list=<-loopback>"
             " --force-webrtc-ip-handling-policy=disable_non_proxied_udp";
    qputenv("QTWEBENGINE_CHROMIUM_FLAGS", flags.trimmed());
}

bool PreviewSandbox::allowed(const QUrl &url) {
    const QString scheme = url.scheme();
    return scheme == "data" || scheme == "about" || (scheme == kScheme && url.host() == "page");
}

QByteArray PreviewSandbox::csp(const QString &kind) {
    // HTML runs its own inline code only; a diagram page also loads the bundled mermaid.
    const QByteArray scripts = kind == "mermaid" ? "'self' 'unsafe-inline'" : "'unsafe-inline' 'unsafe-eval'";
    return "default-src 'none'; script-src " + scripts + "; style-src 'unsafe-inline'; img-src data:; font-src data:; "
           "media-src data:; form-action 'none'; base-uri 'none'; frame-src 'none'";
}

QQuickWebEngineProfile *PreviewSandbox::profile() {
    if (!m_profile) {
        // A profile without a storage name is off the record: no cookies, cache or storage
        // on disk.
        m_profile = new QQuickWebEngineProfile(this);
        m_profile->setHttpCacheType(QQuickWebEngineProfile::MemoryHttpCache);
        m_profile->setPersistentCookiesPolicy(QQuickWebEngineProfile::NoPersistentCookies);
        m_profile->setUrlRequestInterceptor(new Interceptor(m_profile));
        m_profile->installUrlSchemeHandler(kScheme, new PreviewSchemeHandler(this));
    }
    return m_profile;
}

QUrl PreviewSandbox::page(const QString &html, const QString &kind) {
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_pages.insert(id, {html.toUtf8(), kind == "mermaid" ? "mermaid" : "html"});
    m_order.append(id);
    while (m_order.size() > 4) // older pages are no longer shown
        m_pages.remove(m_order.takeFirst());
    return QUrl(QString::fromLatin1(kScheme) + "://page/" + id);
}
