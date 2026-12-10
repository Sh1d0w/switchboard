#pragma once

#include <QElapsedTimer>
#include <QFile>
#include <QList>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>
#include <functional>

class QNetworkReply;

// One large file into a chat by the chunked upload routes (switchboard-core:
// docs/site/reference/client-contract.md, "Uploads"): create, then the file in chunks read one
// at a time (never all of it in memory), then complete. A dropped connection or a restarted
// server waits (1, 2, 5, 10 s, then every 30 s) and goes on from the offset the server has; an
// upload the server no longer knows starts again once under a new id. Cancel stops the request
// under way and deletes the partial upload on the server.
class ChunkedUpload : public QObject {
    Q_OBJECT
public:
    enum class State { Queued, Sending, Waiting, Finishing, Done, Failed, Cancelled };
    // a request to the server: method, path under /api/v1 (with its query), the raw body, the
    // transfer timeout; done(status, json, reached): status 0 and reached false when the
    // server wasn't reached (a network error). The reply, so it can be stopped (null when the
    // request couldn't go now: done is still called).
    using Done = std::function<void(int status, const QVariant &json, bool reached)>;
    using Send = std::function<QNetworkReply *(const QString &method, const QString &path, const QByteArray &body, int timeoutMs, Done done)>;

    ChunkedUpload(const QString &threadId, const QString &filePath, const QString &name, qint64 size, qint64 maxFile, Send send,
                  QObject *parent = nullptr);
    ~ChunkedUpload() override;

    void start();
    void cancel();

    State state() const { return m_state; }
    qint64 offset() const { return m_offset; }
    qint64 size() const { return m_size; }
    QString id() const { return m_id; }
    // seconds left by the last 10 s of sending, once it has sent for 5 s; -1 until then
    double secondsLeft() const;
    // what the composer's chip shows: {state, sent, total, eta}
    QVariantMap info() const;

    // the waits before each try after a failure, in ms (tests shorten them)
    static QList<int> retryDelays;
    static int laterDelay;

    // the error a refusal shows on the chip
    static QString refusal(int status, qint64 maxFile);

signals:
    void changed();
    // error "" and the attachment ref ({sha, name, mime, size}) when done
    void finished(const QString &error, const QVariantMap &ref);

private:
    void create();
    void sendChunk();
    void complete();
    void askOffset();
    void retry(); // after a failure that may pass: wait, then ask the server where it is
    void fail(const QString &error);
    void setState(State s);
    void sample(qint64 sent); // the bytes sent by now, for the time left
    void restartOnce();

    QString m_threadId, m_path, m_name, m_id;
    qint64 m_size = 0, m_offset = 0, m_maxFile = 0, m_chunk = 8 * 1024 * 1024;
    Send m_send;
    QFile m_file;
    State m_state = State::Queued;
    QPointer<QNetworkReply> m_reply;
    QTimer m_wait;
    int m_tries = 0;
    bool m_restarted = false;
    bool m_creating = false; // the create is on its way (its answer names the upload)
    // (when, offset) while sending, for the time left
    QList<QPair<qint64, qint64>> m_samples;
    QElapsedTimer m_clock;
    qint64 m_sendingSince = -1;
    qint64 m_shown = 0; // when the bar last moved
};
