#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <functional>

class Backend;

// The downloads the user asked for, one state per file, whatever row or view shows it
// (switchboard-core: docs/site/reference/client-contract.md, "Downloading files"; the same rules as
// Android's core/store/Downloads.kt: change both). They go on when the user opens another chat; what
// arrived of one that ended early is kept in the attachment cache, where the next try goes on.
class Downloads : public QObject {
    Q_OBJECT
public:
    explicit Downloads(Backend *backend);

    // kind: "File" (a file row), "Save" (a Download button), "Pages" (a document's preview PDF);
    // a download's key is "<kind>:<sha>".
    // {phase: "" (never asked) | running | waiting (no byte for a while) | stopped | failed | done,
    //  received, total (-1: unknown), started, opened (slow enough to show), saving, perSecond,
    //  left (seconds, -1), why, resumable, recent (ended while its row shows), saved (the file's
    //  path, outside the cache), url (the copy in the cache), here (the cache has it), opensHere}
    Q_INVOKABLE QVariantMap state(const QString &kind, const QString &sha, const QString &name);
    // file: {sha, name, size, mime}. One under way ignores it; one that is here is opened or shown.
    Q_INVOKABLE void start(const QString &kind, const QVariantMap &file);
    // a Save to a place the user picked, replacing what is there
    Q_INVOKABLE void saveAs(const QVariantMap &file, const QString &target);
    Q_INVOKABLE void stop(const QString &key);
    // what the toast's action, or the row's, does now: shows or opens it, or goes on with it
    Q_INVOKABLE void act(const QString &key);
    // a row that shows it is on screen, or went
    Q_INVOKABLE void shows(const QString &key, bool on);

    void tick(); // takes in what came since the last time
    bool ticks = true; // (tests call tick themselves)
    std::function<qint64()> now;
    std::function<bool()> inFront; // the app has the user's attention
    static bool opensHere(const QString &name);

    static constexpr int TickMs = 250, OpenMs = 250, SayMs = 1000, StallMs = 5000, QuickMs = 3000, DoubleClickMs = 500;

signals:
    void changed(const QString &key);
    void told(const QString &message, const QString &action, const QString &key);

private:
    friend class SwitchboardTests;
    struct Item {
        Item() = default;
        Item(const QString &kind, const QString &sha, const QString &name, const QString &mime = {}) : kind(kind), sha(sha), name(name), mime(mime) {}
        QString kind, sha, name, mime, phase, why, saved, path, target;
        qint64 received = 0, total = -1, perSecond = 0;
        double left = -1;
        bool started = false, opened = false, saving = false, resumable = true, recent = false;
        QString key() const { return kind + ":" + sha; }
        bool active() const { return phase == "running" || phase == "waiting"; }
    };
    struct Run {
        int handle = 0;
        qint64 at = 0, bytes = -1, byteAt = 0, saidAt = 0;
        qint64 got = -1, total = -1; // as the transfer last said
        QList<QPair<qint64, qint64>> samples; // (when, bytes) of the last 10 s
        qint64 measured = -1;                 // since when
    };
    Item *known(const QString &kind, const QString &sha, const QString &name);
    void begin(Item item);
    void arrived(const QString &key, int handle, const QString &path);
    void copied(const QString &key, int handle, const QString &saved, bool room, const QString &why);
    void done(const QString &key);
    void failed(const QString &key, const QString &why, bool resumable, qint64 kept);
    void tell(const Item &item);
    void returned();
    void set(const Item &item);
    bool seen(const QString &key) const { return m_shown.value(key) > 0; }
    QPair<QString, bool> words(const QString &why) const;

    Backend *const m_backend;
    QHash<QString, Item> m_items;
    QHash<QString, Run> m_runs;
    QHash<QString, int> m_shown;
    QStringList m_unseen; // ended while the user was elsewhere
    QTimer m_timer;
    QElapsedTimer m_clock;
};
