#include "previewsandbox.h"

#include <QQuickWebEngineProfile>
#include <QUrl>
#include <QWebEngineUrlRequestInterceptor>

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

bool PreviewSandbox::allowed(const QUrl &url) {
    const QString scheme = url.scheme();
    if (scheme == "data" || scheme == "about")
        return true;
    // The bundled preview files only (mermaid.js), never the rest of the app's resources.
    return scheme == "qrc" && url.host().isEmpty() && url.path().startsWith("/preview/") && !url.path().contains("..");
}

PreviewSandbox::PreviewSandbox(QObject *parent) : QObject(parent), m_profile(new QQuickWebEngineProfile(this)) {
    // A profile without a storage name is off the record: no cookies, cache or storage on disk.
    m_profile->setHttpCacheType(QQuickWebEngineProfile::MemoryHttpCache);
    m_profile->setPersistentCookiesPolicy(QQuickWebEngineProfile::NoPersistentCookies);
    m_profile->setUrlRequestInterceptor(new Interceptor(m_profile));
}
