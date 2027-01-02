#pragma once

// Desktop notifications and the chime: what needs the user (an inbox item: an approval, a
// question, a sign-in, an automation that couldn't start) and, if asked for, a chat the user
// started finishing its turn. Settings → Notifications: Off, Sound only, Notification only, Sound and
// notification.
// Notifier decides what to say and when; a NotificationSink shows it (DBusNotifications: the
// freedesktop service over the session bus) and a Chime plays the sound, so tests give it fakes.

#include <QDBusConnection>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <functional>

class Backend;
class QDBusServiceWatcher;
class QWindow;

// One notification as the app means it; the sink turns it into the desktop's.
struct Note {
    QString summary; // plain text
    QString body;    // plain text (a sink whose desktop reads markup escapes it)
    int urgency = 1; // 0 low, 1 normal, 2 critical
};

// Where notifications go. show() under a key the app picks: again under the same key, it
// replaces the one shown; activated() when the user clicked it (its default action), with the
// desktop's activation token when it sent one; closed() when it went away on the desktop's side.
class NotificationSink : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    static constexpr int ShowMs = 5000; // how long one stays on screen (Notifier closes it then)
    virtual bool available() const = 0; // a notification service answers
    virtual void show(int key, const Note &note) = 0;
    virtual void close(int key) = 0;
signals:
    void availableChanged();
    void activated(int key, const QString &token);
    void closed(int key);
};

// Writes data to path unless the file holds exactly that already. Through a temporary file
// renamed into place, so another instance starting at the same moment never reads half a file
// (and a read-only copy from an older build is replaced). False when it couldn't be written.
bool writeCacheFile(const QString &path, const QByteArray &data);

// org.freedesktop.Notifications on the session bus (mako, the Omarchy shell, GNOME, KDE…).
// Every call is asynchronous: a daemon that hangs never holds up the window. Unavailable when
// there's no session bus or nothing owns the name (Settings then says only the sound plays);
// a daemon that starts or restarts later is noticed.
class DBusNotifications : public NotificationSink {
    Q_OBJECT
public:
    explicit DBusNotifications(QObject *parent = nullptr); // the session bus
    explicit DBusNotifications(const QDBusConnection &bus, QObject *parent = nullptr); // (tests: a bus of their own)
    bool available() const override { return m_available; }
    void show(int key, const Note &note) override;
    void close(int key) override;
    // Notify's arguments (susssasa{sv}i) in the exact types the specification wants. markup:
    // the server shows body markup (the text is escaped); actions: it has actions (a click
    // invokes "default"). icon: a theme icon's name, else imagePath, a picture of the icon.
    static QVariantList notifyArgs(const Note &note, uint replaces, bool markup, bool actions,
                                   const QString &icon, const QString &imagePath = {});

private slots:
    void onActionInvoked(uint id, const QString &action);
    void onActivationToken(uint id, const QString &token);
    void onClosed(uint id, uint reason);

private:
    struct Entry {
        uint id = 0;          // the server's, once Notify answered
        bool waiting = false; // a Notify is on its way
        bool again = false;   // shown again meanwhile: sent once the id is known
        bool closing = false; // closed meanwhile: closed once the id is known
        Note note;
    };
    void probe();
    void send(int key);
    void closeId(uint id);
    void forgetAll();
    int keyOf(uint id) const;
    void setAvailable(bool on);
    QHash<int, Entry> m_entries;
    QHash<uint, QString> m_tokens; // ActivationToken comes just before its ActionInvoked
    QDBusConnection m_bus;
    QStringList m_caps;
    bool m_available = false;
    int m_owner = 0; // counts the service's owners: an answer from an earlier one is dropped
    int m_probe = 0; // the newest GetCapabilities asked: only its answer counts
    QDBusServiceWatcher *m_watcher = nullptr;
    QString m_icon, m_imagePath;
    friend class SwitchboardTests;
};

// The sound: played for each notification but in "Notification only" (and alone in "Sound only").
class Chime : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void play() = 0;
    // The chime itself, made here (no sound file from elsewhere): two soft bell notes a fourth
    // apart, G5 then C6, about 0.7 s, as a 16-bit mono 44.1 kHz WAV.
    static QByteArray wav();
};

class Notifier : public QObject {
    Q_OBJECT
    // "off", "sound" (the chime only), "silent" (a notification only) or "both"
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY settingsChanged)
    Q_PROPERTY(bool needsYou READ needsYou WRITE setNeedsYou NOTIFY settingsChanged)
    Q_PROPERTY(bool finished READ finished WRITE setFinished NOTIFY settingsChanged)
    // another Owner device's approval request: a notification even in "Sound only"
    Q_PROPERTY(bool approvals READ approvals WRITE setApprovals NOTIFY settingsChanged)
    // a notification service answers (without one, "both" plays only the sound)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
public:
    Notifier(Backend *backend, NotificationSink *sink, Chime *chime, QObject *parent = nullptr);

    QString mode() const { return m_mode; }
    void setMode(const QString &mode);
    bool needsYou() const { return m_needsYou; }
    void setNeedsYou(bool on);
    bool finished() const { return m_finished; }
    void setFinished(bool on);
    bool approvals() const { return m_approvals; }
    void setApprovals(bool on);
    bool available() const;

    // The window: whether it's in front (nothing notifies for the chat shown in it then), and
    // what a click brings forward.
    void setWindow(QWindow *window);
    // How long new things wait to be told together (one notification for a burst).
    void setCoalesceMs(int ms) { m_flush.setInterval(ms); }
    // Now, in ms (tests set it: the chime's spacing).
    std::function<qint64()> now;

    // Settings' "Test notification": as the mode says, a notification and/or the chime.
    Q_INVOKABLE void test();

    // What one inbox item says: chat is the chat's name, project the project's.
    static Note describe(const QVariantMap &item, const QString &chat, const QString &project);
    // What an approval request says: the device only, never the change (a lock screen shows it).
    static Note approvalNote(const QVariantMap &card);

signals:
    void settingsChanged();
    void availableChanged();
    // A click: open what it was about (Main.qml), as Needs you's own link does.
    void openItem(const QVariantMap &item);
    void openInbox();
    void openChat(const QString &projectId, const QString &threadId);
    void openApproval(const QString &id);

private slots:
    void seen(); // the window is in front on a chat: what it told of that chat is done

private:
    struct Shown {
        int key = 0;     // the sink's key while it's on screen, else 0
        QStringList ids; // inbox ids (Needs you) or chat ids (finished) it tells of
    };
    void inboxChanged();
    void approvalsChanged();
    void streamEvent(const QVariantMap &ev);
    void modelWaitEnded(const QString &threadId);
    void flush();
    bool showsNotes() const; // the mode has notifications, not the chime alone
    void show(int key, const Note &note);
    void stopTimer(int key); // the next show() gives it its whole time again
    void close(int key);
    void forget(int key);
    void showNeeds();
    void showMachines();
    void showDone();
    void closeShown(Shown &s);
    void chime();
    void raise(const QString &token);
    void clicked(int key, const QString &token);
    bool looking(const QString &threadId) const;
    bool stillDone(const QString &threadId) const;
    QString chatTitle(const QString &threadId) const;
    QString projectName(const QString &projectId) const;
    Note needsNote(const QString &id) const;
    Note doneNote(const QString &threadId) const;

    Backend *m_backend;
    NotificationSink *m_sink;
    Chime *m_chime;
    QPointer<QWindow> m_window;
    QString m_mode;
    bool m_needsYou = true, m_finished = false, m_approvals = true;
    QHash<QString, int> m_cards; // approval requests on screen: card id → the sink's key
    QSet<QString> m_cardsTold;    // told once each, ever (pruned to the pending ones)
    bool m_baseline = false;            // the first inbox after the start was taken as it was
    // Inbox ids seen: each notifies once at most. Every id still in the inbox stays; of those
    // that left it (answered: the server never sends one again) the newest KnownMax are kept, so
    // an app left running for months doesn't grow.
    static constexpr int KnownMax = 2048;
    QSet<QString> m_known;
    QStringList m_knownOrder;           // m_known, oldest first
    QHash<QString, QVariantMap> m_items; // the inbox now, by id
    QStringList m_newNeeds, m_newDone;  // waiting for the flush (inbox ids, chat ids)
    // chats whose turn failed on their model (error model_unreachable, before its run_finished):
    // they wait for it and carry on by themselves, not finished, until their next turn starts
    QSet<QString> m_modelWaiting;
    // chats told as failed until their next turn, and why: their wait for a model was given up
    // (Backend::modelWaitEnded), or the ChatGPT plan stopped them
    QHash<QString, QString> m_failed;
    Shown m_needs, m_done;
    Shown m_machines; // machines' notices, which aren't in Needs you (Ui.machineNotice)
    QHash<int, QTimer *> m_expiry; // what's on screen, by key: closed when its time is over
    int m_nextKey = 1, m_testKey = 0;
    qint64 m_lastFinish = 0;            // the newest run_finished event taken (a replay is older)
    qint64 m_lastChime = -1;
    QHash<QString, QString> m_lastText; // a top-level chat's latest agent text, one line
    QTimer m_flush;
    friend class SwitchboardTests;
};
