#pragma once

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

class QTcpServer;

// The browser's way back from a sign-in page (OAuth with a loopback redirect, RFC 8252):
// a one-shot HTTP listener on this computer's loopback addresses only (127.0.0.1, and ::1
// on the same port when it can, since "localhost" may resolve to either), on a random
// port. The sign-in is matched by its path, /callback/<nonce>: a request there hands over
// its code and the listener closes; any other path gets a 404 and it keeps listening; it
// gives up after a timeout. The code is never logged.
//
// Connected tools (MCP) use a fixed path instead, /callback, on a preferred port (33418,
// else a random one), and match the sign-in by its state parameter (expectState): the
// whole query (code, state, iss, error…) is handed over, for the server to check the
// issuer before anything in it is acted on.
//
// Signing in with ChatGPT is matched the same way, but the browser waits for its page
// (holdReply) until the server has answered: it ends in answer(), or in sendOn() when the
// sign-in goes through its page once more, and then it comes back here.
class LoopbackAuth : public QObject {
    Q_OBJECT
public:
    explicit LoopbackAuth(QObject *parent = nullptr);
    ~LoopbackAuth() override;

    // Starts listening; false when no port could be opened. preferredPort: tried first (a
    // random port when it's taken, unless strict).
    bool listen(int timeoutMs = 5 * 60 * 1000, quint16 preferredPort = 0, bool strict = false);
    quint16 port() const;
    bool dualStack() const { return m_server6 != nullptr; } // ::1 answers too
    // Where the sign-in page sends the browser back to, before its nonce (localhost: what
    // OpenRouter documents for apps on this computer).
    QString callbackBase() const;
    // The sign-in's path ("/callback/<nonce>"); requests before it's known get a 404.
    void expectPath(const QString &path) { m_path = path.toUtf8(); }
    // MCP: the fixed callback on 127.0.0.1, and the sign-in's state (requests before it's
    // known, or with another state, get a 404).
    QString callbackUrl() const;
    void expectState(const QString &state) { m_state = state.toUtf8(); m_path = "/callback"; }
    void holdReply() { m_hold = true; }
    void pause(); // nothing more is taken, nor timed out, before the next expectState
    void answer(bool ok, const QString &title, const QString &text);
    bool sendOn(const QUrl &page); // false: no browser is waiting for its page
    bool listening() const;
    // Stops listening without a result (the user gave up); emits failed("cancelled").
    void cancel();

    // Reads an HTTP request's target from its head ("GET /callback?code=… HTTP/1.1").
    static bool parseRequestLine(const QByteArray &head, QByteArray *method, QByteArray *target);

signals:
    void received(const QString &code);
    // MCP: every query parameter the browser brought back (has_iss: whether iss was there)
    void receivedQuery(const QVariantMap &query);
    void failed(const QString &reason);

private:
    void onConnection(QTcpServer *server);
    void handle(QTcpSocket *s);
    void respond(QTcpSocket *s, int status, const QString &title, const QString &text);
    void finish();

    QTcpServer *m_server = nullptr, *m_server6 = nullptr;
    QTimer m_timeout;
    QByteArray m_path;
    QByteArray m_state; // MCP mode when set
    bool m_hold = false;
    QPointer<QTcpSocket> m_held; // the browser, waiting for its page
    bool m_done = false;
};
