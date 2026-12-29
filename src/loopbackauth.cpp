#include "loopbackauth.h"

#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

namespace {
constexpr int maxHead = 8192;           // a browser's request head is far smaller
constexpr int perConnectionMs = 10000;  // a connection that doesn't send its request in time is dropped

// equal without a timing hint of where they differ
bool sameSecret(const QByteArray &a, const QByteArray &b) {
    if (a.isEmpty() || a.size() != b.size())
        return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}
}

LoopbackAuth::LoopbackAuth(QObject *parent) : QObject(parent) {
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        if (m_done)
            return;
        finish();
        emit failed(tr("The browser didn't come back in time. Connect again when you're ready."));
    });
}

LoopbackAuth::~LoopbackAuth() { finish(); }

bool LoopbackAuth::listen(int timeoutMs, quint16 preferredPort, bool strict) {
    if (m_server)
        return m_server->isListening();
    m_server = new QTcpServer(this);
    m_server->setMaxPendingConnections(8);
    // the loopback interface only: nothing else on the network can reach it
    bool ok = preferredPort != 0 && m_server->listen(QHostAddress::LocalHost, preferredPort);
    if (!ok && !strict)
        ok = m_server->listen(QHostAddress::LocalHost, 0);
    if (!ok) {
        delete m_server;
        m_server = nullptr;
        return false;
    }
    connect(m_server, &QTcpServer::newConnection, this, [this] { onConnection(m_server); });
    // "localhost" may resolve to ::1 first: answer there too, on the same port, when we can
    m_server6 = new QTcpServer(this);
    m_server6->setMaxPendingConnections(8);
    if (m_server6->listen(QHostAddress::LocalHostIPv6, m_server->serverPort()))
        connect(m_server6, &QTcpServer::newConnection, this, [this] { onConnection(m_server6); });
    else {
        delete m_server6;
        m_server6 = nullptr;
    }
    m_timeout.start(timeoutMs);
    return true;
}

quint16 LoopbackAuth::port() const { return m_server ? m_server->serverPort() : 0; }

QString LoopbackAuth::callbackBase() const { return QStringLiteral("http://localhost:%1/callback").arg(port()); }

QString LoopbackAuth::callbackUrl() const { return QStringLiteral("http://127.0.0.1:%1/callback").arg(port()); }

bool LoopbackAuth::listening() const { return m_server && m_server->isListening() && !m_done; }

void LoopbackAuth::cancel() {
    if (m_done)
        return;
    finish();
    emit failed(QStringLiteral("cancelled"));
}

void LoopbackAuth::finish() {
    m_done = true;
    m_timeout.stop();
    for (QTcpServer *s : {m_server, m_server6})
        if (s)
            s->close(); // no more connections; ones being answered finish on their own
}

void LoopbackAuth::onConnection(QTcpServer *server) {
    while (QTcpSocket *s = server->nextPendingConnection()) {
        if (m_done) {
            s->abort();
            s->deleteLater();
            continue;
        }
        auto *timer = new QTimer(s);
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, s, [s] { s->abort(); s->deleteLater(); });
        timer->start(perConnectionMs);
        s->setProperty("buf", QByteArray());
        connect(s, &QTcpSocket::readyRead, this, [this, s] { handle(s); });
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
    }
}

bool LoopbackAuth::parseRequestLine(const QByteArray &head, QByteArray *method, QByteArray *target) {
    const qsizetype eol = head.indexOf("\r\n");
    const QList<QByteArray> parts = head.left(eol < 0 ? head.size() : eol).split(' ');
    if (parts.size() != 3 || !parts[2].startsWith("HTTP/1.") || !parts[1].startsWith('/'))
        return false;
    *method = parts[0];
    *target = parts[1];
    return true;
}

void LoopbackAuth::handle(QTcpSocket *s) {
    QByteArray buf = s->property("buf").toByteArray() + s->read(maxHead + 1);
    if (buf.size() > maxHead) {
        s->abort();
        return;
    }
    if (!buf.contains("\r\n\r\n")) { // the head isn't complete yet
        s->setProperty("buf", buf);
        return;
    }
    s->setProperty("buf", QByteArray());
    disconnect(s, &QTcpSocket::readyRead, this, nullptr);
    QByteArray method, target;
    if (!parseRequestLine(buf, &method, &target) || method != "GET") {
        respond(s, 400, tr("Not understood"), QString());
        return;
    }
    const QUrl url(QString::fromLatin1(target));
    // Anything but this sign-in's own path (a favicon, a probe, a guess at the nonce): a
    // 404, and the listener keeps waiting for the real one.
    if (m_done || !sameSecret(url.path(QUrl::FullyEncoded).toUtf8(), m_path)) {
        respond(s, 404, tr("Not found"), QString());
        return;
    }
    if (!m_state.isEmpty()) { // MCP: this sign-in's state, and the whole query handed over
        const QUrlQuery q(url);
        if (!sameSecret(q.queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded).toUtf8(), m_state)) {
            respond(s, 404, tr("Not found"), QString());
            return;
        }
        QVariantMap out;
        for (const auto &item : q.queryItems(QUrl::FullyDecoded))
            if (!out.contains(item.first)) // (the first of a repeated parameter)
                out.insert(item.first, item.second);
        out.insert(QStringLiteral("has_iss"), q.hasQueryItem(QStringLiteral("iss")));
        if (m_hold) {
            m_state.clear(); // one use: nothing more is taken before the next expectState
            m_path.clear();
            m_held = s;
            delete s->findChild<QTimer *>(); // (its time was for sending the request)
            m_timeout.stop();
            emit receivedQuery(out);
            return;
        }
        finish(); // one use
        respond(s, 200, tr("Back to Switchboard"), tr("You can close this tab: Switchboard finishes the sign-in."));
        emit receivedQuery(out);
        return;
    }
    const QString code = QUrlQuery(url).queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
    finish(); // one use
    if (code.isEmpty()) { // turned down on OpenRouter's side
        respond(s, 400, tr("Not connected"), tr("OpenRouter didn't connect your account. You can close this tab and try again in Switchboard."));
        emit failed(tr("OpenRouter didn't connect the account (was it declined?). Try again when you're ready."));
        return;
    }
    respond(s, 200, tr("OpenRouter is connected"), tr("You can close this tab and go back to Switchboard."));
    emit received(code);
}

void LoopbackAuth::answer(bool ok, const QString &title, const QString &text) {
    if (m_held)
        respond(m_held, ok ? 200 : 400, title, text);
    m_held = nullptr;
}

bool LoopbackAuth::sendOn(const QUrl &page) {
    m_timeout.start();
    if (!m_held || m_held->state() != QAbstractSocket::ConnectedState)
        return false;
    m_held->write("HTTP/1.1 302 Found\r\nLocation: " + page.toEncoded() + "\r\nCache-Control: no-store\r\n"
                  "Referrer-Policy: no-referrer\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
    m_held->disconnectFromHost(); // (once it's written)
    m_held = nullptr;
    return true;
}

void LoopbackAuth::respond(QTcpSocket *s, int status, const QString &title, const QString &text) {
    const QString esc = title.toHtmlEscaped(), body = text.toHtmlEscaped();
    // A page of its own: no scripts, nothing loaded from anywhere, not cached
    const QByteArray html = QStringLiteral(
        "<!doctype html><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width\"><title>%1</title>"
        "<body style=\"margin:0;font:16px system-ui,sans-serif;background:#16161e;color:#c0caf5;display:grid;place-items:center;height:100vh\">"
        "<div style=\"max-width:460px;padding:32px;text-align:center\"><h2 style=\"font-weight:600;margin:0 0 10px\">%1</h2>"
        "<p style=\"color:#9aa5ce;line-height:1.5;margin:0\">%2</p></div>").arg(esc, body).toUtf8();
    const char *reason = status == 200 ? "OK" : status == 404 ? "Not Found" : "Bad Request";
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reason + "\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'\r\n"
        "Cache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n"
        "Content-Length: " + QByteArray::number(html.size()) + "\r\n\r\n" + html;
    s->write(out);
    connect(s, &QTcpSocket::bytesWritten, s, [s] { if (s->bytesToWrite() == 0) s->disconnectFromHost(); });
}
