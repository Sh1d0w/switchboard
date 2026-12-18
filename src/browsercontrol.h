#pragma once

// Take control of a chat's browser (switchboard-core: docs/site/reference/client-contract.md,
// "Take control"; docs/site/how-to/browser-for-agents.md, "Taking control"). One viewer at a
// time holds the page: its pointer, wheel, keys and text go up beside the live view as input
// messages, POST /threads/{id}/resources/browser/input {control, seq, m, events}, one at a time,
// at most one every 33 ms, pointer moves merged to the last; `m` the n of the M record of the
// frame shown (the server drops a message for another picture); coordinates in that frame's
// pixels. Taken and handed back with POST …/browser/control. Nothing is ever sent unless this
// app holds control: every input call below is a no-op otherwise. The token lives in memory only.
// The C record {held, you, idle_s, reason?} (first in every stream, again on each change and
// every 5 s) says who holds it; it and a 409 "you're not in control" end this app's hold.
// DeviceScreen turns Qt's events into the calls below and feeds the records in.

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointF>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <functional>

class QKeyEvent;

class BrowserControl : public QObject {
    Q_OBJECT
    // off (not this app's), taking, on (this app holds it), releasing
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool on READ on NOTIFY changed)
    // the last C: someone holds it (this app or another viewer)
    Q_PROPERTY(bool held READ held NOTIFY changed)
    Q_PROPERTY(bool other READ other NOTIFY changed) // another viewer holds it
    // seconds before control lapses without input (counted down here between C records)
    Q_PROPERTY(int idleLeft READ idleLeft NOTIFY idleChanged)
    // the server's words for a refused take or input ("another viewer is in control", "too fast"), shown as they come
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // why this app's control ended ("you handed it back", "5 minutes without input"…), until taken again
    Q_PROPERTY(QString ended READ ended NOTIFY changed)

public:
    // sends a body to …/browser/{route} ("control" or "input"); the answer: the HTTP status (0
    // when the server wasn't reached), the body
    using Answer = std::function<void(int status, const QByteArray &body)>;
    using Sender = std::function<void(const QString &route, const QByteArray &body, Answer answer)>;

    explicit BrowserControl(QObject *parent = nullptr);

    static constexpr int messageMax = 128 << 10; // a message, as sent (a text event's 16 KB always fits)
    static constexpr int eventsMax = 64;
    static constexpr int textMax = 16 << 10;      // a text event's UTF-8
    static constexpr int gapMs = 33;              // between messages, at least
    static constexpr int idleFull = 300;          // s, from each message
    static constexpr int urlMax = 4 << 10;
    enum Mods { Alt = 1, Ctrl = 2, Meta = 4, Shift = 8 };

    void setSender(Sender s) { m_send = std::move(s); }
    QString state() const { return m_state; }
    bool on() const { return m_state == QLatin1String("on"); }
    // this app's hold: on, or being taken again after a reconnect (input waits for it)
    bool holding() const { return !m_token.isEmpty() && (on() || m_state == QLatin1String("taking")); }
    bool held() const { return m_held; }
    // another viewer's (a hold the last C calls this stream's, with no token here, isn't: a take
    // whose answer was lost is taken again, and the server answers with the same token)
    bool other() const { return m_held && !m_cYou && m_state != QLatin1String("on"); }
    int idleLeft() const;
    QString error() const { return m_error; }
    QString ended() const { return m_ended; }

    // ---- from the live stream ----
    // a stream's first M names it (`viewer`); a new one after a reconnect takes control again with the token
    void setViewer(const QString &viewer);
    // a stream is being opened: the one before is gone, and its id with it (a take waits for the new one's)
    void streamOpening() { m_viewer.clear(); }
    // the stream this app holds control through went (a reconnect follows): the server keeps the
    // hold goneMs for it to come back
    void streamGone();
    static constexpr int goneMs = 10000;
    qint64 goneAtForTests = 0; // (tests: moves the moment the stream went)
    // the picture shown: its M's n and its frames' size (events queued for another picture go)
    void setFrame(qint64 n, int width, int height);
    void takeC(const QVariantMap &c);
    // the stream ended (E: the browser stopped) or this view closes: control is over here
    void streamEnded(const QString &reason);

    // ---- the user's ----
    Q_INVOKABLE void take();
    // hands back (Hand back, Ctrl+Alt+Esc; the window hidden or closed). `why`: said instead of
    // "you handed it back" when the app does it by itself (the view's stream broke)
    Q_INVOKABLE void handBack(const QString &why = {});
    Q_INVOKABLE void nav(const QString &to);       // back, forward, reload
    Q_INVOKABLE QString go(const QString &address); // "" sent, else why not
    Q_INVOKABLE void answerDialog(bool accept, const QString &text = {});
    // explicit paste (Ctrl+V, Shift+Insert, the Paste button): "" sent, else why not
    Q_INVOKABLE QString paste(const QString &text);
    Q_INVOKABLE QString pasteClipboard(); // the Paste button: the clipboard's text, read now

    // in the frame's pixels; button: left, middle, right
    void move(double x, double y, int mods);
    void button(bool down, double x, double y, const QString &button, int count, int mods);
    void wheel(double x, double y, double dx, double dy, int mods);
    // a key, by the DOM's code (the table's); key: its character for a character key
    void key(bool down, const QString &code, const QString &key, int mods, bool repeat);
    void text(const QString &text);
    // the view lost focus: the up of every key and button held
    void releaseHeld();

    // Qt's key event as the contract's: {code, key} for a key in its table, else {text} for a
    // key that gives a character, else {} (not sent). The physical key comes from the native
    // scan code where the platform gives an XKB one (Wayland, X11), else from Qt's key.
    static QVariantMap keyOf(const QKeyEvent *e, bool xkb);
    static QString codeOfScan(quint32 xkbKeycode);
    static QString codeOfKey(int qtKey);
    static int modsOf(Qt::KeyboardModifiers m);
    // a wheel event's scroll in CSS pixels: a notch (120, no phase: a mouse, or Hyprland's
    // touchpad-tagged notches) is 100 px; a touchpad's pixels scaled by `cssPerPx`
    static QPointF wheelDelta(QPoint angle, QPoint pixels, Qt::ScrollPhase phase, double cssPerPx);
    // the address line's: https:// added to one without a scheme; "" for one this can't send
    static QString address(const QString &typed, QString *why);
    // a text's first `bytes` of UTF-8 at most, never half a character
    static QString clipped(const QString &text, int bytes);

    // (tests) the messages' JSON as sent, oldest first; the holder's token
    QList<QJsonObject> sentForTests;
    QString tokenForTests() const { return m_token; }

signals:
    void changed();
    void idleChanged();
    // the server took a line of the log for the user ("You reloaded the page"): nothing here, the A record says it

private:
    void setState(const QString &s);
    void setError(const QString &e);
    void queue(const QJsonObject &ev, bool mergeMove = false);
    void schedule();
    void flush();
    void answered(int status, const QByteArray &body, const QByteArray &sent, int tries);
    void lost(const QString &why);
    void control(const QJsonObject &body, std::function<void(int, const QJsonObject &)> done);

    Sender m_send;
    QString m_state = QStringLiteral("off");
    QString m_token;   // in memory only
    QString m_viewer;
    qint64 m_n = -1;
    int m_w = 0, m_h = 0;
    qint64 m_seq = 0;
    bool m_held = false;
    bool m_cYou = false;     // the last C's `you`, as it came
    int m_hold = 0;          // counts this app's holds and their ends: an answer for an older one is dropped
    int m_takes = 0;         // counts takes: one answered after its view moved on is handed back
    int m_idle = 0;          // s, at m_idleAt
    qint64 m_idleAt = 0;     // ms
    qint64 m_takenAt = 0;
    qint64 m_goneAt = 0;     // ms, when the hold's stream went (0: it's there)
    QString m_error, m_ended;
    QJsonArray m_queue;
    bool m_inFlight = false;
    qint64 m_lastSent = 0;
    QTimer m_flush, m_tick;
    QSet<QString> m_keys;    // codes held down (their down sent)
    QHash<QString, QPointF> m_buttons; // buttons held, where
    QPointF m_at{-1, -1};    // the pointer's last place
    int m_atMods = 0;
};
