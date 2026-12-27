#include "previewsandbox.h"

#include "theme.h"

#include <QBuffer>
#include <QColor>
#include <QFile>
#include <QFont>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QMultiMap>
#include <QPointer>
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

static QByteArray rangeOf(const QWebEngineUrlRequestJob *job) {
    const auto h = job->requestHeaders();
    for (auto it = h.cbegin(); it != h.cend(); ++it)
        if (it.key().compare("range", Qt::CaseInsensitive) == 0)
            return it.value();
    return {};
}

// Serves stored pages, with the content security policy as a response header, and the
// bundled mermaid script.
class PreviewSchemeHandler : public QWebEngineUrlSchemeHandler {
public:
    PreviewSchemeHandler(PreviewSandbox *sandbox) : QWebEngineUrlSchemeHandler(sandbox), m_sandbox(sandbox) {}
    void requestStarted(QWebEngineUrlRequestJob *job) override {
        const QString path = job->requestUrl().path();
        if (path == "/mermaid.min.js") {
            QFile f(":/preview/mermaid.min.js");
            if (!f.open(QIODevice::ReadOnly))
                return job->fail(QWebEngineUrlRequestJob::UrlNotFound);
            auto *buf = new QBuffer(job);
            buf->setData(f.readAll());
            job->reply("text/javascript", buf);
            return;
        }
        if (PreviewSandbox::mediaPath(path)) {
            // (no Referer reaches a scheme handler: what a "pr" page links is what may load)
            const QString target = path + "?" + job->requestUrl().query(QUrl::FullyEncoded);
            if (!m_sandbox->m_fetch || !m_sandbox->prPageLinks(target))
                return job->fail(QWebEngineUrlRequestJob::UrlNotFound);
            QPointer<QWebEngineUrlRequestJob> guard(job); // (the page may go before the answer)
            m_sandbox->m_fetch(target, rangeOf(job), job, [guard](int status, const QByteArray &type, MediaStream *body) {
                if (!guard)
                    return;
                if (!body || (status != 200 && status != 206) || !(type.startsWith("image/") || type.startsWith("video/")))
                    return guard->fail(QWebEngineUrlRequestJob::RequestFailed);
                guard->reply(type, body);
            });
            return;
        }
        const auto it = m_sandbox->m_pages.constFind(path.mid(1));
        if (it == m_sandbox->m_pages.constEnd())
            return job->fail(QWebEngineUrlRequestJob::UrlNotFound);
        auto *buf = new QBuffer(job);
        buf->setData(it->first);
        QMultiMap<QByteArray, QByteArray> headers;
        headers.insert("Content-Security-Policy", PreviewSandbox::csp(it->second));
        job->setAdditionalResponseHeaders(headers);
        job->reply("text/html;charset=utf-8", buf);
    }

private:
    PreviewSandbox *m_sandbox;
};

MediaStream::MediaStream(qint64 start, qint64 total, QObject *parent) : QIODevice(parent), m_start(start), m_total(total) {
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    if (!isSequential())
        QIODevice::seek(start);
}

void MediaStream::append(const QByteArray &data) {
    {
        QMutexLocker l(&m_mu);
        m_buf += data;
        m_asked = false;
    }
    emit readyRead();
}

void MediaStream::finish(bool ok) {
    {
        QMutexLocker l(&m_mu);
        m_done = true;
        m_ok = ok;
    }
    emit readyRead();
    emit readChannelFinished();
}

qint64 MediaStream::buffered() const {
    QMutexLocker l(&m_mu);
    return m_buf.size();
}

bool MediaStream::seek(qint64 pos) {
    if (isSequential() || pos < m_start || pos > m_total)
        return false;
    QMutexLocker l(&m_mu);
    m_skip = pos - m_start; // (a host that ignored the Range sent it from 0)
    m_start = pos;
    l.unlock();
    return QIODevice::seek(pos);
}

bool MediaStream::atEnd() const {
    if (!isSequential())
        return pos() >= m_total;
    QMutexLocker l(&m_mu);
    return m_done && m_ok && m_buf.isEmpty();
}

qint64 MediaStream::bytesAvailable() const {
    QMutexLocker l(&m_mu);
    return qMax<qint64>(0, m_buf.size() - m_skip);
}

qint64 MediaStream::readData(char *data, qint64 max) {
    QMutexLocker l(&m_mu);
    if (m_skip > 0) {
        const qint64 n = qMin<qint64>(m_skip, m_buf.size());
        m_buf.remove(0, n);
        m_skip -= n;
    }
    const qint64 n = m_skip > 0 ? 0 : qMin<qint64>(max, m_buf.size());
    memcpy(data, m_buf.constData(), size_t(n));
    m_buf.remove(0, n);
    const bool ask = !m_done && !m_asked && m_buf.size() < kLow;
    if (ask)
        m_asked = true;
    const bool failed = n == 0 && m_done && (!m_ok || m_skip > 0 || !isSequential());
    const bool ended = n == 0 && m_done;
    l.unlock();
    if (ask) // (wantMore is read on the main thread only)
        QMetaObject::invokeMethod(this, [this] { if (wantMore) wantMore(); }, Qt::QueuedConnection);
    return failed || ended ? -1 : n;
}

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

bool PreviewSandbox::prPageLinks(const QString &target) const {
    const QByteArray t = ("\"" + target + "\"").toUtf8();
    for (const auto &p : m_pages)
        if (p.second == "pr" && p.first.contains(t))
            return true;
    return false;
}

bool PreviewSandbox::mediaPath(const QString &path) {
    static const QRegularExpression re(R"(^/api/v1/projects/[^/]+/pulls/[^/]+/\d+/media$)");
    return re.match(path).hasMatch();
}

QByteArray PreviewSandbox::csp(const QString &kind) {
    if (kind == "pr") // (the host's rendering, sanitised by the server: nothing of its own runs; media via the app)
        return "default-src 'none'; script-src 'none'; style-src 'unsafe-inline'; img-src 'self' data:; font-src data:; "
               "media-src 'self'; connect-src 'none'; form-action 'none'; base-uri 'none'; frame-src 'none'; child-src 'none'; "
               "worker-src 'none'; object-src 'none'; manifest-src 'none'";
    // HTML runs its own inline code only, without eval (as on Android, so a page behaves the
    // same on both); a diagram page also loads the bundled mermaid.
    const QByteArray scripts = kind == "mermaid" ? "'self' 'unsafe-inline'" : "'unsafe-inline'";
    return "default-src 'none'; script-src " + scripts + "; style-src 'unsafe-inline'; img-src data:; font-src data:; "
           "media-src data:; connect-src 'none'; form-action 'none'; base-uri 'none'; frame-src 'none'; child-src 'none'; "
           "worker-src 'none'; object-src 'none'; manifest-src 'none'";
}

QString PreviewSandbox::exportPage(const QString &html) {
    // After a doctype, if there is one (before it, the page would lose standards mode); a
    // <meta> before <html> still lands in the head. A policy in a <meta> holds from where it
    // is: first, so it covers every script and load of the page.
    static const QRegularExpression doctype(R"(^\s*(<!--[\s\S]*?-->\s*)*<!doctype[^>]*>)", QRegularExpression::CaseInsensitiveOption);
    const QString meta = QStringLiteral("<meta charset=\"utf-8\"><meta http-equiv=\"Content-Security-Policy\" content=\"")
                         + QString::fromLatin1(csp("html")) + QStringLiteral("\">");
    const auto m = doctype.match(html);
    const int at = m.hasMatch() ? int(m.capturedEnd()) : 0;
    return html.left(at) + meta + html.mid(at);
}

const QStringList &PreviewSandbox::themeVars() {
    static const QStringList vars{"bg", "surface", "surface-2", "line", "text", "strong", "muted", "accent", "on-accent",
                                  "accent-soft", "ok", "warn", "bad", "info", "magenta", "blue", "orange", "radius",
                                  "font", "mono", "font-size"};
    return vars;
}

bool PreviewSandbox::optsIn(const QString &html) {
    // Only the head counts (up to </head> or <body>), without its scripts and comments: the
    // tag quoted in a script or shown in the page's text doesn't opt it in.
    static const QRegularExpression end(R"(</head|<body)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression skip(R"(<!--[\s\S]*?(-->|$)|<script\b[\s\S]*?(</script|$))",
                                         QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression meta(R"(<meta\s[^>]*\bname\s*=\s*["']?switchboard-theme(["'\s/>]|$))",
                                         QRegularExpression::CaseInsensitiveOption);
    const auto m = end.match(html);
    QString head = m.hasMatch() ? html.left(m.capturedStart()) : html;
    head.remove(skip);
    return meta.match(head).hasMatch();
}

static QString cssColor(const QColor &c) {
    if (c.alpha() == 255)
        return c.name(QColor::HexRgb);
    return QString("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(QString::number(c.alphaF(), 'f', 2));
}

QVariantMap PreviewSandbox::themeTokens(const Theme *t) {
    // the app's own colours, as Ui.qml names them
    const QColor bg(t->background()), surface(t->surface()), accent(t->accent()), line(t->line());
    QColor soft = accent;
    soft.setAlphaF(0.14);
    QString family = QGuiApplication::font().family().remove('"').remove('\\');
    return {
        {"dark", bg.lightnessF() < 0.5},
        {"bg", cssColor(bg)},
        {"surface", cssColor(surface)},
        {"surface-2", cssColor(surface.lighter(112))},
        {"line", cssColor(line)},
        {"text", cssColor(QColor(t->foreground()))},
        {"strong", cssColor(QColor(t->strong()))},
        {"muted", cssColor(QColor(t->muted()))},
        {"accent", cssColor(accent)},
        {"on-accent", cssColor(QColor(t->accentForeground()))},
        {"accent-soft", cssColor(soft)},
        {"ok", cssColor(QColor(t->green()))},
        {"warn", cssColor(QColor(t->yellow()))},
        {"bad", cssColor(QColor(t->red()))},
        {"info", cssColor(QColor(t->cyan()))},
        {"magenta", cssColor(QColor(t->magenta()))},
        {"blue", cssColor(QColor(t->blue()))},
        {"orange", cssColor(QColor(t->orange()))},
        {"radius", "14px"}, // (Ui.cardCorner)
        {"font", (family.isEmpty() ? QString() : "\"" + family + "\", ") + "system-ui, sans-serif"},
        {"mono", "ui-monospace, monospace"},
        {"font-size", "13px"},
    };
}

QString PreviewSandbox::themeCss(const QVariantMap &tokens) {
    // values are colours, lengths and font names: nothing that could close the rule or the
    // style element gets through
    static const QRegularExpression unsafe(R"([<>{};\\\n\r@])");
    const bool dark = tokens.value("dark").toBool();
    QString css = QString(":root{color-scheme:%1").arg(dark ? "dark" : "light");
    for (const QString &name : themeVars()) {
        const QString v = tokens.value(name).toString().remove(unsafe).trimmed();
        if (!v.isEmpty())
            css += ";--sb-" + name + ":" + v;
    }
    return css + "}";
}

QString PreviewSandbox::themed(const QString &html, const QVariantMap &tokens) {
    // The page's own doctype, <html> and <head> come after this one: the parser merges the
    // <html> attributes and ignores the rest, so the page's styles still land in this head,
    // after the variables (and override them).
    const QString mode = tokens.value("dark").toBool() ? "dark" : "light";
    return "<!doctype html><html data-sb-theme=\"" + mode + "\"><head><meta charset=\"utf-8\"><style id=\"sb-theme\">" +
           themeCss(tokens) + "</style>" + html;
}

QString PreviewSandbox::themeScript(const QVariantMap &tokens) {
    const QJsonObject t{{"css", themeCss(tokens)}, {"mode", tokens.value("dark").toBool() ? "dark" : "light"}};
    return "(function(t){var s=document.getElementById('sb-theme');if(!s)return false;s.textContent=t.css;"
           "document.documentElement.setAttribute('data-sb-theme',t.mode);"
           "try{window.dispatchEvent(new Event('sb-theme'))}catch(e){}return true})(" +
           QString::fromUtf8(QJsonDocument(t).toJson(QJsonDocument::Compact)) + ")";
}

QString PreviewSandbox::themed(const QString &html, QObject *theme) {
    const auto *t = qobject_cast<Theme *>(theme);
    return t ? themed(html, themeTokens(t)) : html;
}

QString PreviewSandbox::themeScript(QObject *theme) {
    const auto *t = qobject_cast<Theme *>(theme);
    return t ? themeScript(themeTokens(t)) : QString();
}

PreviewSandbox::PreviewSandbox(QObject *parent) : QObject(parent) {
    if (QCoreApplication::instance())
        QCoreApplication::instance()->installEventFilter(this);
}

bool PreviewSandbox::eventFilter(QObject *o, QEvent *e) {
    switch (e->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::KeyPress:
    case QEvent::TouchBegin:
        if (o->isWindowType()) // (once per input, as the window gets it)
            m_lastInput.start();
        break;
    default:
        break;
    }
    return false;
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
    QByteArray body = html.toUtf8();
    if (kind == "pr") { // read as part of the app: its own font, which Chromium doesn't see
        static const QByteArray font = [] {
            QFile f(QStringLiteral(":/fonts/InterVariable.ttf"));
            return f.open(QIODevice::ReadOnly) ? "<style>@font-face{font-family:Inter;font-weight:100 900;src:url(data:font/ttf;base64," + f.readAll().toBase64() + ")}" : QByteArray("<style>");
        }();
        if (const qsizetype at = body.indexOf("<style>"); at >= 0)
            body.replace(at, 7, font);
    }
    m_pages.insert(id, {body, kind == "mermaid" || kind == "pr" ? kind : "html"});
    m_order.append(id);
    while (m_order.size() > 4) // older pages are no longer shown
        m_pages.remove(m_order.takeFirst());
    return QUrl(QString::fromLatin1(kScheme) + "://page/" + id);
}
