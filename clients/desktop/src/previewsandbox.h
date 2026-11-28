#pragma once

#include <QHash>
#include <QObject>
#include <QQuickWebEngineProfile>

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

    // Call before QtWebEngineQuick::initialize() / the application object.
    static void registerScheme();
    static bool allowed(const QUrl &url); // what a page may load (exposed for tests)
    static QByteArray csp(const QString &kind);

private:
    friend class PreviewSchemeHandler;
    QQuickWebEngineProfile *m_profile = nullptr;
    QHash<QString, QPair<QByteArray, QString>> m_pages; // id -> html, kind (latest few)
    QStringList m_order;
};
