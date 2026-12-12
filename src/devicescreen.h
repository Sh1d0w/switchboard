#pragma once

// The live screen of a chat's Android device, view only (switchboard-core:
// docs/site/reference/client-contract.md, "The live screen"; RES-014). The server answers
// GET /threads/{id}/resources/android/screen with a stream of records (a type byte, a 4-byte
// big-endian length, the payload): M the frames' size and the viewers, F a capture time and a
// JPEG, K a keep-alive, E the end with its reason. DeviceScreen owns that request, reads it as it
// comes, decodes the newest JPEG off the GUI thread and paints it scaled to fit (never more than
// 2x, aspect kept). Nothing is ever sent to the device: the request has no body and no parameters.
// The stream runs only while `active` (the window shown and not minimised); a connection lost
// without an E is tried again three times (1, 2, 4 s).

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QVariantMap>

class QNetworkReply;
class Backend;

// The records of the stream, from its bytes in whatever pieces they arrive.
class ScreenRecords {
public:
    struct Record {
        char type = 0;
        QByteArray payload;
    };
    static constexpr int maxRecord = 16 << 20; // (a frame is under 1 MB; more means a broken stream)
    // Takes the next bytes and appends the records they complete; false once a record's length is
    // past maxRecord (the stream is broken: stop reading it).
    bool feed(const QByteArray &bytes, QList<Record> *out);
    void clear() { m_buf.clear(); m_broken = false; }
    int pending() const { return int(m_buf.size()); }

private:
    QByteArray m_buf;
    bool m_broken = false;
};

class DeviceScreen : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *server READ server WRITE setServer NOTIFY serverChanged) // the backend
    Q_PROPERTY(QString threadId READ threadId WRITE setThreadId NOTIFY threadIdChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    // idle (not watching), connecting, live, reconnecting, ended (E: `message` is its reason),
    // error (`status` the HTTP status before the stream, 0 for a lost connection; `message` the server's words)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(QString endedBy READ endedBy NOTIFY stateChanged)
    Q_PROPERTY(int status READ status NOTIFY stateChanged)
    // the last M: {width, height, rotation, device_width, device_height, max_fps, viewers}
    Q_PROPERTY(QVariantMap meta READ meta NOTIFY metaChanged)
    Q_PROPERTY(int viewers READ viewers NOTIFY metaChanged)
    Q_PROPERTY(bool hasFrame READ hasFrame NOTIFY frameChanged)
    Q_PROPERTY(int frames READ frames NOTIFY frameChanged)            // frames shown since it was made
    Q_PROPERTY(double lastFrameAt READ lastFrameAt NOTIFY frameChanged) // this clock, ms
    Q_PROPERTY(QSize frameSize READ frameSize NOTIFY frameChanged)
    // where the picture is (or will be) drawn in the item: for the frame drawn around it
    Q_PROPERTY(QRectF picture READ picture NOTIFY pictureChanged)
    Q_PROPERTY(qreal radius READ radius WRITE setRadius NOTIFY pictureChanged)

public:
    explicit DeviceScreen(QQuickItem *parent = nullptr);
    ~DeviceScreen() override;

    QObject *server() const;
    void setServer(QObject *s);
    QString threadId() const { return m_threadId; }
    void setThreadId(const QString &id);
    bool active() const { return m_active; }
    void setActive(bool on);
    QString state() const { return m_state; }
    QString message() const { return m_message; }
    QString endedBy() const { return m_endedBy; }
    int status() const { return m_status; }
    QVariantMap meta() const { return m_meta; }
    int viewers() const { return m_meta.value("viewers").toInt(); }
    bool hasFrame() const { return !m_image.isNull(); }
    int frames() const { return m_frames; }
    double lastFrameAt() const { return double(m_lastFrameAt); }
    QSize frameSize() const { return m_image.size(); }
    QRectF picture() const;
    qreal radius() const { return m_radius; }
    void setRadius(qreal r);
    bool streaming() const { return m_reply != nullptr; }

    // watch again (after an end or an error), from the start
    Q_INVOKABLE void restart();

    void paint(QPainter *p) override;

    // A frame's JPEG as a picture; none when it isn't one, or when either side is past
    // maxFrameSide (the largest device shape is 1200x1920; a turned one 2400 wide).
    static constexpr int maxFrameSide = 4096;
    static QImage decodeFrame(const QByteArray &jpeg);

    // (tests) the retry delays, ms: 1000, 2000, 4000
    QList<int> retryDelays{1000, 2000, 4000};

signals:
    void serverChanged();
    void threadIdChanged();
    void activeChanged();
    void stateChanged();
    void metaChanged();
    void frameChanged();
    void pictureChanged();

protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    friend class SwitchboardTests; // (decodes a frame without a server)
    void open();
    void stop();
    void onData();
    void onFinished(QNetworkReply *r);
    void takeRecords(const QList<ScreenRecords::Record> &recs);
    void decode(const QByteArray &jpeg);
    void decoded(const QImage &img, int gen);
    void setState(const QString &s, const QString &message = {}, int status = 0, const QString &by = {});
    static QString words(int status, const QString &serverError);

    QPointer<Backend> m_backend;
    QString m_threadId;
    bool m_active = false;
    QString m_state = "idle";
    QString m_message, m_endedBy;
    int m_status = 0;
    QVariantMap m_meta;
    QImage m_image;
    int m_frames = 0;
    qint64 m_lastFrameAt = 0;
    qreal m_radius = 10;

    QNetworkReply *m_reply = nullptr;
    int m_gen = 0;            // the request's; an answer of an older one is dropped
    ScreenRecords m_records;
    bool m_ended = false;     // E came: no retry
    bool m_gotRecord = false; // this connection has given a record (a retry after it starts again from 1 s)
    int m_retries = 0;
    QTimer m_retry;
    QTimer m_wait;            // the backend not ready to send yet (its first /whoami): asked again
    // decoding: one at a time, the newest waiting (older ones skipped)
    bool m_decoding = false;
    QByteArray m_nextJpeg;
    int m_decodeGen = 0;
};
