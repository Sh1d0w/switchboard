#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QTimer>

class QTcpServer;
class QTcpSocket;

// The browser's way back from a sign-in page (OAuth with a loopback redirect, RFC 8252):
// a one-shot HTTP listener on this computer's loopback addresses only (127.0.0.1, and ::1
// on the same port when it can, since "localhost" may resolve to either), on a random
// port. The sign-in is matched by its path, /callback/<nonce>: a request there hands over
// its code and the listener closes; any other path gets a 404 and it keeps listening; it
// gives up after a timeout. The code is never logged.
class LoopbackAuth : public QObject {
    Q_OBJECT
public:
    explicit LoopbackAuth(QObject *parent = nullptr);
    ~LoopbackAuth() override;

    // Starts listening; false when no port could be opened.
    bool listen(int timeoutMs = 5 * 60 * 1000);
    quint16 port() const;
    bool dualStack() const { return m_server6 != nullptr; } // ::1 answers too
    // Where the sign-in page sends the browser back to, before its nonce (localhost: what
    // OpenRouter documents for apps on this computer).
    QString callbackBase() const;
    // The sign-in's path ("/callback/<nonce>"); requests before it's known get a 404.
    void expectPath(const QString &path) { m_path = path.toUtf8(); }
    bool listening() const;
    // Stops listening without a result (the user gave up); emits failed("cancelled").
    void cancel();

    // Reads an HTTP request's target from its head ("GET /callback?code=… HTTP/1.1").
    static bool parseRequestLine(const QByteArray &head, QByteArray *method, QByteArray *target);

signals:
    void received(const QString &code);
    void failed(const QString &reason);

private:
    void onConnection(QTcpServer *server);
    void handle(QTcpSocket *s);
    void respond(QTcpSocket *s, int status, const QString &title, const QString &text);
    void finish();

    QTcpServer *m_server = nullptr, *m_server6 = nullptr;
    QTimer m_timeout;
    QByteArray m_path;
    bool m_done = false;
};
