#pragma once

#include <QHash>
#include <QObject>
#include <QQuickWebEngineProfile>
#include <QVariantMap>

class Theme;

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
    explicit PreviewSandbox(QObject *parent = nullptr) : QObject(parent) {}
    QQuickWebEngineProfile *profile();

    // Stores a page to show and returns its URL. kind is "html" or "mermaid" (whose page
    // may load the bundled mermaid script).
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

private:
    friend class PreviewSchemeHandler;
    QQuickWebEngineProfile *m_profile = nullptr;
    QHash<QString, QPair<QByteArray, QString>> m_pages; // id -> html, kind (latest few)
    QStringList m_order;
};
