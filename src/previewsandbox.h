#pragma once

#include <QHash>
#include <QElapsedTimer>
#include <QIODevice>
#include <QMutex>
#include <QObject>
#include <QQuickWebEngineProfile>
#include <QVariantMap>
#include <functional>

class Theme;

// A media body as it arrives, for a scheme handler's reply: filled on the main thread,
// read by WebEngine on its IO thread. With the full size known it is a random-access
// device whose positions are the file's own, starting at `start` (the part the server
// sent), so WebEngine answers a Range itself (206 and Content-Range). A seek before
// `start` fails; one after it skips. wantMore asks the main thread for the next bytes,
// so a slow reader doesn't keep the whole file in memory.
class MediaStream : public QIODevice {
public:
    MediaStream(qint64 start, qint64 total, QObject *parent);
    void append(const QByteArray &data); // main thread
    void finish(bool ok);                // main thread: the end, or a failed transfer
    qint64 buffered() const;
    std::function<void()> wantMore;      // run on the main thread when the buffer runs low
    static constexpr qint64 kLow = 1 << 20;

    bool isSequential() const override { return m_total <= 0; }
    qint64 size() const override { return m_total > 0 ? m_total : 0; }
    bool seek(qint64 pos) override;
    bool atEnd() const override;
    qint64 bytesAvailable() const override;

protected:
    qint64 readData(char *data, qint64 max) override;
    qint64 writeData(const char *, qint64) override { return -1; }

private:
    mutable QMutex m_mu;
    QByteArray m_buf;
    qint64 m_start, m_total, m_skip = 0;
    bool m_done = false, m_ok = true, m_asked = false;
};

// The web profile for HTML and diagram previews of agent-written artifacts, which are
// untrusted. Pages are served from the private sbpreview: scheme with a strict content
// security policy; the request interceptor lets a page load only its own scheme and data:
// URLs; Chromium itself is pointed at a proxy that doesn't exist (registerScheme), so what
// the interceptor can't see (WebRTC, preconnects) can't reach any network either. The
// profile keeps nothing on disk and is created the first time a preview opens.
class PreviewSandbox : public QObject {
    Q_OBJECT
    Q_PROPERTY(QQuickWebEngineProfile *profile READ profile CONSTANT)
public:
    explicit PreviewSandbox(QObject *parent = nullptr);
    ~PreviewSandbox() override { delete m_profile; } // (before m_pages goes: a page still loading reads it)
    QQuickWebEngineProfile *profile();

    // Whether the user pressed a key, a button or the screen in the last second: WebEngine
    // doesn't say whether a navigation came from a gesture, so a page's link is offered only then.
    Q_INVOKABLE bool userJustActed() const { return m_lastInput.isValid() && m_lastInput.elapsed() < 1000; }

    // Stores a page to show and returns its URL. kind is "html", "mermaid" (whose page may
    // load the bundled mermaid script) or "pr" (a request's description: no scripts; its
    // images and videos are the server's /api/v1/…/media, fetched through fetchMedia).
    Q_INVOKABLE QUrl page(const QString &html, const QString &kind);

    // The app's theme for HTML pages that ask for it, with
    // <meta name="switchboard-theme" content="app"> in their head (pages without it keep
    // their own look, on white). Data goes one way only, app to page: CSS variables
    // (--sb-bg, --sb-accent… see themeVars) in a <style id="sb-theme"> put before the page's
    // own markup, and data-sb-theme="dark|light" on <html>. A theme change is pushed into the
    // open page with runJavaScript (themeScript), without reloading it.
    Q_INVOKABLE static bool optsIn(const QString &html);
    Q_INVOKABLE static QString themed(const QString &html, QObject *theme);
    Q_INVOKABLE static QString themeScript(QObject *theme);
    static QVariantMap themeTokens(const Theme *theme); // name (without --sb-) -> CSS value; "dark" -> bool
    static QString themeCss(const QVariantMap &tokens);
    static QString themeScript(const QVariantMap &tokens);
    static QString themed(const QString &html, const QVariantMap &tokens);
    static const QStringList &themeVars(); // the contract, the same on Android and in the html-artifact skill

    // Call before QtWebEngineQuick::initialize() / the application object.
    static void registerScheme();
    static bool allowed(const QUrl &url); // what a page may load (exposed for tests)
    static QByteArray csp(const QString &kind);
    // An HTML artifact as a downloaded file: the page with the sandbox's policy (csp("html")) in a
    // <meta> at its very start, so it runs as it did in the app (its own inline code, nothing
    // loaded) wherever it is opened. The same on Android (exportHtml).
    Q_INVOKABLE static QString exportPage(const QString &html);

    // Fetches a server path for a "pr" page (with the app's auth and the page's Range), once
    // its headers are in: done(status, type, body as it streams; null when it failed).
    using MediaDone = std::function<void(int, const QByteArray &, MediaStream *)>;
    using MediaFetch = std::function<void(const QString &path, const QByteArray &range, QObject *ctx, MediaDone done)>;
    void setMediaFetch(MediaFetch f) { m_fetch = std::move(f); }
    static bool mediaPath(const QString &path); // a server path a "pr" page may load
    bool prPageLinks(const QString &target) const; // whether a stored "pr" page links this path?query

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    friend class PreviewSchemeHandler;
    QElapsedTimer m_lastInput;
    MediaFetch m_fetch;
    QQuickWebEngineProfile *m_profile = nullptr;
    QHash<QString, QPair<QByteArray, QString>> m_pages; // id -> html, kind (latest few)
    QStringList m_order;
};
