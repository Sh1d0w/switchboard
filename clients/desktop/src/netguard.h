#pragma once

#include <QNetworkAccessManager>
#include <QQmlNetworkAccessManagerFactory>
#include <QUrl>

// Every network request QML makes (images, markdown resources) goes through this.
// Only the Switchboard daemon's blobs are reachable. Agent-written markdown can embed remote
// images; without this they would be fetched with no click, an exfiltration channel around
// the project's network policy, and agent-written text could call the daemon's other routes
// from inside this app.
class GuardedNetworkAccessManager : public QNetworkAccessManager {
    Q_OBJECT
public:
    explicit GuardedNetworkAccessManager(const QUrl &origin, QObject *parent = nullptr)
        : QNetworkAccessManager(parent), m_origin(origin) {
        setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy); // the daemon only
    }

    bool allowed(const QUrl &url) const {
        const QString path = url.path(QUrl::FullyDecoded);
        return url.scheme() == m_origin.scheme() && url.host() == m_origin.host() && url.port() == m_origin.port()
            && url.userInfo().isEmpty() && path.startsWith("/api/v1/blobs/") && !path.contains("..") && !url.hasQuery();
    }

protected:
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *data) override {
        if (!allowed(request.url()) || op != GetOperation)
            return QNetworkAccessManager::createRequest(op, QNetworkRequest(QUrl("data:,")), nullptr);
        return QNetworkAccessManager::createRequest(op, request, data);
    }

private:
    QUrl m_origin;
};

class GuardedNetworkFactory : public QQmlNetworkAccessManagerFactory {
public:
    explicit GuardedNetworkFactory(const QUrl &origin) : m_origin(origin) {}
    QNetworkAccessManager *create(QObject *parent) override { return new GuardedNetworkAccessManager(m_origin, parent); }

private:
    QUrl m_origin;
};
