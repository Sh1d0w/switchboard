#include "notifier.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaMethod>
#include <QMetaProperty>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QVector>
#include <QWindow>
#include <algorithm>
#include <cmath>

#include "backend.h"

// ---------- the freedesktop notification service ----------
// The Desktop Notifications Specification 1.2: Notify, CloseNotification, GetCapabilities;
// the signals ActionInvoked, ActivationToken (just before ActionInvoked) and NotificationClosed.

static const QString Service = QStringLiteral("org.freedesktop.Notifications");
static const QString Path = QStringLiteral("/org/freedesktop/Notifications");
static const QString Iface = QStringLiteral("org.freedesktop.Notifications");

bool writeCacheFile(const QString &path, const QByteArray &data) {
    QFile have(path);
    if (have.open(QIODevice::ReadOnly) && have.readAll() == data)
        return true;
    have.close();
    // (a copy out of the app's resources is read-only, and QSaveFile won't replace such a file)
    if (have.exists() && !(have.permissions() & QFileDevice::WriteOwner))
        have.setPermissions(have.permissions() | QFileDevice::WriteOwner);
    QSaveFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(data) == data.size() && out.commit();
}

DBusNotifications::DBusNotifications(QObject *parent) : DBusNotifications(QDBusConnection::sessionBus(), parent) {}

DBusNotifications::DBusNotifications(const QDBusConnection &connection, QObject *parent) : NotificationSink(parent), m_bus(connection) {
    QDBusConnection &bus = m_bus;
    if (!bus.isConnected())
        return; // no session bus: unavailable for good (the chime still plays)
    bus.connect(Service, Path, Iface, "ActionInvoked", this, SLOT(onActionInvoked(uint,QString)));
    bus.connect(Service, Path, Iface, "ActivationToken", this, SLOT(onActivationToken(uint,QString)));
    bus.connect(Service, Path, Iface, "NotificationClosed", this, SLOT(onClosed(uint,uint)));
    // a daemon that starts, restarts or quits after the app did: what it showed is gone
    m_watcher = new QDBusServiceWatcher(Service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &owner) {
        ++m_owner; // (answers still on their way from the last one are its own: dropped)
        forgetAll();
        if (owner.isEmpty()) {
            ++m_probe;
            m_caps.clear();
            setAvailable(false);
        } else {
            probe();
        }
    });
    // The installed icon by its name (pkgbuild installs it in hicolor); from a build, a copy of
    // the bundled one as a picture.
    if (QIcon::hasThemeIcon(QStringLiteral("switchboard"))) {
        m_icon = QStringLiteral("switchboard");
    } else {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        const QString path = dir + "/switchboard.svg";
        QFile bundled(QStringLiteral(":/switchboard.svg"));
        if (QDir().mkpath(dir) && bundled.open(QIODevice::ReadOnly) && writeCacheFile(path, bundled.readAll()))
            m_imagePath = path;
    }
    probe(); // (a daemon that's started on demand starts now)
}

void DBusNotifications::setAvailable(bool on) {
    if (on == m_available)
        return;
    m_available = on;
    emit availableChanged();
}

void DBusNotifications::probe() {
    const QDBusMessage m = QDBusMessage::createMethodCall(Service, Path, Iface, "GetCapabilities");
    const int asked = ++m_probe;
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, asked](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (asked != m_probe)
            return; // (the service changed hands since: the newer question's answer says how it is)
        const QDBusPendingReply<QStringList> r = *w;
        m_caps = r.isError() ? QStringList() : r.value();
        setAvailable(!r.isError());
    });
}

QVariantList DBusNotifications::notifyArgs(const Note &note, uint replaces, bool markup, bool actions,
                                           const QString &icon, const QString &imagePath) {
    QVariantMap hints{
        {"urgency", QVariant::fromValue<uchar>(uchar(std::clamp(note.urgency, 0, 2)))},
        {"desktop-entry", QStringLiteral("switchboard")},
        {"suppress-sound", true}, // the app plays its own chime
        // (libnotify's: whose window a click is about; the Omarchy shell focuses it by its pid)
        {"sender-pid", QVariant::fromValue<qint64>(QCoreApplication::applicationPid())},
    };
    if (!imagePath.isEmpty())
        hints.insert("image-path", imagePath);
    const QStringList acts = actions ? QStringList{QStringLiteral("default"), QCoreApplication::translate("Notifier", "Open")} : QStringList();
    // (agents write what's in the body: with markup on, every character shows as itself)
    const QString body = markup ? note.body.toHtmlEscaped() : note.body;
    return {QStringLiteral("Switchboard"), QVariant::fromValue<uint>(replaces), icon, note.summary, body,
            acts, hints, QVariant::fromValue<int>(ShowMs)};
}

void DBusNotifications::show(int key, const Note &note) {
    if (!m_available)
        return;
    Entry &e = m_entries[key];
    e.note = note;
    e.closing = false;
    if (e.waiting) {
        e.again = true; // (replaces it once its id is known)
        return;
    }
    send(key);
}

void DBusNotifications::send(int key) {
    Entry &e = m_entries[key];
    e.waiting = true;
    e.again = false;
    QDBusMessage m = QDBusMessage::createMethodCall(Service, Path, Iface, "Notify");
    m.setArguments(notifyArgs(e.note, e.id, m_caps.contains("body-markup"), m_caps.contains("actions"), m_icon, m_imagePath));
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, key, owner = m_owner](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (owner != m_owner)
            return; // (the daemon it was sent to is gone: its id means nothing to the next one)
        const QDBusPendingReply<uint> r = *w;
        auto it = m_entries.find(key);
        if (it == m_entries.end())
            return; // (forgotten meanwhile: the daemon went away)
        if (r.isError()) {
            m_entries.erase(it);
            emit closed(key);
            return;
        }
        it->id = r.value();
        it->waiting = false;
        if (it->closing) {
            const uint id = it->id;
            m_entries.erase(it);
            closeId(id);
        } else if (it->again) {
            send(key);
        }
    });
}

void DBusNotifications::close(int key) {
    auto it = m_entries.find(key);
    if (it == m_entries.end())
        return;
    if (it->waiting) {
        it->closing = true;
        return;
    }
    const uint id = it->id;
    m_entries.erase(it);
    m_tokens.remove(id);
    closeId(id);
}

void DBusNotifications::closeId(uint id) {
    if (id == 0)
        return;
    QDBusMessage m = QDBusMessage::createMethodCall(Service, Path, Iface, "CloseNotification");
    m.setArguments({QVariant::fromValue<uint>(id)});
    m_bus.asyncCall(m, 5000); // (its answer says nothing we need)
}

void DBusNotifications::forgetAll() {
    const QList<int> keys = m_entries.keys();
    m_entries.clear();
    m_tokens.clear();
    for (int key : keys)
        emit closed(key);
}

int DBusNotifications::keyOf(uint id) const {
    if (id == 0)
        return 0;
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it)
        if (it->id == id)
            return it.key();
    return 0; // (another app's: the signals go to every listener)
}

void DBusNotifications::onActivationToken(uint id, const QString &token) {
    if (keyOf(id))
        m_tokens.insert(id, token);
}

void DBusNotifications::onActionInvoked(uint id, const QString &action) {
    const int key = keyOf(id);
    if (!key)
        return;
    const QString token = m_tokens.take(id);
    if (action == QLatin1String("default"))
        emit activated(key, token);
}

void DBusNotifications::onClosed(uint id, uint) {
    m_tokens.remove(id);
    const int key = keyOf(id);
    if (!key)
        return;
    auto it = m_entries.find(key);
    if (it->waiting) {
        // Dismissed while its replacement is on its way: the service shows that one as a new
        // notification, whose id the answer brings. Forgetting the entry here would leave that
        // one on screen for good, with a click that does nothing.
        it->id = 0;
        return;
    }
    m_entries.erase(it);
    emit closed(key);
}

// ---------- the chime ----------

QByteArray Chime::wav() {
    constexpr int rate = 44100;
    constexpr double pi = 3.14159265358979323846;
    const int frames = rate * 7 / 10;
    QVector<double> pcm(frames, 0.0);
    struct Tone {
        double start, freq, decay, gain;
    };
    // G5, then C6 a little later and longer: a soft, rising "ding-ding"
    for (const Tone &t : {Tone{0.0, 783.99, 0.16, 1.0}, Tone{0.11, 1046.50, 0.26, 0.9}}) {
        for (int i = int(t.start * rate); i < frames; ++i) {
            const double x = i / double(rate) - t.start;
            const double env = std::min(1.0, x / 0.006) * std::exp(-x / t.decay) * t.gain; // 6 ms attack: no click
            const double w = 2 * pi * t.freq * x;
            // the fundamental, a brief bright strike (2nd partial), a touch of the 3rd
            pcm[i] += env * (std::sin(w) + 0.22 * std::exp(-x / 0.05) * std::sin(2 * w) + 0.08 * std::sin(3 * w));
        }
    }
    double peak = 0;
    for (double v : pcm)
        peak = std::max(peak, std::abs(v));
    const double scale = peak > 0 ? 0.5 / peak : 0; // -6 dBFS: the volume setting and the system's do the rest
    const int fade = rate * 30 / 1000;               // the last 30 ms down to silence
    QByteArray data;
    data.reserve(frames * 2);
    for (int i = 0; i < frames; ++i) {
        const double f = i >= frames - fade ? double(frames - 1 - i) / fade : 1.0;
        const auto s = qint16(std::lround(std::clamp(pcm[i] * scale * f, -1.0, 1.0) * 32767));
        data.append(char(s & 0xff)).append(char((s >> 8) & 0xff));
    }
    QByteArray out;
    auto u32 = [&out](quint32 v) { for (int i = 0; i < 4; ++i) out.append(char((v >> (8 * i)) & 0xff)); };
    auto u16 = [&out](quint16 v) { out.append(char(v & 0xff)).append(char(v >> 8)); };
    out.append("RIFF");
    u32(36 + data.size());
    out.append("WAVEfmt ");
    u32(16);       // the format chunk's size
    u16(1);        // PCM
    u16(1);        // mono
    u32(rate);
    u32(rate * 2); // bytes a second
    u16(2);        // bytes a frame
    u16(16);       // bits a sample
    out.append("data");
    u32(data.size());
    out.append(data);
    return out;
}

// ---------- what to say, and when ----------

static const QStringList Modes{QStringLiteral("off"), QStringLiteral("sound"), QStringLiteral("silent"), QStringLiteral("both")};

Notifier::Notifier(Backend *backend, NotificationSink *sink, Chime *chime, QObject *parent)
    : QObject(parent), m_backend(backend), m_sink(sink), m_chime(chime) {
    now = [] { return QDateTime::currentMSecsSinceEpoch(); };
    // (this computer's: ~/.config/switchboard/switchboard.conf)
    QSettings s;
    m_mode = s.value("notifications/mode", "both").toString();
    if (!Modes.contains(m_mode))
        m_mode = "both";
    m_needsYou = s.value("notifications/needsYou", true).toBool();
    m_finished = s.value("notifications/finished", false).toBool();
    m_approvals = s.value("notifications/approvals", true).toBool();
    m_flush.setSingleShot(true);
    m_flush.setInterval(1000);
    connect(&m_flush, &QTimer::timeout, this, &Notifier::flush);
    connect(backend, &Backend::inboxChanged, this, &Notifier::inboxChanged);
    connect(backend, &Backend::approvalsChanged, this, &Notifier::approvalsChanged);
    connect(backend, &Backend::eventReceived, this, &Notifier::streamEvent);
    connect(backend, &Backend::modelWaitEnded, this, &Notifier::modelWaitEnded);
    connect(backend, &Backend::threadSelected, this, &Notifier::seen);
    connect(sink, &NotificationSink::availableChanged, this, &Notifier::availableChanged);
    connect(sink, &NotificationSink::activated, this, &Notifier::clicked);
    connect(sink, &NotificationSink::closed, this, &Notifier::forget);
}

bool Notifier::showsNotes() const { return m_mode == QLatin1String("both") || m_mode == QLatin1String("silent"); }

// On screen for ShowMs, then closed from here: a desktop may keep one longer than it's asked to
// (the Omarchy shell for 16 s at least, a critical one for good). Shown again as its items are
// answered, it keeps the time it has left; news starts it anew (stopTimer()).
void Notifier::show(int key, const Note &note) {
    m_sink->show(key, note);
    if (m_expiry.contains(key))
        return;
    auto *t = new QTimer(this);
    t->setSingleShot(true);
    connect(t, &QTimer::timeout, this, [this, key] {
        close(key);
        forget(key);
    });
    m_expiry.insert(key, t);
    t->start(NotificationSink::ShowMs);
}

void Notifier::stopTimer(int key) {
    if (QTimer *t = m_expiry.take(key)) {
        t->stop();
        t->deleteLater();
    }
}

void Notifier::close(int key) {
    stopTimer(key);
    m_sink->close(key);
}

// Its time is over, or it was dismissed or went with its daemon: what it told of stays told.
void Notifier::forget(int key) {
    stopTimer(key);
    if (key == m_needs.key)
        m_needs = {};
    if (key == m_done.key)
        m_done = {};
    if (key == m_machines.key)
        m_machines = {};
    if (key == m_testKey)
        m_testKey = 0;
    m_cards.removeIf([key](auto it) { return it.value() == key; });
}

void Notifier::setMode(const QString &mode) {
    if (!Modes.contains(mode) || mode == m_mode)
        return;
    m_mode = mode;
    QSettings().setValue("notifications/mode", mode);
    if (!showsNotes()) { // (what's on screen goes with it)
        closeShown(m_needs);
        closeShown(m_machines);
        closeShown(m_done);
    }
    if (mode == "off") {
        for (int key : std::as_const(m_cards))
            close(key);
        m_cards.clear();
    }
    emit settingsChanged();
}

void Notifier::setNeedsYou(bool on) {
    if (on == m_needsYou)
        return;
    m_needsYou = on;
    QSettings().setValue("notifications/needsYou", on);
    if (!on) {
        closeShown(m_needs);
        closeShown(m_machines);
    }
    emit settingsChanged();
}

void Notifier::setFinished(bool on) {
    if (on == m_finished)
        return;
    m_finished = on;
    QSettings().setValue("notifications/finished", on);
    if (!on)
        closeShown(m_done);
    emit settingsChanged();
}

void Notifier::setApprovals(bool on) {
    if (on == m_approvals)
        return;
    m_approvals = on;
    QSettings().setValue("notifications/approvals", on);
    if (!on) {
        for (int key : std::as_const(m_cards))
            close(key);
        m_cards.clear();
    }
    emit settingsChanged();
}

bool Notifier::available() const { return m_sink->available(); }

void Notifier::setWindow(QWindow *window) {
    m_window = window;
    if (!window)
        return;
    connect(window, &QWindow::activeChanged, this, &Notifier::seen);
    // a page (the Dashboard) closing shows the chat behind it (Main.qml's view)
    const QMetaObject *mo = window->metaObject();
    const int at = mo->indexOfProperty("view");
    const int slot = metaObject()->indexOfSlot("seen()");
    if (at >= 0 && slot >= 0 && mo->property(at).hasNotifySignal())
        connect(window, mo->property(at).notifySignal(), this, metaObject()->method(slot));
}

// The chat shown in the window, while the window is in front (not a page in its place, such
// as the Dashboard: Main.qml's view other than "chat"; a window without one shows the chat).
bool Notifier::looking(const QString &threadId) const {
    if (threadId.isEmpty() || !m_window || !m_window->isActive() || m_backend->threadId() != threadId)
        return false;
    const QString view = m_window->property("view").toString();
    return view.isEmpty() || view == QLatin1String("chat");
}

QString Notifier::chatTitle(const QString &threadId) const {
    const QVariantMap t = m_backend->threadById(threadId);
    const QString title = t.value("title").toString();
    return title.isEmpty() ? t.value("role").toString() : title;
}

QString Notifier::projectName(const QString &projectId) const {
    for (const QVariant &p : m_backend->projects())
        if (p.toMap().value("id") == projectId)
            return p.toMap().value("name").toString();
    return {};
}

Note Notifier::describe(const QVariantMap &item, const QString &chat, const QString &project) {
    const QString kind = item.value("kind").toString();
    // (an approval's, a notice's and a sign-in's body is JSON with its action; a question's is its text)
    const QVariantMap req = kind == "question" ? QVariantMap()
                                               : QJsonDocument::fromJson(item.value("body").toString().toUtf8()).object().toVariantMap();
    const QString action = req.value("action").toString();
    auto s = [&req](const char *key) { return req.value(key).toString(); };
    const QString who = chat.isEmpty() ? tr("An agent") : chat;
    Note n;
    QString detail;
    if (kind == "question") {
        n.summary = tr("%1 asks").arg(who);
        detail = item.value("body").toString();
    } else if (kind == "mcp_auth") {
        n.summary = tr("%1 needs you to sign in again").arg(s("server_name"));
        detail = s("reason");
    } else if (kind == "resource") { // a machine's notice: its own words (Docker for agents can't run there…)
        n.summary = !s("title").isEmpty()      ? s("title")
                    : s("kind") == "android" ? tr("Android devices need you")
                    : s("kind") == "browser" ? tr("The browser for agents needs you")
                                             : tr("Docker for agents needs you");
        detail = s("text");
    } else if (action == "automation_failed") {
        n.summary = tr("Automation couldn't start: %1").arg(s("name"));
        detail = s("error");
    } else if (action == "automations_paused") {
        n.summary = tr("Automations paused after a restore");
        detail = s("error").isEmpty() ? s("reason") : s("error"); // (the server's words are in "error")
    } else if (action == "push_branch") {
        n.summary = tr("%1 wants to push").arg(who);
        detail = tr("Push %1 of %2%3").arg(s("chat_branch"), s("repo"), s("branch").isEmpty() ? QString() : tr(" as %1").arg(s("branch")));
    } else if (action == "open_pull_request") {
        n.summary = tr("%1 wants to open a pull request").arg(who);
        detail = tr("“%1” from %2 in %3").arg(s("title"), s("chat_branch"), s("repo"));
    } else if (action == "tool") {
        n.summary = (s("kind") == "execute" ? tr("%1 wants to run a command") : s("kind") == "edit" ? tr("%1 wants to edit a file") : tr("%1 wants to use a tool")).arg(who);
        detail = s("detail").isEmpty() ? s("title") : s("detail");
    } else if (action == "mcp_call") {
        n.summary = tr("%1 wants to use %2").arg(who, s("server_name"));
        detail = s("title").isEmpty() ? s("tool") : s("title");
        if (req.value("destructive").toBool()) // (a string in the inbox's body: "1" or "")
            n.urgency = 2;
    } else if (action == "skill_save") {
        n.summary = tr("%1 wants to save a skill").arg(who);
        detail = s("name");
    } else if (action == "skill_import") {
        n.summary = tr("%1 wants to install a skill").arg(who);
        detail = s("name");
    } else if (action == "skill_delete") {
        n.summary = tr("%1 wants to delete a skill").arg(who);
        detail = s("name");
    } else if (action == "automation_save") {
        n.summary = (s("op") == "edit" ? tr("%1 wants to change an automation") : tr("%1 wants to save an automation")).arg(who);
        detail = s("name");
    } else if (action == "bootstrap_save") {
        n.summary = tr("%1 wants to change the bootstrap script").arg(who);
        detail = s("reason");
    } else if (kind == "approval") {
        n.summary = tr("%1 needs your approval").arg(who);
    } else {
        n.summary = tr("%1 needs you").arg(who);
    }
    detail = detail.simplified();
    if (detail.size() > 280)
        detail = detail.left(279) + QChar(0x2026);
    // the project first, unless the chat is named after it (the project's main chat)
    const bool named = !project.isEmpty() && project != chat;
    n.body = !named ? detail : detail.isEmpty() ? project : project + QStringLiteral(" · ") + detail;
    return n;
}

Note Notifier::approvalNote(const QVariantMap &card) {
    Note n;
    n.summary = tr("Approve a change from %1?").arg(card.value("device_name").toString());
    n.body = tr("Open Switchboard to review it before it expires.");
    return n;
}

// Another Owner device's cards: each new one is told once, while the window isn't in front (the
// modal is on screen there), and leaves the screen when it's answered, cancelled or expired.
// Off silences it; "Sound only" still shows it — the toggle is its own.
void Notifier::approvalsChanged() {
    QHash<QString, QVariantMap> cards;
    for (const QVariant &v : m_backend->approvalRequests()) {
        const QVariantMap c = v.toMap();
        cards.insert(c.value("id").toString(), c);
    }
    for (auto it = m_cards.begin(); it != m_cards.end();) {
        if (!cards.contains(it.key())) {
            close(it.value());
            it = m_cards.erase(it);
        } else {
            ++it;
        }
    }
    m_cardsTold.removeIf([&cards](const QString &id) { return !cards.contains(id); });
    if (m_mode == "off" || !m_approvals) {
        for (auto it = cards.cbegin(); it != cards.cend(); ++it)
            m_cardsTold.insert(it.key()); // (silenced now: not told late when notices come back on)
        return;
    }
    const bool front = m_window && m_window->isActive();
    bool told = false;
    for (auto it = cards.cbegin(); it != cards.cend(); ++it) {
        if (m_cardsTold.contains(it.key()))
            continue;
        m_cardsTold.insert(it.key());
        told = true;
        if (front || !m_sink->available())
            continue;
        const int key = m_nextKey++;
        m_cards.insert(it.key(), key);
        show(key, approvalNote(it.value()));
    }
    if (told)
        chime();
}

Note Notifier::needsNote(const QString &id) const {
    QVariantMap item = m_items.value(id);
    if (item.value("kind").toString() == QLatin1String("question"))
        item.insert("body", m_backend->artifactNames(item.value("body").toString()));
    const QString tid = item.value("thread_id").toString();
    return describe(item, tid.isEmpty() ? QString() : chatTitle(tid), projectName(item.value("project_id").toString()));
}

Note Notifier::doneNote(const QString &threadId) const {
    const QString chat = chatTitle(threadId);
    const QString project = projectName(m_backend->threadById(threadId).value("project_id").toString());
    QString text = m_lastText.value(threadId);
    if (text.isEmpty())
        text = tr("Waiting for you");
    Note n;
    if (m_failed.contains(threadId)) {
        text = m_failed.value(threadId);
        n.summary = tr("%1 failed").arg(chat.isEmpty() ? tr("A chat") : chat);
    } else {
        n.summary = tr("%1 finished").arg(chat.isEmpty() ? tr("A chat") : chat);
    }
    n.body = project.isEmpty() || project == chat ? text : project + QStringLiteral(" · ") + text;
    return n;
}

// Each inbox load: new items wait for the flush (once each, ever), resolved ones leave what's
// shown. The first load after the start is taken as it is: what already waited isn't news.
void Notifier::inboxChanged() {
    QHash<QString, QVariantMap> items;
    QStringList order;
    for (const QVariant &v : m_backend->inbox()) {
        const QVariantMap m = v.toMap();
        const QString id = m.value("id").toString();
        if (id.isEmpty() || items.contains(id))
            continue;
        items.insert(id, m);
        order << id;
    }
    m_items = items;
    if (!m_baseline) {
        m_baseline = true;
        for (const QString &id : std::as_const(order)) {
            m_known.insert(id);
            m_knownOrder << id;
        }
        return;
    }
    if (m_needs.ids.removeIf([&items](const QString &id) { return !items.contains(id); }) > 0)
        showNeeds(); // (closed when none is left)
    if (m_machines.ids.removeIf([&items](const QString &id) { return !items.contains(id); }) > 0)
        showMachines();
    for (const QString &id : std::as_const(order)) {
        if (m_known.contains(id))
            continue;
        m_known.insert(id);
        m_knownOrder << id;
        if (!looking(items.value(id).value("thread_id").toString()))
            m_newNeeds << id;
    }
    if (m_known.size() > KnownMax) { // the oldest that left the inbox go (m_known's comment)
        int over = m_known.size() - KnownMax;
        QStringList keep;
        keep.reserve(m_knownOrder.size());
        for (const QString &id : std::as_const(m_knownOrder)) {
            if (over > 0 && !items.contains(id)) {
                m_known.remove(id);
                --over;
            } else {
                keep << id;
            }
        }
        m_knownOrder = keep;
    }
    if (!m_newNeeds.isEmpty() && !m_flush.isActive())
        m_flush.start();
}

// The stream's events: a top-level chat's turn ending ("Agent finished"), and what it said last.
void Notifier::streamEvent(const QVariantMap &ev) {
    const QString type = ev.value("type").toString(), tid = ev.value("thread_id").toString();
    const QVariantMap p = ev.value("payload").toMap();
    if (type == "thread_deleted") { // nothing more is told of it, and a click can't open it
        const QString gone = p.value("id").toString();
        m_lastText.remove(gone);
        m_modelWaiting.remove(gone);
        m_failed.remove(gone);
        m_newDone.removeAll(gone);
        if (m_done.ids.removeAll(gone) > 0)
            showDone();
        return;
    }
    if (tid.isEmpty())
        return;
    if (type == "assistant_text") {
        const QVariantMap t = m_backend->threadById(tid);
        const QString line = p.value("text").toString().simplified();
        if (!t.isEmpty() && t.value("parent_id").toString().isEmpty() && !line.isEmpty())
            m_lastText.insert(tid, line.size() > 240 ? line.left(239) + QChar(0x2026) : line);
        return;
    }
    if (type == "run_started") { // working again (a queued message): not finished after all
        m_newDone.removeAll(tid);
        m_modelWaiting.remove(tid);
        m_failed.remove(tid);
        return;
    }
    if (type == "error" && p.value("kind") == "model_unreachable") { // its turn failed on the model: it waits for it, not finished (CHAT-018)
        m_modelWaiting.insert(tid);
        m_newDone.removeAll(tid);
        return;
    }
    if (type == "error" && p.value("kind").toString().startsWith("plan_")) // the ChatGPT plan stopped it, until the user does something
        m_failed.insert(tid, p.value("kind") == "plan_limit" ? tr("Your ChatGPT plan reached a usage limit") : p.value("message").toString().simplified().left(240));
    if (type == "run_finished" && m_modelWaiting.contains(tid))
        return; // (the failed turn's end comes after its error)
    if (type != "run_finished" || p.value("compact").toBool())
        return; // (a compaction the user asked for isn't a turn)
    const qint64 id = ev.value("id").toLongLong();
    if (id > 0) {
        if (id <= m_lastFinish)
            return; // (told already: a replay)
        m_lastFinish = id;
    }
    // A turn that ended long ago is old news: the stream's replay after a sleep (the chats say it)
    if (const qint64 ts = ev.value("ts").toLongLong(); ts > 0 && now() - ts > 10 * 60 * 1000)
        return;
    const QVariantMap t = m_backend->threadById(tid);
    if (t.isEmpty() || !t.value("parent_id").toString().isEmpty() || looking(tid))
        return; // only chats the user started (a coordinator hears from its agents itself)
    m_newDone.removeAll(tid);
    m_newDone << tid;
    if (!m_flush.isActive())
        m_flush.start();
}

// A chat's wait for its model was given up (6 hours, or woken too often for nothing) and it is
// still in error: it failed after all, told once, as a turn's end is.
void Notifier::modelWaitEnded(const QString &tid) {
    m_modelWaiting.remove(tid);
    const QVariantMap t = m_backend->threadById(tid);
    if (t.isEmpty() || !t.value("parent_id").toString().isEmpty() || t.value("archived").toBool() || looking(tid))
        return;
    m_failed.insert(tid, tr("Its model couldn't be reached"));
    m_newDone.removeAll(tid);
    m_newDone << tid;
    if (!m_flush.isActive())
        m_flush.start();
}

// A finished chat is still news at the flush: it asks nothing (Needs you tells that) and none
// of its agents is still working (it hears from them and goes on).
bool Notifier::stillDone(const QString &threadId) const {
    if (looking(threadId))
        return false;
    if (Backend::waitsForModel(m_backend->threadById(threadId)))
        return false; // (it waits for its model and carries on by itself)
    for (const QVariantMap &item : m_items)
        if (item.value("thread_id") == threadId)
            return false;
    for (const QVariant &v : m_backend->rawThreads()) {
        const QVariantMap t = v.toMap();
        const QString st = t.value("status").toString();
        // (an agent waiting for its model carries on by itself: at work, as the server counts it)
        if (t.value("parent_id") == threadId && !t.value("archived").toBool() && (st == "running" || st == "starting" || Backend::waitsForModel(t)))
            return false;
    }
    return true;
}

// (Ui.machineNotice: a machine's own, but a refused token rotation, which is the Owner's to settle)
static bool machineNotice(const QVariantMap &item) {
    return item.value("kind") == "resource"
           && QJsonDocument::fromJson(item.value("body").toString().toUtf8()).object().value("cause").toString() != "token";
}

void Notifier::flush() {
    QStringList needs, done;
    for (const QString &id : std::as_const(m_newNeeds))
        if (m_items.contains(id) && !looking(m_items.value(id).value("thread_id").toString()))
            needs << id; // (still waiting, and not shown in front of the user meanwhile)
    QStringList held;
    for (const QString &tid : std::as_const(m_newDone)) {
        // (its turn ended in an error and its record is being read: it may wait for its model, as
        // one that failed again right after a wake does, with no line to say so. Next time.)
        if (m_backend->modelWaitPending(tid))
            held << tid;
        else if (stillDone(tid))
            done << tid;
    }
    m_newNeeds.clear();
    m_newDone = held;
    if (!held.isEmpty())
        m_flush.start();
    if (m_mode == "off")
        return;
    if (!m_needsYou)
        needs.clear();
    if (!m_finished)
        done.clear();
    if (needs.isEmpty() && done.isEmpty())
        return;
    if (showsNotes() && m_sink->available()) {
        // a burst is one notification; one still on screen takes the new ones in
        QStringList asks, machines;
        for (const QString &id : std::as_const(needs))
            (machineNotice(m_items.value(id)) ? machines : asks) << id;
        const auto take = [this](Shown &s, const QStringList &ids) {
            for (const QString &id : ids)
                if (!s.ids.contains(id))
                    s.ids << id;
            if (!s.key)
                s.key = m_nextKey++;
            stopTimer(s.key);
        };
        if (!asks.isEmpty()) {
            take(m_needs, asks);
            showNeeds();
        }
        if (!machines.isEmpty()) {
            take(m_machines, machines);
            showMachines();
        }
        if (!done.isEmpty()) {
            for (const QString &tid : std::as_const(done)) {
                m_done.ids.removeAll(tid);
                m_done.ids << tid;
            }
            if (!m_done.key)
                m_done.key = m_nextKey++;
            stopTimer(m_done.key);
            showDone();
        }
    }
    chime();
}

void Notifier::showNeeds() {
    if (!m_needs.key)
        return;
    if (m_needs.ids.isEmpty())
        return closeShown(m_needs);
    Note n;
    if (m_needs.ids.size() == 1) {
        n = needsNote(m_needs.ids.first());
    } else {
        n.summary = tr("%1 things need you").arg(m_needs.ids.size());
        QStringList lines;
        for (int i = 0; i < m_needs.ids.size(); ++i) {
            const Note one = needsNote(m_needs.ids.at(i));
            n.urgency = std::max(n.urgency, one.urgency);
            if (i < 3)
                lines << one.summary;
        }
        if (m_needs.ids.size() > 3)
            lines << tr("and %1 more").arg(m_needs.ids.size() - 3);
        n.body = lines.join('\n');
    }
    show(m_needs.key, n);
}

void Notifier::showMachines() {
    if (!m_machines.key)
        return;
    if (m_machines.ids.isEmpty())
        return closeShown(m_machines);
    Note n = needsNote(m_machines.ids.last());
    if (m_machines.ids.size() > 1) {
        QStringList lines;
        for (const QString &id : std::as_const(m_machines.ids))
            lines << needsNote(id).summary;
        n.summary = tr("%1 notices from your machines").arg(lines.size());
        n.body = lines.mid(0, 3).join('\n');
        if (lines.size() > 3)
            n.body += '\n' + tr("and %1 more").arg(lines.size() - 3);
    }
    show(m_machines.key, n);
}

void Notifier::showDone() {
    if (!m_done.key)
        return;
    if (m_done.ids.isEmpty())
        return closeShown(m_done);
    Note n;
    if (m_done.ids.size() == 1) {
        n = doneNote(m_done.ids.first());
    } else {
        n.summary = tr("%1 chats finished").arg(m_done.ids.size());
        QStringList lines;
        for (int i = 0; i < m_done.ids.size() && i < 3; ++i) {
            const QString chat = chatTitle(m_done.ids.at(i));
            lines << (chat.isEmpty() ? tr("A chat") : chat);
        }
        if (m_done.ids.size() > 3)
            lines << tr("and %1 more").arg(m_done.ids.size() - 3);
        n.body = lines.join('\n');
    }
    show(m_done.key, n);
}

void Notifier::closeShown(Shown &s) {
    if (s.key)
        close(s.key);
    s = {};
}

// The window came to the front, or another chat opened in it: what was told of that chat has
// reached the user.
void Notifier::seen() {
    const QString tid = m_backend->threadId();
    if (!looking(tid))
        return;
    m_newNeeds.removeIf([&](const QString &id) { return m_items.value(id).value("thread_id") == tid; });
    m_newDone.removeAll(tid);
    if (m_needs.ids.removeIf([&](const QString &id) { return m_items.value(id).value("thread_id") == tid; }) > 0)
        showNeeds();
    if (m_done.ids.removeAll(tid) > 0)
        showDone();
}

void Notifier::chime() {
    if (m_mode == "silent")
        return;
    const qint64 t = now();
    if (m_lastChime >= 0 && t - m_lastChime < 2000)
        return; // (one chime for things told close together: never over itself)
    m_lastChime = t;
    m_chime->play();
}

void Notifier::test() {
    if (m_mode == "off")
        return;
    if (showsNotes() && m_sink->available()) {
        if (!m_testKey)
            m_testKey = m_nextKey++;
        stopTimer(m_testKey);
        show(m_testKey, Note{tr("Notifications work"), tr("This is how agents reach you when they need you.")});
    }
    m_lastChime = -1; // (a test always sounds)
    chime();
}

// Brings the window forward. On Wayland the compositor decides: the token the notification
// service sent with the click (ActivationToken) lets it give the window focus; Qt's
// requestActivate() takes it from XDG_ACTIVATION_TOKEN (and clears it). Without one, the
// window asks for attention (Hyprland marks it urgent; the Omarchy shell then focuses it).
// On X11 the token isn't used: the window manager decides on the request alone.
// Only ever called for a click on one of the app's own notifications: nothing else takes focus.
void Notifier::raise(const QString &token) {
    if (!m_window)
        return;
    const bool hand = !token.isEmpty() && QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
    if (hand)
        qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
    // Out of minimized only: show() and showNormal() would also take a maximized or
    // full-screen window back to its plain size.
    const Qt::WindowStates states = m_window->windowStates();
    if (states & Qt::WindowMinimized)
        m_window->setWindowStates(states & ~Qt::WindowMinimized);
    if (!m_window->isVisible())
        m_window->setVisible(true);
    m_window->raise();
    m_window->requestActivate();
    // (Qt took it, if it asked the compositor at all: a token left in the environment would go
    // to every program the app starts after this, ssh and swbctl, and to the next click)
    if (hand)
        qunsetenv("XDG_ACTIVATION_TOKEN");
}

void Notifier::clicked(int key, const QString &token) {
    if (!key)
        return;
    if (key == m_needs.key) {
        const QStringList ids = m_needs.ids;
        closeShown(m_needs);
        raise(token);
        if (ids.size() == 1 && m_items.contains(ids.first()))
            emit openItem(m_items.value(ids.first()));
        else
            emit openInbox();
    } else if (key == m_machines.key) { // (several: the latest one's machine)
        const QVariantMap item = m_items.value(m_machines.ids.isEmpty() ? QString() : m_machines.ids.last());
        closeShown(m_machines);
        raise(token);
        if (!item.isEmpty())
            emit openItem(item);
    } else if (key == m_done.key) {
        QString tid, project; // (several: the latest, that's still there)
        for (auto it = m_done.ids.crbegin(); it != m_done.ids.crend() && tid.isEmpty(); ++it) {
            const QVariantMap t = m_backend->threadById(*it);
            if (!t.isEmpty()) {
                tid = *it;
                project = t.value("project_id").toString();
            }
        }
        closeShown(m_done);
        raise(token);
        if (!tid.isEmpty()) // (a chat deleted meanwhile: the window comes forward as it is)
            emit openChat(project, tid);
    } else if (const QString card = m_cards.key(key); !card.isEmpty()) {
        m_cards.remove(card);
        close(key);
        raise(token);
        emit openApproval(card);
    } else if (key == m_testKey) {
        close(key);
        m_testKey = 0;
        raise(token);
    }
}
