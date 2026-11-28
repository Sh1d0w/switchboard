#pragma once

#include <QObject>

#include <QQuickWebEngineProfile>

// The web profile for HTML and diagram previews of agent-written artifacts. It keeps nothing
// on disk, and its request interceptor lets a page load only the bundled preview files and
// data: URLs, so a preview can never reach the network, the daemon or local files.
class PreviewSandbox : public QObject {
    Q_OBJECT
    Q_PROPERTY(QQuickWebEngineProfile *profile READ profile CONSTANT)
public:
    explicit PreviewSandbox(QObject *parent = nullptr);
    QQuickWebEngineProfile *profile() const { return m_profile; }

    // Whether the sandbox lets a page load this URL (exposed for tests).
    static bool allowed(const QUrl &url);

private:
    QQuickWebEngineProfile *m_profile;
};
