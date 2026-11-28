#pragma once

#include <QNetworkAccessManager>
#include <QQmlNetworkAccessManagerFactory>
#include <QUrl>

// Every network request QML makes (images, markdown resources) goes through this.
// Only the Switchboard daemon is reachable, and it gets the token as a header. Agent-
// written markdown can embed remote images; without this they would be fetched with
// no click, an exfiltration channel around the project's network policy.
class GuardedNetworkAccessManager : public QNetworkAccessManager {
    Q_OBJECT
public:
    GuardedNetworkAccessManager(const QUrl &origin, std::function<QByteArray()> token, QObject *parent = nullptr)
        : QNetworkAccessManager(parent), m_origin(origin), m_token(std::move(token)) {}

    bool allowed(const QUrl &url) const {
        return url.scheme() == m_origin.scheme() && url.host() == m_origin.host() && url.port() == m_origin.port();
    }

protected:
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *data) override {
        if (!allowed(request.url()) || op != GetOperation)
            return QNetworkAccessManager::createRequest(op, QNetworkRequest(QUrl("data:,")), nullptr);
        QNetworkRequest req(request);
        req.setRawHeader("Authorization", "Bearer " + m_token());
        return QNetworkAccessManager::createRequest(op, req, data);
    }

private:
    QUrl m_origin;
    std::function<QByteArray()> m_token;
};

class GuardedNetworkFactory : public QQmlNetworkAccessManagerFactory {
public:
    GuardedNetworkFactory(const QUrl &origin, std::function<QByteArray()> token) : m_origin(origin), m_token(std::move(token)) {}
    QNetworkAccessManager *create(QObject *parent) override { return new GuardedNetworkAccessManager(m_origin, m_token, parent); }

private:
    QUrl m_origin;
    std::function<QByteArray()> m_token;
};
