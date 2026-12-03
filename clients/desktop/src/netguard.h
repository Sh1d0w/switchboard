#pragma once

#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPointer>
#include <QQmlNetworkAccessManagerFactory>
#include <QUrl>
#include <functional>

#include "meshroute.h"

// Every network request QML makes (images, markdown resources) goes through this.
// Only the Switchboard daemon's blobs are reachable, and those carry the session's
// Authorization header (the token stays in the app's memory, never in a URL). Agent-written markdown can embed remote
// images; without this they would be fetched with no click, an exfiltration channel around
// the project's network policy, and agent-written text could call the daemon's other routes
// from inside this app.
class GuardedNetworkAccessManager : public QNetworkAccessManager {
    Q_OBJECT
public:
    explicit GuardedNetworkAccessManager(const QUrl &origin, QObject *parent = nullptr)
        : GuardedNetworkAccessManager([origin] { return origin; }, {}, parent) {}
    // origin: the daemon's address as the app dials it now (a checked mesh IP for an http name);
    // authorization: the Authorization header the daemon's blobs are fetched with ("" for none)
    explicit GuardedNetworkAccessManager(std::function<QUrl()> origin, std::function<QByteArray()> authorization = {}, QObject *parent = nullptr)
        : QNetworkAccessManager(parent), m_origin(std::move(origin)), m_authorization(std::move(authorization)) {
        setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy); // the daemon only
        setProxy(QNetworkProxy::NoProxy);                          // straight to it
    }

    // the mesh route was lost: abort what's open and forget kept-alive connections
    void drop() {
        for (QNetworkReply *r : findChildren<QNetworkReply *>())
            r->abort();
        clearConnectionCache();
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
        QNetworkRequest req(request);
        if (const QByteArray auth = m_authorization ? m_authorization() : QByteArray(); !auth.isEmpty())
            req.setRawHeader("Authorization", auth);
        return QNetworkAccessManager::createRequest(op, req, data);
    }

private:
    std::function<QUrl()> m_origin;
    std::function<QByteArray()> m_authorization;
};

// tells every manager QML made (each in the thread it lives in) to drop its connections
class MeshDropper : public QObject {
    Q_OBJECT
signals:
    void drop();
};

class GuardedNetworkFactory : public QQmlNetworkAccessManagerFactory {
public:
    explicit GuardedNetworkFactory(std::function<QUrl()> origin, std::function<QByteArray()> authorization = {})
        : m_origin(std::move(origin)), m_authorization(std::move(authorization)) {}
    QNetworkAccessManager *create(QObject *parent) override {
        auto *m = new GuardedNetworkAccessManager(m_origin, m_authorization, parent);
        // queued into the manager's own thread; the connection goes with the manager
        QObject::connect(&m_dropper, &MeshDropper::drop, m, &GuardedNetworkAccessManager::drop, Qt::QueuedConnection);
        return m;
    }
    // drops every open connection of the managers made
    void dropAll() { emit m_dropper.drop(); }

private:
    std::function<QUrl()> m_origin;
    std::function<QByteArray()> m_authorization;
    MeshDropper m_dropper;
};
