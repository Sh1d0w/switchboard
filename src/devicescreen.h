#pragma once

// The live screen of a chat's Android device, or of its browser's page, view only
// (switchboard-core: docs/site/reference/client-contract.md, "The live screen", "The browser's
// live view"; RES-014, RES-018). The server answers GET /threads/{id}/resources/{kind}/screen
// with a stream of records (a type byte, a 4-byte big-endian length, the payload): M the frames'
// size and the viewers (a browser's: its page's address, title and tabs too), F a capture time
// and a JPEG, K a keep-alive, A an action of the agent's for the browser's log, C who is in control
// of the browser, E the end with its reason (a record of a type it doesn't know is skipped). DeviceScreen owns
// that request, reads it as it
// comes, decodes the newest JPEG off the GUI thread and paints it scaled to fit (never more than
// 2x, aspect kept). Nothing is ever sent to the device: the request has no body and no parameters.
// The stream runs only while `active` (the window shown and not minimised); a connection lost
// without an E is tried again three times (1, 2, 4 s).

#include "browsercontrol.h"
#include <QAbstractListModel>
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

// The browser's action log: the A records of the stream, oldest first, at most `cap` (the oldest
// go first). Each row's fields are the record's own, kept only when they have the contract's
// types (strings, numbers), its strings without control characters and clipped: they are the
// page's words, shown as plain text only. A record that isn't a JSON object is skipped.
class ScreenActions : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role { TRole = Qt::UserRole + 1, KindRole, ByRole, TextRole, XRole, YRole, UrlRole, SeqRole, HasPointRole };
    explicit ScreenActions(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    struct Action {
        qint64 t = 0;
        QString kind, by, text, url;
        double x = -1, y = -1; // (-1: none)
        int seq = 0;
        bool hasPoint() const { return x >= 0 && y >= 0; }
    };
    static constexpr int cap = 500;
    static constexpr int maxText = 400; // (the server clips at 200 and 300; past it, not the server's)
    // a record's action, or none (ok false) when it isn't a JSON object
    static Action parse(const QByteArray &payload, bool *ok);
    static QString clean(const QString &s, int max);
    void append(const QList<Action> &list);
    int takeSeq() { return ++m_seq; } // for an action named before it's appended
    void clear();
    int count() const { return int(m_rows.size()); }
    const Action &at(int i) const { return m_rows.at(i); }
    Q_INVOKABLE QVariantMap get(int i) const;
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();

private:
    QList<Action> m_rows;
    int m_seq = 0;
};

class DeviceScreen : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *server READ server WRITE setServer NOTIFY serverChanged) // the backend
    Q_PROPERTY(QString threadId READ threadId WRITE setThreadId NOTIFY threadIdChanged)
    // whose screen: "android" (the device's, the default) or "browser" (its page)
    Q_PROPERTY(QString kind READ kind WRITE setKind NOTIFY kindChanged)
    // the browser's action log (A records), oldest first; emptied when a new connection gives its first record
    Q_PROPERTY(QObject *actions READ actions CONSTANT)
    // take control of a browser's page (BrowserControl): while it's this app's, the picture takes
    // the pointer, wheel, keys and text; otherwise nothing here is sent anywhere
    Q_PROPERTY(QObject *control READ control CONSTANT)
    // the last click on the page shown ({x, y, t, by, seq}: the frame's pixels, the server's ms, its
    // row in `actions`): {} once the page changes, or 5 s after it (by the frames' clock, or this one's)
    Q_PROPERTY(QVariantMap lastClick READ lastClick NOTIFY lastClickChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    // idle (not watching), connecting, live, reconnecting, ended (E: `message` is its reason),
    // error (`status` the HTTP status before the stream, 0 for a lost connection; `message` the server's words)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(QString endedBy READ endedBy NOTIFY stateChanged)
    Q_PROPERTY(int status READ status NOTIFY stateChanged)
    // the last M: {width, height, rotation, device_width, device_height, max_fps, viewers}; a
    // browser's {width, height, css_width, css_height, url, title, tabs, chrome, max_fps, viewers, n}
    Q_PROPERTY(QVariantMap meta READ meta NOTIFY metaChanged)
    Q_PROPERTY(int viewers READ viewers NOTIFY metaChanged)
    Q_PROPERTY(bool hasFrame READ hasFrame NOTIFY frameChanged)
    Q_PROPERTY(int frames READ frames NOTIFY frameChanged)            // frames shown since it was made
    Q_PROPERTY(double lastFrameAt READ lastFrameAt NOTIFY frameChanged) // this clock, ms
    Q_PROPERTY(QSize frameSize READ frameSize NOTIFY frameChanged)
    // where the picture is (or will be) drawn in the item: for the frame drawn around it
    Q_PROPERTY(QRectF picture READ picture NOTIFY pictureChanged)
    Q_PROPERTY(qreal radius READ radius WRITE setRadius NOTIFY pictureChanged)
    Q_PROPERTY(bool squareTop MEMBER m_squareTop NOTIFY pictureChanged) // (under a bar: only the lower corners are round)

public:
    explicit DeviceScreen(QQuickItem *parent = nullptr);
    ~DeviceScreen() override;

    QObject *server() const;
    void setServer(QObject *s);
    QString threadId() const { return m_threadId; }
    void setThreadId(const QString &id);
    QString kind() const { return m_kind; }
    void setKind(const QString &k);
    QObject *actions() { return &m_actions; }
    ScreenActions &actionLog() { return m_actions; }
    QObject *control() { return &m_control; }
    BrowserControl &browserControl() { return m_control; }
    QVariantMap lastClick() const { return m_click; }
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
    static constexpr qint64 clickShownMs = 5000; // a click's marker, while the newest frame is this close after it
    int clickHoldMs = int(clickShownMs);          // and at most this long by this clock: a still page sends no frames, a backlog comes before one (tests change it)

    // (tests) the retry delays, ms: 1000, 2000, 4000
    QList<int> retryDelays{1000, 2000, 4000};

signals:
    void serverChanged();
    void threadIdChanged();
    void kindChanged();
    void lastClickChanged();
    void activeChanged();
    void stateChanged();
    void metaChanged();
    void frameChanged();
    void pictureChanged();

protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    // the user's input, while this app holds the browser (else ignored: nothing is sent)
    bool event(QEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;
    void focusOutEvent(QFocusEvent *e) override;

private:
    friend class SwitchboardTests; // (decodes a frame without a server)
    void open();
    void stop();
    void onData();
    void onFinished(QNetworkReply *r);
    void takeRecords(const QList<ScreenRecords::Record> &recs);
    void decode(const QByteArray &jpeg, qint64 n = -1); // n: the M's the frame came after (a browser's)
    void decoded(const QImage &img, int gen, qint64 n);
    void endControl(const QString &why);
    void setState(const QString &s, const QString &message = {}, int status = 0, const QString &by = {});
    static QString words(int status, const QString &serverError, const QString &kind = QStringLiteral("android"));
    void setClick(const QVariantMap &c, qint64 age = 0);
    void controlChanged();
    QPointF framePoint(QPointF at) const; // the item's point in the frame's pixels
    bool handleKey(QKeyEvent *e, bool down);

    BrowserControl m_control;
    bool m_controlled = false; // (as controlChanged() last saw it)
    int m_clickCount = 1; // (a double click's down and up carry 2)

    QPointer<Backend> m_backend;
    QString m_threadId;
    QString m_kind = QStringLiteral("android");
    ScreenActions m_actions;
    QVariantMap m_click;
    QTimer m_clickGone;
    qint64 m_frameAt = 0;     // the newest frame's capture time (the server's clock)
    bool m_active = false;
    QString m_state = "idle";
    QString m_message, m_endedBy;
    int m_status = 0;
    QVariantMap m_meta;
    QImage m_image;
    int m_frames = 0;
    qint64 m_lastFrameAt = 0;
    qreal m_radius = 10;
    bool m_squareTop = false;

    QNetworkReply *m_reply = nullptr;
    int m_gen = 0;            // the request's; an answer of an older one is dropped
    ScreenRecords m_records;
    bool m_ended = false;     // E came: no retry
    bool m_gotFrame = false;  // ...and a frame: the actions before it are its backlog
    bool m_gotRecord = false; // this connection has given a record (a retry after it starts again from 1 s)
    int m_retries = 0;
    QTimer m_retry;
    QTimer m_wait;            // the backend not ready to send yet (its first /whoami): asked again
    // decoding: one at a time, the newest waiting (older ones skipped)
    bool m_decoding = false;
    QByteArray m_nextJpeg;
    qint64 m_nextN = -1;
    qint64 m_metaN = -1;      // the newest M's n (a browser's)
    qint64 m_shownN = -1;     // the n of the M the frame shown came after
    int m_decodeGen = 0;
};
