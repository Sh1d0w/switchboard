#pragma once

#include <QNetworkAccessManager>
#include <QQmlNetworkAccessManagerFactory>
#include <QUrl>
#include <functional>

#include "meshroute.h"

// Every network request QML makes (images, markdown resources) goes through this.
// Only the Switchboard daemon's blobs are reachable. Agent-written markdown can embed remote
// images; without this they would be fetched with no click, an exfiltration channel around
// the project's network policy, and agent-written text could call the daemon's other routes
// from inside this app.
class GuardedNetworkAccessManager : public QNetworkAccessManager {
    Q_OBJECT
public:
    explicit GuardedNetworkAccessManager(const QUrl &origin, QObject *parent = nullptr)
        : GuardedNetworkAccessManager([origin] { return origin; }, parent) {}
    // origin: the daemon's address as the app dials it now (a checked mesh IP for an http name)
    explicit GuardedNetworkAccessManager(std::function<QUrl()> origin, QObject *parent = nullptr)
        : QNetworkAccessManager(parent), m_origin(std::move(origin)) {
        setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy); // the daemon only
    }

    bool allowed(const QUrl &url) const {
        const QString path = url.path(QUrl::FullyDecoded);
        const QUrl o = m_origin();
        QHostAddress ip; // plain http to a mesh address: only while the route is a mesh one
        return url.scheme() == o.scheme() && url.host() == o.host() && url.port() == o.port()
            && url.userInfo().isEmpty() && path.startsWith("/api/v1/blobs/") && !path.contains("..") && !url.hasQuery()
            && (!MeshRoute::needsMesh(url, &ip) || MeshRoute::viaMesh(ip).isEmpty());
    }

protected:
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *data) override {
        if (!allowed(request.url()) || op != GetOperation)
            return QNetworkAccessManager::createRequest(op, QNetworkRequest(QUrl("data:,")), nullptr);
        return QNetworkAccessManager::createRequest(op, request, data);
    }

private:
    std::function<QUrl()> m_origin;
};

class GuardedNetworkFactory : public QQmlNetworkAccessManagerFactory {
public:
    explicit GuardedNetworkFactory(std::function<QUrl()> origin) : m_origin(std::move(origin)) {}
    QNetworkAccessManager *create(QObject *parent) override { return new GuardedNetworkAccessManager(m_origin, parent); }

private:
    std::function<QUrl()> m_origin;
};
