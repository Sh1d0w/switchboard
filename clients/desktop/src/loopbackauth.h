#pragma once

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

class QTcpServer;
class QTcpSocket;

// The browser's way back from a sign-in page (OAuth with a loopback redirect, RFC 8252):
// a one-shot HTTP listener on 127.0.0.1 only, on a random port. It answers one request
// to /callback whose state matches the one expected, hands over its code, and closes;
// a wrong state ends the sign-in, other paths get a 404, and it gives up after a timeout.
// The code is never logged.
class LoopbackAuth : public QObject {
    Q_OBJECT
public:
    explicit LoopbackAuth(QObject *parent = nullptr);
    ~LoopbackAuth() override;

    // Starts listening; false when no port could be opened.
    bool listen(int timeoutMs = 5 * 60 * 1000);
    quint16 port() const;
    // The address the sign-in page sends the browser back to (localhost: what OpenRouter
    // accepts for apps on this computer; it resolves to the listener's 127.0.0.1).
    QString callbackUrl() const;
    // The state the sign-in was started with; requests before it's known are refused.
    void expectState(const QString &state) { m_state = state.toUtf8(); }
    bool listening() const;
    // Stops listening without a result (the user gave up); emits failed("cancelled").
    void cancel();

    // Reads an HTTP request's target from its head ("GET /callback?code=… HTTP/1.1").
    static bool parseRequestLine(const QByteArray &head, QByteArray *method, QByteArray *target);

signals:
    void received(const QString &code);
    void failed(const QString &reason);

private:
    void onConnection();
    void handle(QTcpSocket *s);
    void respond(QTcpSocket *s, int status, const QString &title, const QString &text);
    void finish();

    QTcpServer *m_server = nullptr;
    QTimer m_timeout;
    QByteArray m_state;
    bool m_done = false;
};
