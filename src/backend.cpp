#include "backend.h"
#include "downloads.h"
#include "hexcolors.h"
#include "mentions.h"
#include "posterimage.h"
#include "previewsandbox.h"
#include "semver.h"
#include "videoreview.h"
#include <QJsonArray>
#include <QJsonObject>
#include "swbctl.h"
#include "loopbackauth.h"
#include "meshroute.h"
#include "serveraddress.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QMimeDatabase>
#include <QCoreApplication>
#include <QDateTime>
#include <QProcess>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QHostInfo>
#include <QJSEngine>
#include <QQmlEngine>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QHttp1Configuration>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QSettings>
#include <QSet>
#include <QStandardPaths>
#include <QUrlQuery>
#include <QVideoFrame>
#include <QVideoSink>
#include <QBuffer>
#include <QCryptographicHash>
#include <QPointer>
#include <QThreadPool>
#include <QLocale>
#include <QTimeZone>
#include <algorithm>
#include <utility>
#include <limits>
#include <memory>

Backend::Backend(const QString &baseUrl, QObject *parent)
    : QObject(parent), m_downloads(new Downloads(this)), m_base(baseUrl) {
    // the server's address: fine as it is, or (plain http to a name) checked in refresh()
    // before anything is sent there
    m_baseChecked = ServerAddress::check(QUrl(baseUrl)) == ServerAddress::Plain::Fine && !MeshRoute::needsMesh(QUrl(baseUrl));
    m_net.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy); // requests go to the server only
    m_net.setProxy(QNetworkProxy::NoProxy); // straight to the server: plain http never via a proxy
    // plain http to a mesh address: while connected, the route is checked every second, so a
    // mesh that goes down mid-connection drops the open connections instead of letting the
    // kernel reroute them in the clear
    m_meshTimer.setInterval(1000);
    // the open chat's own artifacts follow the chat, and what the chats' records say it is
    connect(this, &Backend::threadSelected, this, [this] { loadChatArtifacts(); });
    connect(this, &Backend::threadsChanged, this, [this] { loadChatArtifacts(); });
    connect(&m_meshTimer, &QTimer::timeout, this, [this] {
        QHostAddress ip;
        if (!MeshRoute::needsMesh(QUrl(dialBase()), &ip))
            return;
        if (!m_connected && m_net.findChildren<QNetworkReply *>().isEmpty())
            return; // (nothing open)
        if (const QString why = MeshRoute::viaMesh(ip, true); !why.isEmpty()) { // (not cached)
            m_baseChecked = false;
            if (m_connected)
                setConnected(false); // (which drops them)
            else
                dropServerConnections();
            setError(tr("Not sending anything to %1 over plain http: %2. Is the mesh up on this computer?").arg(QUrl(m_base).host(), why));
            m_reconnect.start();
        }
    });
    if (plainMeshBase())
        m_meshTimer.start();
    pruneCache();
    m_reconnect.setSingleShot(true);
    m_reconnect.setInterval(1500);
    setDeviceRecord(DeviceToken::load(tokenKey())); // this app's token for this server, if it claimed or paired
    m_confirmTimer.setSingleShot(true);
    connect(&m_confirmTimer, &QTimer::timeout, this, [this] { sendConfirmed(m_confirm.cardId); });
    // (the event is only a wake-up: a lagged buffer or a reconnect drops it, and an older server
    //  sends none — switchboard-core: docs/site/reference/client-contract.md, "Confirming a change")
    m_approvalPoll.setInterval(30000);
    connect(&m_approvalPoll, &QTimer::timeout, this, &Backend::refreshApprovals);
    m_approvalPoll.start();
    m_whoamiSoon.setSingleShot(true);
    m_whoamiSoon.setInterval(250);
    connect(&m_whoamiSoon, &QTimer::timeout, this, &Backend::whoamiAgain);
    m_whoamiPoll.setSingleShot(true);
    m_whoamiPoll.setInterval(30000);
    connect(&m_whoamiPoll, &QTimer::timeout, this, &Backend::askWhoamiAgain);
    if (auto *gui = qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        connect(gui, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState st) {
            if (st == Qt::ApplicationActive) {
                askWhoamiAgain(); // (updated meanwhile?)
                if (m_device.valid() && !securityMode().isEmpty())
                    whoamiSoon(); // (re-scoped meanwhile? /whoami names this device's scope now)
            }
        });
    connect(&m_reconnect, &QTimer::timeout, this, [this] {
        if (blocked() || m_streamHeld || !m_securityGate.isEmpty()) { // (nothing else would be served: /whoami says when it changes)
            whoamiAgain();
            return;
        }
        if (!m_connected)
            refresh();
        else if (!m_stream && !m_streamStarting)
            startStream(); // resumes from the last event seen
    });
    m_chatUsageTimer.setSingleShot(true);
    connect(&m_chatUsageTimer, &QTimer::timeout, this, &Backend::loadChatUsage);
    // Bursts of status events rebuild the sidebar once.
    m_treeTimer.setSingleShot(true);
    m_treeTimer.setInterval(0);
    connect(&m_treeTimer, &QTimer::timeout, this, &Backend::rebuildTree);
    // Build output arrives line by line; publish it a few times a second.
    m_buildLogTimer.setSingleShot(true);
    m_buildLogTimer.setInterval(150);
    connect(&m_buildLogTimer, &QTimer::timeout, this, &Backend::buildLogChanged);
    // A watcher's look sends pr_status (to two chats) and then pulls: one reload for them all.
    m_pullsTimer.setSingleShot(true);
    m_pullsTimer.setInterval(150);
    connect(&m_pullsTimer, &QTimer::timeout, this, [this] { loadPulls(); });
    // One reload for a burst of work events.
    m_workTimer.setSingleShot(true);
    connect(&m_workTimer, &QTimer::timeout, this, &Backend::loadWork);
    m_workAllTimer.setSingleShot(true);
    connect(&m_workAllTimer, &QTimer::timeout, this, &Backend::readWorkAll);
    connect(this, &Backend::serverChanged, this, [this] { workAllMoved(); }); // (updated, or its first answer)
    connect(this, &Backend::connectedChanged, this, [this] { workAllMoved(); });
    for (auto changed : {&Backend::projectsChanged, &Backend::approvalsChanged})
        connect(this, changed, this, [this] { workAllSupported() ? workAllMoved() : readWorkAllSoon(); });
    for (auto changed : {&Backend::threadsChanged, &Backend::inboxChanged, &Backend::automationsChanged, &Backend::feedChanged, &Backend::helpersChanged})
        connect(this, changed, this, [this] { if (!workAllSupported()) readWorkAllSoon(); }); // (an older server's rows)
    // A timer's events can come in twos (fired, then ended): one reload for them.
    m_timersTimer.setSingleShot(true);
    m_timersTimer.setInterval(150);
    connect(&m_timersTimer, &QTimer::timeout, this, &Backend::loadTimers);
    // another chat opened (or none): its own timers
    connect(this, &Backend::threadSelected, this, [this] {
        m_timersTimer.stop();
        if (!m_timers.isEmpty()) {
            m_timers.clear();
            emit timersChanged();
        }
        loadTimers();
        // its resources, fresh (a coordinator: its agents' too); the store is live from here
        loadChatResources(m_threadId, m_threads.value(m_threadId).toMap().value("kind") == "orchestrator");
    });
    // A coordinator's spawns go pending, start or drop in bursts: one reload for them all.
    m_pendingTimer.setSingleShot(true);
    m_pendingTimer.setInterval(150);
    connect(&m_pendingTimer, &QTimer::timeout, this, [this] { loadPendingSpawns(); });
    // Chats that went to status error: whether they wait for their model, read once for a burst.
    m_modelWaitTimer.setSingleShot(true);
    m_modelWaitTimer.setInterval(300);
    connect(&m_modelWaitTimer, &QTimer::timeout, this, [this] { askModelWaits(); });
    // Inbox items mark agents as "needs you" in the sidebar.
    connect(this, &Backend::inboxChanged, this, &Backend::scheduleTree);
    QSettings().remove("sidebar/collapsed"); // (what sidebar/open replaced)
    for (const QString &id : QSettings().value("sidebar/open").toStringList())
        m_expanded.insert(id);
    m_showDetails = QSettings().value("chat/showDetails", false).toBool();
    m_chat.setTidy(!m_showDetails);
    m_opChat.setTidy(!m_showDetails);
    // Operator's stream: open while the server has Operator (its badge stays current); again
    // 1.5 s after it drops, from the last event seen
    m_opReconnect.setSingleShot(true);
    m_opReconnect.setInterval(1500);
    connect(&m_opReconnect, &QTimer::timeout, this, &Backend::syncOperator);
    connect(this, &Backend::serverChanged, this, &Backend::syncOperator);
    connect(this, &Backend::connectedChanged, this, &Backend::syncOperator);
    m_helperTimer.setSingleShot(true);
    m_helperTimer.setInterval(200);
    connect(&m_helperTimer, &QTimer::timeout, this, [this] { ++m_helperRev; emit helpersChanged(); });
    connect(this, &Backend::threadsChanged, this, &Backend::helpersTouched); // statuses
    // backups' state, for the sidebar's warning (events and Settings → Backups refresh it too)
    m_backupTimer.setInterval(10 * 60 * 1000);
    connect(&m_backupTimer, &QTimer::timeout, this, &Backend::loadBackup);
    m_backupTimer.start();
}

void Backend::setShowDetails(bool on) {
    if (on == m_showDetails)
        return;
    m_showDetails = on;
    QSettings().setValue("chat/showDetails", on);
    m_chat.setTidy(!on);
    m_opChat.setTidy(!on);
    if (!m_opConvId.isEmpty()) // (Operator's transcript too, as the view shows it)
        openOperatorConversation(m_opConvId);
    emit showDetailsChanged();
    m_history.clear(); // (copies are as the view sees them: the tidy view's are lean)
    m_historyOrder.clear();
    m_olderLoading = false;
    emit historyPageChanged();
    if (!m_threadId.isEmpty()) { // replay the open chat in the other view
        setHistoryLoading(true);
        m_historyBuffer.clear();
        loadThreadHistory(m_threadId, ++m_historyGeneration);
    }
}

QVariantMap Backend::helper(const QString &threadId) const {
    const QVariantMap t = m_threads.value(threadId).toMap();
    const QVariantList todos = m_todosOf.value(threadId);
    int done = 0;
    QString current;
    for (const auto &v : todos) {
        const QVariantMap i = v.toMap();
        const QString st = i.value("status").toString();
        if (st == "completed" || st == "cancelled")
            ++done;
        else if (st == "in_progress" && current.isEmpty())
            current = i.value("content").toString();
    }
    int attention = 0;
    for (const auto &i : m_inbox)
        if (i.toMap().value("thread_id") == threadId)
            ++attention;
    const QString state = stateOf(t, attention);
    const bool working = state == "working";
    return {{"state", state}, {"title", t.value("title")}, {"done", done}, {"total", todos.size()},
            {"current", current}, {"stage", working ? m_stageOf.value(threadId).first : QString()},
            {"subject", working ? m_stageOf.value(threadId).second : QString()},
            {"resources", t.value("resources")}}; // what runs beside it (its kinds not stopped)
}

QVariant Backend::pref(const QString &key, const QVariant &fallback) const {
    return QSettings().value("ui/" + key, fallback);
}

void Backend::setPref(const QString &key, const QVariant &value) {
    QSettings().setValue("ui/" + key, value);
}

QVariantList Backend::teamPlan() const {
    QVariantList out;
    for (const auto &[id, card] : m_chat.currentHelpers()) {
        const QVariantMap t = m_threads.value(id).toMap();
        int attention = 0;
        for (const auto &i : m_inbox)
            if (i.toMap().value("thread_id") == id)
                ++attention;
        const QString st = stateOf(t, attention);
        const QString status = card == "reported" || card == "done" ? "completed"
                             : st == "error" || st == "stopped"     ? "cancelled"
                             : st == "idle"                         ? "pending" // waiting, not reported back
                                                                    : "in_progress";
        const QString title = t.value("title").toString();
        out.append(QVariantMap{{"id", id}, {"content", title.isEmpty() ? t.value("role").toString() : title}, {"status", status}});
    }
    return out;
}

QVariantList Backend::rawThreads() const {
    QVariantList out;
    out.reserve(m_threads.size());
    for (const auto &v : std::as_const(m_threads))
        out << v;
    return out;
}

// The open chat's helpers' todo lists (later changes arrive as events).
void Backend::loadHelperTodos(const QString &parentId) {
    for (const auto &v : std::as_const(m_threads)) {
        const QVariantMap t = v.toMap();
        const QString id = t.value("id").toString();
        if (t.value("parent_id") != parentId || t.value("archived").toBool() || m_todosOf.contains(id))
            continue; // (an archived helper's card shows done; its list isn't needed)
        call("GET", "/threads/" + id, {}, [this, id](const QString &err, const QVariant &data) {
            if (!err.isEmpty() || m_todosOf.contains(id))
                return;
            m_todosOf.insert(id, data.toMap().value("todos").toList());
            helpersTouched();
        });
    }
}

// The Dashboard's rows: the active chats' todo lists, fanned out like loadHelperTodos' but
// bounded to what the page shows (working, needs you, queued) instead of one chat's helpers.
// A list a todo_update event delivered mid-flight wins over the answer to this fetch.
void Backend::loadDashboardTodos() {
    const int gen = ++m_dashGen;
    QStringList ids;
    for (const auto &v : std::as_const(m_threads)) {
        const QVariantMap t = v.toMap();
        const QString id = t.value("id").toString();
        if (t.value("archived").toBool() || m_todosOf.contains(id))
            continue;
        int attention = 0;
        for (const auto &i : std::as_const(m_inbox))
            if (i.toMap().value("thread_id") == id)
                ++attention;
        const QString st = stateOf(t, attention);
        if (st != "working" && st != "needs" && st != "queued")
            continue; // (idle and done chats show their status, not a step)
        ids << id;
    }
    QStringList fetch;
    for (const QString &id : std::as_const(ids))
        if (!m_dashInFlight.contains(id))
            fetch << id; // (a batch already in flight answers this one too; don't ask twice)
    if (fetch.isEmpty())
        return;
    m_dashPendingOf[gen] = fetch.count();
    for (const QString &id : std::as_const(fetch)) {
        m_dashInFlight.insert(id);
        call("GET", "/threads/" + id, {}, [this, id, gen](const QString &err, const QVariant &data) {
            m_dashInFlight.remove(id);
            if (err.isEmpty() && !m_todosOf.contains(id))
                m_todosOf.insert(id, data.toMap().value("todos").toList());
            // (every batch counts its own replies, superseded or not, so each that finishes
            //  repaints once; a later call supersedes the count, not the answers)
            auto it = m_dashPendingOf.find(gen);
            if (it != m_dashPendingOf.end() && --(*it) == 0) {
                m_dashPendingOf.erase(it);
                helpersTouched(); // (one repaint for the batch, coalesced)
            }
        });
    }
}

QString Backend::chatState(const QString &threadId) const {
    int attention = 0;
    for (const auto &i : std::as_const(m_inbox))
        if (i.toMap().value("thread_id") == threadId)
            ++attention;
    return stateOf(m_threads.value(threadId).toMap(), attention);
}

// A start's step as the server sent it (start_phase, or GET's "start"), with "offset": the
// server's clock minus this one's when it came (its "now"), so the card's times don't depend
// on this computer's clock being right.
static QVariantMap startWithOffset(QVariantMap s) {
    if (const qint64 now = s.value("now").toLongLong(); now > 0)
        s.insert("offset", now - QDateTime::currentMSecsSinceEpoch());
    return s;
}

// A GET's "start" is older than the step a start_phase event already gave (it was asked first).
static bool olderStart(const QVariantMap &incoming, const QVariantMap &cur) {
    return incoming.value("now").toLongLong() > 0 && cur.value("now").toLongLong() > incoming.value("now").toLongLong();
}

static QVariantList sortedProjects(const QVariantList &list) {
    QVariantList out = list;
    std::stable_sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap pa = a.toMap(), pb = b.toMap();
        const int byName = QString::compare(pa.value("name").toString(), pb.value("name").toString(), Qt::CaseInsensitive);
        if (byName != 0)
            return byName < 0;
        return pa.value("id").toString() < pb.value("id").toString(); // stable: equal names keep a defined order
    });
    return out;
}

// The project to open at start: the one with the latest created (ties: the later listed).
static QVariantMap newestProject(const QVariantList &list) {
    int best = -1;
    qint64 bestCreated = std::numeric_limits<qint64>::min();
    for (int i = 0; i < list.size(); ++i) {
        const qint64 created = list.at(i).toMap().value("created").toLongLong();
        if (best < 0 || created >= bestCreated) {
            best = i;
            bestCreated = created;
        }
    }
    return best < 0 ? QVariantMap{} : list.at(best).toMap();
}

void sha256OffThread(QFile *f, QObject *ctx, std::function<void(const QByteArray &)> then) {
    QPointer<QObject> alive(ctx);
    QThreadPool::globalInstance()->start([f, alive, then] {
        QCryptographicHash h(QCryptographicHash::Sha256);
        const QByteArray sum = f->seek(0) && h.addData(f) && f->seek(0) ? h.result().toHex() : QByteArray();
        QMetaObject::invokeMethod(qApp, [f, alive, then, sum] {
            if (!alive) {
                delete f;
                return;
            }
            then(sum);
        }, Qt::QueuedConnection);
    });
}

static QString configDir() {
    return qEnvironmentVariable("XDG_CONFIG_HOME", QDir::homePath() + "/.config") + "/switchboard";
}

// The choice of where the control plane runs: config/server (another machine) or
// config/local (this one). SB_ADDR (development) chooses for itself.
bool Backend::setupDone() {
    return qEnvironmentVariableIsSet("SB_ADDR") || QFile::exists(configDir() + "/server") || QFile::exists(configDir() + "/local");
}

static bool markLocal() {
    QDir().mkpath(configDir());
    QFile f(configDir() + "/local");
    return f.open(QIODevice::WriteOnly);
}

void Backend::runHere(const QJSValue &callback) {
    QJSValue fn = callback;
    auto done = [this, fn](const QString &err, const QString &warning) mutable {
        if (!err.isEmpty() || !warning.isEmpty()) { // (a warning once: running it again goes on)
            if (fn.isCallable() && m_engine)
                fn.call({QJSValue(err), QJSValue(warning)});
            return;
        }
        if (!markLocal()) {
            if (fn.isCallable() && m_engine)
                fn.call({QJSValue(tr("Couldn't save the choice in %1").arg(configDir()))});
            return;
        }
        emit setupDoneChanged();
        refresh();
        if (fn.isCallable() && m_engine)
            fn.call({QJSValue(QString())});
    };
    startLocalThen(done);
}

void Backend::startLocal(const QJSValue &callback) {
    QJSValue fn = callback;
    startLocalThen([this, fn](const QString &err, const QString &) mutable {
        if (fn.isCallable() && m_engine)
            fn.call({QJSValue(err)});
    });
}

QString Backend::serverAddress(const QString &rawUrl) const { return ServerAddress::normalize(rawUrl); }

QString Backend::tokenKey() const { return ServerAddress::normalize(m_base); }

// plain http to ip: "" when it goes out of a mesh interface (or stays on this computer)
static QString meshProblem(const QString &host, const QHostAddress &ip) {
    const QString why = MeshRoute::viaMesh(ip);
    return why.isEmpty() ? QString() : Backend::tr("Not sending anything to %1 over plain http: %2. Is the mesh up on this computer?").arg(host, why);
}

void Backend::checkPlain(const QString &url, std::function<void(const QString &, bool, const QString &)> done) {
    if (m_checkPlainHook)
        return m_checkPlainHook(url, done);
    const QUrl u(url);
    const QString refused = tr("Use https for %1: plain http goes only to this computer or a mesh (WireGuard, Tailscale, NetBird, ZeroTier, Nebula), and that isn't one of its addresses.").arg(u.host());
    switch (ServerAddress::check(u)) {
    case ServerAddress::Plain::Fine: {
        QHostAddress ip;
        if (MeshRoute::needsMesh(u, &ip))
            return done(meshProblem(u.host(), ip), false, url);
        return done({}, false, url);
    }
    case ServerAddress::Plain::Refused:
        return done(refused, false, {});
    case ServerAddress::Plain::Resolve:
        break;
    }
    // a name over http: only when every address it has is on this computer or a mesh, and
    // then to the address checked (never resolved again for this connection)
    QHostInfo::lookupHost(u.host(), this, [refused, done, u, url](const QHostInfo &info) {
        if (info.error() != QHostInfo::NoError)
            return done(tr("Couldn't find %1: %2").arg(u.host(), info.errorString()), true, {});
        if (!ServerAddress::allMesh(info.addresses()))
            return done(refused, true, {});
        QHostAddress ip = info.addresses().constFirst();
        for (const QHostAddress &a : info.addresses())
            if (a.protocol() == QAbstractSocket::IPv4Protocol) {
                ip = a;
                break;
            }
        QUrl d(u);
        d.setHost(MeshRoute::unmapped(ip).toString());
        const QString dial = d.toString(QUrl::RemoveUserInfo);
        done(MeshRoute::unmapped(ip).isLoopback() ? QString() : meshProblem(u.host(), ip), true, dial);
    });
}

// Every request to a server starts here: Qt opens as many connections as the first one to a
// host says (its own 6: as many slow settings loads would hold the chat list back).
QNetworkRequest Backend::plainRequest(const QUrl &url) {
    QNetworkRequest req(url);
    QHttp1Configuration http;
    http.setNumberOfConnectionsPerHost(16);
    req.setHttp1Configuration(http);
    // the level this app speaks: a server that no longer serves it answers 426 (with /health
    // and /whoami still answering, so the app can say which side to update)
    req.setRawHeader("Switchboard-Client-Api", QByteArray::number(clientApi));
    return req;
}

QNetworkRequest Backend::serverRequest(const QUrl &url) const {
    QNetworkRequest req = plainRequest(url);
    // this app's device token (switchboard-core: client-contract.md, "Device auth"): a server
    // without device auth ignores it; one that checks devices pairs the request with it
    if (m_device.valid())
        req.setRawHeader("Authorization", ("Bearer " + m_device.token).toUtf8());
    const QUrl b(m_base);
    if (!m_dial.isEmpty() && m_dial != m_base) // (dialled by the checked address: the name stays in Host)
        req.setRawHeader("Host", (b.host() + (b.port() > 0 ? ":" + QString::number(b.port()) : QString())).toUtf8());
    return req;
}

bool Backend::plainMeshBase() const {
    return MeshRoute::needsMesh(QUrl(m_base)) || ServerAddress::check(QUrl(m_base)) == ServerAddress::Plain::Resolve;
}

Backend::~Backend() { qDeleteAll(std::exchange(m_blobJobs, {})); } // (what came of each is kept: ~BlobParts)

void Backend::dropServerConnections() {
    closeStream();
    closeOperatorStream();
    for (QNetworkReply *r : m_net.findChildren<QNetworkReply *>())
        r->abort();
    m_net.clearConnectionCache();
    emit meshLost();
}

bool Backend::serverOk(QString *err) {
    if (!m_baseChecked) {
        *err = m_error.isEmpty() ? tr("Not connected yet.") : m_error;
        return false;
    }
    QHostAddress ip;
    if (!MeshRoute::needsMesh(QUrl(dialBase()), &ip))
        return true;
    if (const QString why = meshProblem(QUrl(m_base).host(), ip); !why.isEmpty()) {
        // the mesh went down (or a LAN took the route): nothing more goes there until a
        // reconnect has checked the address again, and nothing open goes on
        m_baseChecked = false;
        if (m_connected)
            setConnected(false); // (which drops them)
        else
            dropServerConnections();
        setError(why);
        m_reconnect.start();
        *err = why;
        return false;
    }
    return true;
}

void Backend::requestAt(const QString &baseUrl, const QString &method, const QString &path, const QVariant &body, const QJSValue &callback) {
    QJSValue fn = callback;
    const QString base = serverAddress(baseUrl);
    auto reply = [this, fn](const QString &err, const QVariant &data) mutable {
        if (fn.isCallable() && m_engine)
            fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), m_engine->toScriptValue(data)});
    };
    if (base.isEmpty())
        return reply(tr("Enter the server's address, e.g. https://box.your-tailnet.ts.net or http://10.8.0.1:7777"), {});
    // (this carries storage credentials and the backup key: never in the clear off the mesh)
    checkPlain(base, [this, base, method, path, body, reply](const QString &err, bool, const QString &dial) mutable {
        if (!err.isEmpty())
            return reply(err, {});
        sendAt(base, dial, method, path, body, reply);
    });
}

void Backend::sendAt(const QString &base, const QString &dial, const QString &method, const QString &path, const QVariant &body,
                     std::function<void(const QString &, const QVariant &)> reply, bool withToken) {
    QNetworkRequest req = plainRequest(QUrl(dial + "/api/v1" + path));
    // a server this app claimed or paired with keeps its token (the restore flow's server):
    // for the app's own server the in-memory record is the token source (the main path's —
    // it stands when the token file could not be written), any other server its own token file
    const bool current = base == m_base || base == serverAddress(m_base);
    const DeviceToken::Record rec = !withToken ? DeviceToken::Record() : current ? m_device : DeviceToken::load(serverAddress(base));
    if (rec.valid())
        req.setRawHeader("Authorization", ("Bearer " + rec.token).toUtf8());
    if (dial != base) {
        const QUrl b(base);
        QString h = b.host();
        if (h.contains(':') && !h.startsWith('['))
            h = "[" + h + "]"; // (an IPv6 literal in Host carries its brackets)
        req.setRawHeader("Host", (h + (b.port() > 0 ? ":" + QString::number(b.port()) : QString())).toUtf8());
    }
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setTransferTimeout(120000);
    QByteArray data;
    // (a JS object can arrive still wrapped, e.g. from a function called outside a binding)
    const QVariant plain = body.metaType() == QMetaType::fromType<QJSValue>() ? body.value<QJSValue>().toVariant() : body;
    if (plain.isValid() && !plain.isNull())
        data = QJsonDocument::fromVariant(plain).toJson(QJsonDocument::Compact);
    const QString sentToken = rec.token; // (which token this request carries: a 401's answer to an older one is stale)
    QNetworkReply *r = m_net.sendCustomRequest(req, method.toUtf8(), data);
    connect(r, &QNetworkReply::finished, this, [this, r, reply, current, base, sentToken]() mutable {
        r->deleteLater();
        const QVariant json = QJsonDocument::fromJson(r->readAll()).toVariant();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString err;
        if (status >= 300 || r->error() != QNetworkReply::NoError) {
            err = json.toMap().value("error").toString();
            if (err.isEmpty())
                err = r->errorString();
            if (status == 401) // (the device check's refusal: the main path's hooks, or another server's dead token)
                deviceRefused(err, current, base, sentToken);
        }
        reply(err, json);
    });
}

void Backend::loadShared(const QString &path, std::function<void(const QString &, const QVariant &)> apply, const QString &query) {
    {
        SharedLoad &s = m_loads[path];
        if (s.busy) { // (its answer serves this asker too; again after it only if it may be stale)
            if (s.sentAt != m_changes || !query.isEmpty())
                s.again = true;
            if (!query.isEmpty())
                s.query = query;
            return;
        }
        s.busy = true;
        s.again = false;
        s.sentAt = m_changes;
    }
    call("GET", path + query, {}, [this, path, apply](const QString &err, const QVariant &data) {
        m_loads[path].busy = false;
        const QString next = std::exchange(m_loads[path].query, {});
        if (!std::exchange(m_loads[path].overtaken, false) || !err.isEmpty())
            apply(err, data);
        if (std::exchange(m_loads[path].again, false)) // (re-looked up: apply may have loaded others)
            loadShared(path, apply, next);
    });
}

void Backend::loadBackup() {
    if (!ownerSurface())
        return;
    loadShared("/backup", [this](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || !ownerSurface())
            return;
        m_backup = data.toMap();
        emit backupChanged();
    });
}

void Backend::startLocalThen(std::function<void(const QString &, const QString &)> done) {
    // Already running here (set up before, or by hand)?
    QNetworkRequest probe = plainRequest(QUrl(m_localProbe + "/api/v1/health"));
    probe.setTransferTimeout(2000);
    QNetworkReply *r = m_net.get(probe);
    connect(r, &QNetworkReply::finished, this, [this, r, done]() mutable {
        r->deleteLater();
        if (r->error() == QNetworkReply::NoError)
            return done({}, {});
        // swbctl installs itself in ~/.local/bin and the user service switchboard.service, and
        // starts it (no sudo, no questions); it says what's missing (Docker, git) as warnings
        Swbctl *sw = swbctl();
        setStoppable(true);
        sw->ensure([this, sw, done](const QString &err) mutable {
            if (!err.isEmpty()) {
                setStoppable(false);
                return done(err, {});
            }
            if (!m_stoppable) // (stopped meanwhile)
                return done(tr("Stopped."), {});
            // a few seconds as a rule; minutes when it pulls an image: never forever
            SwbctlRun *run = sw->run({"setup", "server", "--here", "--yes", "--json", "--schema", QString::number(Swbctl::kSetupSchema)}, 10 * 60000, 3 * 60000, this);
            m_work = run;
            auto warnings = std::make_shared<QStringList>();
            auto said = std::make_shared<QString>(); // its error event
            auto ended = std::make_shared<bool>(false);
            connect(run, &SwbctlRun::event, this, [warnings, said, ended](const QJsonObject &e) {
                const QString type = e.value("type").toString();
                if (type == "step")
                    for (const auto &w : e.value("warnings").toArray())
                        *warnings << w.toString();
                else if (type == "error")
                    *said = e.value("message").toString(tr("The setup stopped."));
                else if (type == "done")
                    *ended = true;
            });
            connect(run, &SwbctlRun::over, this, [this, run, warnings, said, ended, done](int code, const QString &error) mutable {
                setStoppable(false);
                if (!error.isEmpty())
                    return done(error, {});
                if (!said->isEmpty())
                    return done(*said, {});
                if (code != 0 || !*ended)
                    return done(tr("Couldn't start it (swbctl setup exited with %1): %2").arg(code).arg(run->stderrTail().right(300)), {});
                const QString w = warnings->join("\n");
                waitForLocal(20, [done, w](const QString &err) mutable { done(err, err.isEmpty() ? w : QString()); });
            });
            run->start();
            run->closeInput(); // (it asks nothing on this path)
        });
    });
}

void Backend::stopWork() {
    if (!m_stoppable)
        return;
    setStoppable(false);
    if (m_work)
        m_work->stop(tr("Stopped."));
    else
        swbctl()->cancel(); // (getting the tools: its callers hear that it stopped)
}

// waitForLocal polls this computer's control plane until it answers (tries, half a second
// apart), then calls done("") or done(error).
void Backend::waitForLocal(int tries, std::function<void(const QString &)> done) {
    QNetworkRequest probe = plainRequest(QUrl(m_localProbe + "/api/v1/health"));
    probe.setTransferTimeout(1000);
    QNetworkReply *r = m_net.get(probe);
    connect(r, &QNetworkReply::finished, this, [this, r, tries, done]() {
        r->deleteLater();
        if (r->error() == QNetworkReply::NoError)
            return done({});
        if (tries <= 0)
            return done(tr("It started but doesn't answer yet: journalctl --user -u switchboard"));
        QTimer::singleShot(500, this, [this, tries, done] { waitForLocal(tries - 1, done); });
    });
}

Backend::Server Backend::chosenServer() {
    QFile f(configDir() + "/server");
    if (f.open(QIODevice::ReadOnly)) {
        const QString url = QString::fromUtf8(f.readAll()).trimmed();
        if (url.startsWith("http://") || url.startsWith("https://"))
            return {url, true};
    }
    return localServer();
}

Backend::Server Backend::localServer() { return {"http://127.0.0.1:7777", false}; }

static void restartApp() {
    QProcess::startDetached(QCoreApplication::applicationFilePath(), QCoreApplication::arguments().mid(1));
    QCoreApplication::quit();
}

void Backend::connectTo(const QString &rawUrl, const QJSValue &callback, bool confirmed) {
    const QString url = ServerAddress::normalize(rawUrl);
    QJSValue fn = callback;
    auto fail = [fn](const QString &err) mutable {
        if (fn.isCallable())
            fn.call({QJSValue(err)});
    };
    if (url.isEmpty())
        return fail(tr("Enter the server's address, e.g. https://box.your-tailnet.ts.net or http://10.8.0.1:7777"));
    // Plain http only to this computer or a mesh; to a name, only when all its addresses are
    // (and once confirmed: the name's owner decides where it points)
    checkPlain(url, [this, url, fn, fail, confirmed](const QString &err, bool named, const QString &dial) mutable {
        if (!err.isEmpty())
            return fail(err);
        if (named && !confirmed) {
            if (fn.isCallable())
                fn.call({QJSValue(QString()), QJSValue(tr("%1 is reached over plain http. That's safe only on a mesh that encrypts it (WireGuard, Tailscale, NetBird, ZeroTier, Nebula), never on a LAN. Connect anyway?").arg(QUrl(url).host()))});
            return;
        }
        probeAndSave(url, dial, fail);
    });
}

void Backend::probeAndSave(const QString &url, const QString &dial, std::function<void(const QString &)> fail) {
    QNetworkRequest req = plainRequest(QUrl(dial + "/api/v1/health"));
    if (dial != url) {
        const QUrl b(url);
        req.setRawHeader("Host", (b.host() + (b.port() > 0 ? ":" + QString::number(b.port()) : QString())).toUtf8());
    }
    req.setTransferTimeout(10000);
    QNetworkReply *r = m_net.get(req);
    connect(r, &QNetworkReply::finished, this, [r, url, fail]() mutable {
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 401)
            return fail(tr("That server runs an older Switchboard: set it up again from here (On a server → Set it up)."));
        if (r->error() != QNetworkReply::NoError || status != 200)
            return fail(tr("Couldn't reach %1: %2").arg(url, r->errorString()));
        QDir().mkpath(configDir());
        QSaveFile s(configDir() + "/server");
        if (!s.open(QIODevice::WriteOnly) || s.write(url.toUtf8()) < 0 || !s.commit())
            return fail(tr("Couldn't save the server settings."));
        QFile::remove(configDir() + "/server-token"); // from when servers took one
        QFile::remove(configDir() + "/local");
        restartApp();
    });
}

void Backend::useThisMachine() {
    QFile::remove(configDir() + "/server");
    QFile::remove(configDir() + "/server-token");
    markLocal();
    restartApp();
}

void Backend::chooseServer() {
    for (const char *f : {"/server", "/server-token", "/local"})
        QFile::remove(configDir() + f);
    restartApp();
}

void Backend::setError(const QString &e) {
    if (e == m_error)
        return;
    m_error = e;
    emit errorChanged();
}

// setTransferTimeout's end: a cancel before Qt 6.11, its own error since.
static bool stalled(const QNetworkReply *r) {
    return r->error() == QNetworkReply::TimeoutError || r->error() == QNetworkReply::OperationCanceledError;
}

void Backend::setConnected(bool c) {
    if (c == m_connected)
        return;
    m_connected = c;
    if (!c)
        dropArtifactCache(); // (the server may come back updated: a canvas then has another script)
    // plain http to a name or a mesh address: checked again (resolved, routed) on reconnecting,
    // and nothing left open meanwhile (the route may move to a LAN while disconnected)
    if (!c && plainMeshBase()) {
        m_baseChecked = false;
        dropServerConnections();
    }
    emit connectedChanged();
    if (c)
        setError({});
}

// ---------- REST ----------

void Backend::call(const QString &method, const QString &path, const QVariant &body, Callback cb) {
    callStatus(method, path, body, [cb](int, const QString &err, const QVariant &data) {
        if (cb)
            cb(err, data);
    });
}

void Backend::callStatus(const QString &method, const QString &path, const QVariant &body, StatusCallback cb) {
    callKeyed(method, path, body, QString(), [cb](int status, const QString &err, const QVariant &data, const QByteArray &) {
        if (cb)
            cb(status, err, data);
    });
}

void Backend::callKeyed(const QString &method, const QString &path, const QVariant &body, const QString &key409, KeyedCallback cb) {
    if (!m_baseChecked) { // nothing goes to a plain-http name before refresh() checked it
        if (!m_error.isEmpty() || ServerAddress::check(QUrl(m_base)) == ServerAddress::Plain::Refused) {
            if (cb)
                cb(0, m_error.isEmpty() ? tr("Use https for %1.").arg(QUrl(m_base).host()) : m_error, {}, {});
            return;
        }
        QTimer::singleShot(250, this, [this, method, path, body, key409, cb] { callKeyed(method, path, body, key409, cb); });
        return;
    }
    if (QString err; !serverOk(&err)) {
        if (cb)
            cb(0, err, {}, {});
        return;
    }
    // the pairing gate stands in for the app: only the routes that get it there (and its own
    // claim, pair and confirm routes) go out
    if (!m_securityGate.isEmpty() && !path.startsWith("/auth") && !path.startsWith("/whoami") && !path.startsWith("/health")) {
        QTimer::singleShot(0, this, [cb] {
            if (cb)
                cb(0, QObject::tr("Pair this app with the server first."), {}, {});
        });
        return;
    }
    switch (gate(path)) {
    case Gate::Wait:
        QTimer::singleShot(100, this, [this, method, path, body, key409, cb] { callKeyed(method, path, body, key409, cb); });
        return;
    case Gate::Refused: // (answered as a request would be: later, never inside the call)
        QTimer::singleShot(0, this, [cb] {
            if (cb)
                cb(0, refusedText(), {}, {});
        });
        return;
    case Gate::Go:
        break;
    }
    const bool change = method != "GET";
    if (change)
        ++m_changes; // (a change from here: what's loaded may be stale; again when it's answered)
    QNetworkRequest req = serverRequest(QUrl(dialBase() + "/api/v1" + path));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    // (a test search or restart may download SearXNG first)
    // (a machine's storage scan takes up to two minutes; its Tidy now up to ten, after which
    // the server answers that it still runs: a little longer than that)
    const bool storage = path.startsWith("/machines/") && path.contains("/storage");
    const bool slow = path.startsWith("/models/test") || path.startsWith("/websearch/");
    // (a repository's resync reads its whole history: the server gives up after 20 minutes)
    const bool resync = path.startsWith("/projects/") && path.endsWith("/resync");
    req.setTransferTimeout(resync ? 1500000 : storage ? 660000 : slow ? 600000 : 60000);
    const QByteArray data = jsonBytes(body);
    const QString sentToken = m_device.token; // (which token this request carries: a 401's answer to an older one is stale)
    QNetworkReply *reply = m_net.sendCustomRequest(req, method.toUtf8(), data);
    connect(reply, &QNetworkReply::finished, this, [this, reply, cb, change, key409, data, sentToken] {
        reply->deleteLater();
        if (change)
            ++m_changes; // (a GET answered before the change was made may have gone meanwhile)
        const QVariant json = QJsonDocument::fromJson(reply->readAll()).toVariant();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString err;
        if (reply->error() == QNetworkReply::ConnectionRefusedError || reply->error() == QNetworkReply::HostNotFoundError) {
            setConnected(false);
            setError(tr("Can't reach Switchboard at %1. Is the server running?").arg(m_base));
            m_reconnect.start();
            err = m_error;
        } else if (status >= 300) {
            err = json.toMap().value("error").toString();
            if (err.isEmpty())
                err = reply->errorString();
            if (status == 426) // this app is too old for the server: the versions say which to update
                tooOld();
            // the server checks devices and refuses this one (its token was revoked, or the
            // mode needs a paired device): the gate and the token follow (deviceRefused)
            if (status == 401)
                deviceRefused(err, true, m_base, sentToken);
        } else if (stalled(reply)) {
            err = timedOut();
        } else if (reply->error() != QNetworkReply::NoError) {
            err = reply->errorString();
        } else {
            setConnected(true);
            // (the server's clock, to the second, when it answered: a running command's time)
            serverClock(httpDate(reply->rawHeader("Date")));
        }
        bool counted = false;
        const int total = reply->rawHeader("X-Total-Count").toInt(&counted);
        m_replyTotal = counted ? total : -1;
        if (cb) {
            if (status == 409 && !key409.isEmpty() && json.toMap().value("error").toString() == key409)
                cb(status, err, json, data); // (the confirm dance: the exact bytes the server bound to)
            else
                cb(status, err, json, {});
        }
        m_replyTotal = -1;
    });
}

// ---- Device auth (switchboard-core: docs/site/reference/client-contract.md, "Device auth") ----

QByteArray Backend::jsonBytes(const QVariant &body) {
    // (a JS object can arrive still wrapped, e.g. from a function called outside a binding)
    const QVariant plain = body.metaType() == QMetaType::fromType<QJSValue>() ? body.value<QJSValue>().toVariant() : body;
    if (plain.isValid() && !plain.isNull())
        return QJsonDocument::fromVariant(plain).toJson(QJsonDocument::Compact);
    return {};
}

void Backend::rawCall(const QString &base, const QString &dial, const QString &method, const QString &path,
                      const QByteArray &body, const QString &confirmCredential, const QString &contentType,
                      std::function<void(int, const QString &, const QVariant &)> cb, int timeoutMs) {
    // (the credential paths go through the same mesh check as callKeyed: for the app's own server
    //  serverOk's, waited for like its; for another one (the restore flow's) the dial's route is
    //  re-checked on every send — it was checked when the flow started, and routes drop)
    const bool current = base == m_base || base == serverAddress(m_base);
    if (current) {
        if (!m_baseChecked) {
            if (!m_error.isEmpty() || ServerAddress::check(QUrl(m_base)) == ServerAddress::Plain::Refused) {
                if (cb)
                    cb(0, m_error.isEmpty() ? tr("Use https for %1.").arg(QUrl(m_base).host()) : m_error, {});
                return;
            }
            QTimer::singleShot(250, this, [this, base, dial, method, path, body, confirmCredential, contentType, cb, timeoutMs] {
                rawCall(base, dial, method, path, body, confirmCredential, contentType, cb, timeoutMs);
            });
            return;
        }
        if (QString err; !serverOk(&err)) {
            if (cb)
                cb(0, err, {});
            return;
        }
    } else {
        QHostAddress ip;
        if (MeshRoute::needsMesh(QUrl(dial), &ip)) {
            if (const QString why = meshProblem(QUrl(base).host(), ip); !why.isEmpty()) {
                if (cb)
                    cb(0, why, {});
                return;
            }
        }
    }
    // (dialled by the address checked for base, like sendAt: a name checked over plain http is
    // never resolved again for this connection; the name stays in Host)
    QNetworkRequest req = plainRequest(QUrl((dial.isEmpty() ? base : dial) + "/api/v1" + path));
    // (the token source sendAt keeps: the app's own server takes the in-memory record — it
    //  stands when the token file could not be written — any other server its own token file)
    const DeviceToken::Record rec = current ? m_device : DeviceToken::load(serverAddress(base));
    if (rec.valid())
        req.setRawHeader("Authorization", ("Bearer " + rec.token).toUtf8());
    if (!confirmCredential.isEmpty())
        req.setRawHeader("X-Switchboard-Confirm", confirmCredential.toUtf8());
    if (!dial.isEmpty() && dial != base) {
        const QUrl b(base);
        QString h = b.host();
        if (h.contains(':') && !h.startsWith('['))
            h = "[" + h + "]"; // (an IPv6 literal in Host carries its brackets)
        req.setRawHeader("Host", (h + (b.port() > 0 ? ":" + QString::number(b.port()) : QString())).toUtf8());
    }
    req.setHeader(QNetworkRequest::ContentTypeHeader, contentType);
    req.setTransferTimeout(timeoutMs);
    const QString sentToken = rec.token; // (which token this request carries: a 401's answer to an older one is stale)
    QNetworkReply *r = m_net.sendCustomRequest(req, method.toUtf8(), body);
    connect(r, &QNetworkReply::finished, this, [this, r, cb, current, base, sentToken] {
        r->deleteLater();
        const QVariant json = QJsonDocument::fromJson(r->readAll()).toVariant();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString err;
        if (status >= 300 || r->error() != QNetworkReply::NoError) {
            err = json.toMap().value("error").toString();
            if (err.isEmpty())
                err = r->errorString();
            if (status == 401) // (the device check's refusal: the main path's hooks, or another server's dead token)
                deviceRefused(err, current, base, sentToken);
        }
        if (cb)
            cb(status, err, json);
    });
}

void Backend::setGate(const QString &kind, const QString &note) {
    if (m_securityGate == kind && m_securityGateNote == note)
        return;
    m_securityGate = kind;
    m_securityGateNote = note;
    emit securityChanged();
    syncOperator(); // (its stream waits behind the gate with the chats')
}

void Backend::clearGate() {
    if (m_securityGate.isEmpty() && m_securityGateNote.isEmpty())
        return;
    m_securityGate.clear();
    m_securityGateNote.clear();
    emit securityChanged();
    syncOperator(); // (the gate lifted: its stream may open again)
}

void Backend::applySecurity() {
    const QString mode = m_security.value("mode").toString();
    if (mode.isEmpty() || mode == "none") { // a server that doesn't check devices: everything as before
        m_deviceRevoked = false;
        clearGate();
        return;
    }
    // This app pairs with any server that checks devices, whatever its mode: one from before
    // core dropped optional and grace may still serve unpaired callers, until it is updated.
    if (m_device.valid()) {
        clearGate();
        return;
    }
    const bool claimOpen = m_security.value("claim_available").toBool() && !m_security.value("claimed").toBool();
    if (claimOpen) { // (no Owner device yet: a first start, a restore that reset its devices, an old server never claimed)
        // (the bootstrap secret is typed in, or — for a server on this computer — read from its
        //  file when the user asks for that on the gate: an address alone (an SSH tunnel to a
        //  remote loopback port, another user's listener on the port) proves nothing about whose
        //  data directory the file belongs to, so it never goes out by itself)
        setGate("claim", tr("This server has no device yet. Enter the bootstrap secret it printed at its first start."));
        return;
    }
    setGate("pair", m_deviceRevoked ? signedOutNote() // (an Owner revoked this device)
                                    : tr("Pair this app with a code from an Owner device. If no Owner device is left, run swbctl auth recover on the server's computer."));
}

QString Backend::signedOutNote() const {
    return tr("This device was signed out. Pair this app with a code from an Owner device. If no Owner device is left, run swbctl auth recover on the server's computer.");
}

// the bootstrap secret file the server keeps 0600 in its data directory: it exists only on a
// computer that can run the server, and reading it is the boundary claimHere works with
static QString readBootstrapSecret() {
    const QString secretPath =
        QDir(qEnvironmentVariable("XDG_DATA_HOME", QDir::homePath() + "/.local/share")).filePath("switchboard/bootstrap-secret");
    QFile f(secretPath);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QString secret = QString::fromUtf8(f.readAll()).trimmed();
    f.close();
    return secret;
}

// a server this computer's secret file may be sent to: loopback only, whatever a caller passes
static bool onThisComputer(const QString &base) {
    const QString host = QUrl(base).host();
    return QHostAddress(host).isLoopback() || host == QLatin1String("localhost");
}

void Backend::deviceRefused(const QString &err, bool current, const QString &base, const QString &sentToken) {
    // (only the device check's own words: any other 401 is the route's business)
    if (err != QLatin1String("pair_required") && err != QLatin1String("device_revoked"))
        return;
    if (current) {
        QTimer::singleShot(0, this, [this, sentToken] { handlePairRequired(sentToken); });
        return;
    }
    // another server (the restore flow's): the token stored for it is dead when the server says
    // so — dropped, so the flow's next step pairs afresh instead of sending it again
    if (err == QLatin1String("device_revoked") && !sentToken.isEmpty()) {
        const QString key = serverAddress(base);
        if (DeviceToken::load(key).token == sentToken)
            DeviceToken::remove(key);
    }
}

void Backend::handlePairRequired(const QString &sentToken) {
    // (an answer about another token — a request in flight while this app paired again, or one
    //  that carried none — is stale: the current token stands. Android's unpaired() makes the
    //  same check, switchboard-android core/.../store/Switchboard.kt)
    if (m_device.valid() && sentToken != m_device.token)
        return;
    if (m_device.valid()) {
        // the token this app presented was refused (revoked by an Owner): it is dead — stop
        // sending it, and the pair gate stands until the app pairs again
        DeviceToken::remove(tokenKey());
        m_deviceRevoked = true;
        adoptDevice(DeviceToken::Record());
        setGate("pair", signedOutNote());
        return;
    }
    // (a fresh app with no token: nothing was signed out. /whoami raises the gate; asked once for
    //  a burst of refusals.)
    whoamiSoon();
}

void Backend::adoptDevice(const DeviceToken::Record &r) {
    const bool wasOwner = ownerSurface();
    const bool wasPairedOwner = m_device.valid() && m_device.scope == QLatin1String("owner");
    setDeviceRecord(r);
    emit securityChanged();
    // demoted, revoked or signed out: what the Owner's routes answered — the devices, the
    // confirmations, the audit, the vault's state, a shown pairing code — is not this app's to
    // keep showing, and the next Owner reads afresh
    if (wasPairedOwner && !(m_device.valid() && m_device.scope == QLatin1String("owner"))) {
        m_secDevices.clear();
        m_secConfirmations.clear();
        m_secAudit.clear();
        m_vaultStatus.clear();
        m_vaultLoaded = false;
        m_vaultError.clear();
        m_securityLoaded = false;
        m_pairCode = {};
        m_pairCodeBaseline.clear();
        m_pairCodeBaselineKnown = false;
        emit securityDataChanged();
        if (!m_approvals.isEmpty()) {
            m_approvals.clear();
            emit approvalsChanged();
        }
    }
    // (an unpaired app has the Owner's surface too — the server says what it serves — so a
    //  claim or an Owner pairing moves no surface, and still makes the Owner's reads answer)
    const bool becameOwner = !wasPairedOwner && m_device.valid() && m_device.scope == QLatin1String("owner");
    if (ownerSurface() == wasOwner && !becameOwner)
        return;
    if (ownerSurface() != wasOwner)
        emit serverChanged(); // (operatorSupported's notify: the Operator follows the scope)
    if (!ownerSurface())
        dropOwnerLists();
    // promoted, claimed (or unpaired on a server that serves that): the Owner's reads loadAll
    // skipped, or the server refused an unpaired app.
    // Next turn: the caller settles the gate first, and a gated app sends none of them.
    QTimer::singleShot(0, this, [this] {
        if (!ownerSurface() || !m_securityGate.isEmpty())
            return;
        if (m_device.valid() && m_device.scope == QLatin1String("owner")) {
            // (promoted: the Security lists were the Device's empty answer — read them for real)
            m_securityLoaded = false;
            loadSecurityData();
            refreshApprovals();
        }
        if (!m_connected)
            return;
        loadMachines();
        loadBackup();
        loadMcpServers();
        loadPulls();
    });
}

// As a Device's app starts: without the lists the server gives an Owner only.
void Backend::dropOwnerLists() {
    m_machines.clear();
    m_machinesLoaded = false;
    m_backup.clear();
    m_mcpServers.clear();
    ChatModel::setMcpNames({});
    m_resources.clear();
    m_resShared.clear();
    m_resEventAt.clear();
    m_resLoaded = false;
    emit machinesChanged();
    emit backupChanged();
    emit mcpServersChanged();
    emit resourcesChanged();
}

void Backend::applyDeviceInfo(const QVariantMap &dev) {
    if (!m_device.valid() || dev.isEmpty())
        return;
    // (another device's record can't be this token's: an id that doesn't match is ignored)
    const QString id = dev.value("id").toString();
    if (!id.isEmpty() && !m_device.deviceId.isEmpty() && id != m_device.deviceId)
        return;
    DeviceToken::Record r = m_device;
    if (!id.isEmpty())
        r.deviceId = id;
    if (dev.contains("name"))
        r.name = dev.value("name").toString();
    if (const QString scope = dev.value("scope").toString(); !scope.isEmpty())
        r.scope = scope;
    if (dev.contains("caps"))
        r.caps = dev.value("caps").toStringList();
    if (r.deviceId == m_device.deviceId && r.name == m_device.name && r.scope == m_device.scope && r.caps == m_device.caps)
        return; // (nothing moved: no write, no signal)
    DeviceToken::save(tokenKey(), r); // (a failed write keeps the in-memory record: /whoami says it again)
    adoptDevice(r);
}

void Backend::doAuthPost(const QString &base, const QString &dial, const QString &path, const QVariant &body,
                         std::function<void(const QString &, const QVariant &)> done) {
    // (credentials go out through the same door as every other request: the address checked, and
    //  the mesh route still up — a secret typed while the route dropped must not go over the LAN)
    const bool current = base == m_base || base == serverAddress(m_base);
    if (current) {
        if (!m_baseChecked) { // (the connection check hasn't landed: as callKeyed waits, and again shortly)
            if (!m_error.isEmpty() || ServerAddress::check(QUrl(m_base)) == ServerAddress::Plain::Refused) {
                done(m_error.isEmpty() ? tr("Use https for %1.").arg(QUrl(m_base).host()) : m_error, {});
                return;
            }
            QTimer::singleShot(250, this, [this, base, dial, path, body, done] { doAuthPost(base, dial, path, body, done); });
            return;
        }
        if (QString err; !serverOk(&err)) {
            done(err, {});
            return;
        }
    } else {
        // another server (the restore flow's target): its address passed its own checkPlain when
        // the flow started; its route is checked again here, on every send — routes drop. The
        // app's own server's state (down, unchecked) is not this request's business.
        QHostAddress ip;
        if (MeshRoute::needsMesh(QUrl(dial.isEmpty() ? base : dial), &ip)) {
            if (const QString why = meshProblem(QUrl(base).host(), ip); !why.isEmpty()) {
                done(why, {});
                return;
            }
        }
    }
    // (no Authorization: a claim or a pair makes a new identity — an old token, dead or not, has
    //  nothing to say to the request that replaces it)
    sendAt(base, dial.isEmpty() ? base : dial, "POST", path, body, std::move(done), false);
}

void Backend::keepToken(const QString &rawBase, const QVariant &data) {
    const QString base = ServerAddress::normalize(rawBase); // (the token file's key: the one load and remove use)
    const QVariantMap m = data.toMap();
    const QVariantMap dev = m.value("device").toMap();
    DeviceToken::Record r;
    r.token = m.value("token").toString();
    r.deviceId = dev.value("id").toString();
    r.name = dev.value("name").toString();
    r.scope = dev.value("scope").toString();
    r.caps = dev.value("caps").toStringList();
    if (!r.valid())
        return;
    if (!DeviceToken::save(base, r))
        emit toast(tr("Couldn't write the token file — this device's token lives in memory only and is lost when the app closes; pair again after restarting."));
    if (base == tokenKey()) {
        m_deviceRevoked = false; // (a new token: the server's earlier refusal was about the old one)
        adoptDevice(r);
    }
}

void Backend::resetDeviceToken(const QString &baseUrl) {
    const QString base = serverAddress(baseUrl.isEmpty() ? m_base : baseUrl);
    if (base.isEmpty())
        return;
    DeviceToken::remove(base);
    if (base == serverAddress(m_base)) {
        m_deviceRevoked = false; // (the server's devices are its own again: a new credential starts clean)
        adoptDevice(DeviceToken::Record());
        whoamiAgain(); // (the gate and the claim ask again from the server's current word)
    }
}

bool Backend::hasDeviceToken(const QString &baseUrl) const {
    return DeviceToken::load(serverAddress(baseUrl)).valid();
}

void Backend::claimServer(const QString &secret, const QJSValue &callback) {
    QJSValue fn = callback;
    doAuthPost(m_base, dialBase(), "/auth/claim",
               QVariantMap{{"secret", secret}, {"name", QSysInfo::machineHostName()}, {"kind", "desktop"}},
               [this, fn](const QString &err, const QVariant &data) {
                   if (err.isEmpty()) {
                       keepToken(m_base, data);
                       refresh();
                   }
                   if (fn.isCallable() && m_engine)
                       fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err)});
               });
}

void Backend::pairWithCode(const QString &code, const QJSValue &callback) {
    QJSValue fn = callback;
    doAuthPost(m_base, dialBase(), "/auth/pair",
               QVariantMap{{"code", code}, {"name", QSysInfo::machineHostName()}, {"kind", "desktop"}},
               [this, fn](const QString &err, const QVariant &data) {
                   if (err.isEmpty()) {
                       keepToken(m_base, data);
                       refresh();
                   }
                   if (fn.isCallable() && m_engine)
                       fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err)});
               });
}

void Backend::claimServerAt(const QString &baseUrl, const QString &secret, const QJSValue &callback) {
    QJSValue fn = callback;
    const QString base = serverAddress(baseUrl);
    auto fail = [this, fn](const QString &err) {
        if (fn.isCallable() && m_engine)
            fn.call({QJSValue(err)});
    };
    if (base.isEmpty())
        return fail(tr("Enter the server's address, e.g. https://box.your-tailnet.ts.net or http://10.8.0.1:7777"));
    // (the bootstrap secret rides this request: never in the clear off the mesh)
    checkPlain(base, [this, fn, base, secret](const QString &err, bool, const QString &dial) mutable {
        if (!err.isEmpty()) {
            if (fn.isCallable() && m_engine)
                fn.call({QJSValue(err)});
            return;
        }
        doAuthPost(base, dial, "/auth/claim",
                   QVariantMap{{"secret", secret}, {"name", QSysInfo::machineHostName()}, {"kind", "desktop"}},
                   [this, base, fn](const QString &err2, const QVariant &data) {
                       if (err2.isEmpty())
                           keepToken(base, data);
                       if (fn.isCallable() && m_engine)
                           fn.call({err2.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err2)});
                   });
    });
}

void Backend::pairWithCodeAt(const QString &baseUrl, const QString &code, const QJSValue &callback) {
    QJSValue fn = callback;
    const QString base = serverAddress(baseUrl);
    auto fail = [this, fn](const QString &err) {
        if (fn.isCallable() && m_engine)
            fn.call({QJSValue(err)});
    };
    if (base.isEmpty())
        return fail(tr("Enter the server's address, e.g. https://box.your-tailnet.ts.net or http://10.8.0.1:7777"));
    if (code.trimmed().isEmpty())
        return fail(tr("Enter the pairing code from Settings → Security on an Owner device."));
    // (the code is a credential: never in the clear off the mesh — the check requestAt makes)
    checkPlain(base, [this, fn, base, code](const QString &err, bool, const QString &dial) mutable {
        if (!err.isEmpty()) {
            if (fn.isCallable() && m_engine)
                fn.call({QJSValue(err)});
            return;
        }
        doAuthPost(base, dial, "/auth/pair",
                   QVariantMap{{"code", code.trimmed()}, {"name", QSysInfo::machineHostName()}, {"kind", "desktop"}},
                   [this, base, fn](const QString &err2, const QVariant &data) {
                       if (err2.isEmpty())
                           keepToken(base, data);
                       if (fn.isCallable() && m_engine)
                           fn.call({err2.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err2)});
                   });
    });
}

bool Backend::canClaimHere(const QString &baseUrl) const {
    const QString base = serverAddress(baseUrl);
    return !base.isEmpty() && onThisComputer(base) && !readBootstrapSecret().isEmpty();
}

void Backend::claimHere(const QString &baseUrl, const QJSValue &callback) {
    QJSValue fn = callback;
    const QString base = serverAddress(baseUrl);
    auto fail = [this, fn](const QString &err) {
        if (fn.isCallable() && m_engine)
            fn.call({QJSValue(err)});
    };
    if (base.isEmpty())
        return fail(tr("Enter the server's address, e.g. https://box.your-tailnet.ts.net or http://10.8.0.1:7777"));
    // (the secret file is this computer's: the claim goes only to a server on this computer,
    // whatever a caller passes — the file must never leave for a host that isn't loopback)
    if (!onThisComputer(base))
        return fail(tr("This claims a server on this computer, not a server elsewhere."));
    const QString secret = readBootstrapSecret();
    if (secret.isEmpty())
        return fail(tr("This computer has no bootstrap secret to claim the server with: the server keeps it 0600 in its data directory (bootstrap-secret)."));
    const bool current = base == tokenKey();
    doAuthPost(base, current ? dialBase() : base, "/auth/claim",
               QVariantMap{{"secret", secret}, {"name", QSysInfo::machineHostName()}, {"kind", "desktop"}},
               [this, base, fn, current](const QString &err, const QVariant &data) {
                   if (err.isEmpty()) {
                       keepToken(base, data);
                       if (current)
                           refresh(); // (the app's own server, claimed from the gate: /whoami again, and the app loads)
                   }
                   if (fn.isCallable() && m_engine)
                       fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err)});
               });
}

void Backend::forgetDevice() {
    DeviceToken::remove(tokenKey());
    m_deviceRevoked = false; // (the user's own choice, not an Owner's)
    adoptDevice(DeviceToken::Record());
    applySecurity(); // (it asks to pair again)
}

void Backend::signOut(const QJSValue &callback) {
    cancelChatGptPlan(); // (while the server still knows this device)
    QJSValue fn = callback;
    auto answer = [this, fn](const QString &err, const QString &kind) {
        if (fn.isCallable() && m_engine)
            fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), QJSValue(kind)});
    };
    if (!m_device.valid()) {
        forgetDevice();
        return answer({}, {});
    }
    if (m_device.deviceId.isEmpty()) // (a record the server never named: there is nothing to revoke by)
        return answer(tr("The server never named this device, so it can't revoke its token."), QStringLiteral("refused"));
    // (the server revokes the token first: a copy of it — a backup of the config dir, a leaked
    //  file — is dead too, not just this app's. Then the app drops it.)
    const QString token = m_device.token;
    callStatus("POST", "/auth/devices/" + m_device.deviceId + "/revoke", {},
               [this, answer, token](int status, const QString &err, const QVariant &data) {
                   if (status >= 200 && status < 300) {
                       if (m_device.token == token) // (paired again meanwhile: that token stands)
                           forgetDevice();
                       return answer({}, {});
                   }
                   if (status == 409 && err == QLatin1String("last_owner")) {
                       const QString detail = data.toMap().value("detail").toString();
                       return answer(detail.isEmpty() ? tr("This is the server's only Owner device: pair another Owner device first, then sign this one out.") : detail,
                                     QStringLiteral("last_owner"));
                   }
                   if (status == 401) { // (the server no longer honours this token: nothing left to revoke)
                       if (m_device.token == token)
                           forgetDevice();
                       return answer({}, {});
                   }
                   if (status == 0)
                       return answer(err.isEmpty() ? tr("The server can't be reached.") : err, QStringLiteral("unreachable"));
                   answer(err, QStringLiteral("refused"));
               });
}

void Backend::loadSecurityData(const QJSValue &whenDone) {
    // (all four reads are the Owner's admin routes: a server that checks devices refuses them to
    // anyone but a paired Owner — an unpaired caller gets 401 pair_required in every mode, a
    // Device 403. Nothing is sent then: the pane and the backups wizard say so in words instead
    // of a wall of refusals. A server without device auth (no security in /whoami, or not
    // answered yet) is read as before: /vault's 404 is how an older one says it has no key.)
    const QString mode = securityMode();
    const bool checksDevices = !mode.isEmpty() && mode != "none";
    if (checksDevices && !(m_device.valid() && m_device.scope == QLatin1String("owner"))) {
        // (a paired Device opening the Owner's places may have been promoted since the last
        //  /whoami: asked again, and the scope follows — adoptDevice then reads the four)
        if (m_device.valid())
            whoamiSoon();
        m_securityLoaded = true;
        m_vaultLoaded = false;
        m_vaultError = tr("Only an Owner device can read the server's vault key. Pair this app as an Owner in Settings → Security, or turn backups on from an Owner device.");
        emit securityDataChanged();
        if (whenDone.isCallable() && m_engine)
            whenDone.call({});
        return;
    }
    // (four reads, one answer: the backups wizard's vault-key step waits for /vault before it
    // decides whether the server has a vault key at all)
    auto remaining = std::make_shared<int>(4);
    auto ok = std::make_shared<bool>(true);
    auto done = [this, whenDone, remaining, ok]() {
        if (--*remaining > 0)
            return;
        m_securityLoaded = *ok; // (the empty states say "none yet" only once the server has said so)
        emit securityDataChanged();
        if (whenDone.isCallable() && m_engine)
            whenDone.call({});
    };
    call("GET", "/auth/devices", {}, [this, done, ok](const QString &err, const QVariant &data) {
        if (err.isEmpty()) {
            m_secDevices = data.toList();
            // (the shown code spent: a device paired with it since it was raised. It leaves the
            //  screen: copying it would copy a dead credential)
            if (!m_pairCode.isEmpty() && pairCodeSpent(m_secDevices))
                clearPairCode();
            emit securityDataChanged();
        } else {
            *ok = false;
        }
        done();
    });
    call("GET", "/auth/confirmations", {}, [this, done, ok](const QString &err, const QVariant &data) {
        if (err.isEmpty()) {
            m_secConfirmations = data.toList();
            emit securityDataChanged();
        } else {
            *ok = false;
        }
        done();
    });
    call("GET", "/auth/audit", {}, [this, done, ok](const QString &err, const QVariant &data) {
        if (err.isEmpty()) {
            m_secAudit = data.toList();
            emit securityDataChanged();
        } else {
            *ok = false;
        }
        done();
    });
    // (the backups wizard's vault-key step decides on this answer: "no vault" is only what a
    //  404 says — an older server without the route. A timeout, a 5xx or a mesh blip must not
    //  read as "no vault key": the wizard would skip the step and turn backups on, and a
    //  restored database then opens none of the stored secrets)
    callStatus("GET", "/vault", {}, [this, done](int status, const QString &err, const QVariant &data) {
        if (err.isEmpty()) {
            m_vaultStatus = data.toMap();
            m_vaultLoaded = true;
            m_vaultError.clear();
        } else if (status == 404) {
            m_vaultStatus = {};
            m_vaultLoaded = true; // (an older server without the route: no vault key to ask for)
            m_vaultError.clear();
        } else {
            m_vaultLoaded = false;
            m_vaultError = err.isEmpty() ? tr("The server didn't answer about its vault key.") : err;
        }
        emit securityDataChanged();
        done();
    });
}

QVariantList Backend::securityConfirmations() const {
    // (a history: rows the client can prove are spent — a token this session's secret
    // confirmation used, which the server lists as "issued" until the token expires — are left
    // out, and a pending row past its expiry reads "expired", as a newer server lists it)
    QVariantList out;
    // (expires_at is the server's milliseconds: compared against the server's now — the
    // offset is its now minus this device's, 0 while the server's clock is unknown)
    const qint64 now = QDateTime::currentMSecsSinceEpoch() + clockOffset();
    for (const QVariant &v : m_secConfirmations) {
        QVariantMap c = v.toMap();
        if (m_confirmedIds.contains(c.value("id").toString()))
            continue;
        const qint64 expires = c.value("expires_at").toLongLong();
        if (c.value("status").toString() == "pending" && expires > 0 && expires <= now)
            c.insert("status", QStringLiteral("expired"));
        out << c;
    }
    return out;
}

void Backend::createPairCode(const QString &scope, bool approvals, const QJSValue &callback) {
    QJSValue fn = callback;
    // (the caps ride the user's choice, not a default: "approve" lets the paired device answer
    //  the server's asks — it is offered as a toggle, off unless picked)
    const QVariantMap body{{"scope", scope}, {"caps", approvals ? QVariantList{QStringLiteral("approve")} : QVariantList{}}, {"minutes", 10}};
    auto show = [this, fn](const QString &err, const QVariant &data) {
        if (err.isEmpty()) {
            m_pairCode = data.toMap();
            // (what the device list held when the code was raised: a device that isn't in it
            //  paired since — with this code. An unloaded list is no baseline: the next load
            //  sets it, counting the devices paired after the code was raised as new)
            m_pairCodeRaisedAt = QDateTime::currentMSecsSinceEpoch() + clockOffset();
            m_pairCodeBaseline.clear();
            m_pairCodeBaselineKnown = m_securityLoaded;
            if (m_securityLoaded)
                for (const QVariant &d : std::as_const(m_secDevices))
                    m_pairCodeBaseline.insert(d.toMap().value("id").toString());
            armPairCodeExpiry();
            emit securityDataChanged();
        }
        if (fn.isCallable() && m_engine)
            fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err),
                     m_engine->toScriptValue(err.isEmpty() ? data : QVariantMap{})});
    };
    if (scope == "owner") {
        // an Owner-scope code creates a new confirmer, so the server holds it for a confirmation
        // like promoting a device does (switchboard-core: internal/api/auth.go)
        m_confirmError.clear();
        // (the confirmed answer comes back here, not to the pane's callback alone: the code is
        //  shown from it — before, a confirmed Owner code was minted and never shown)
        callKeyed("POST", "/auth/pair/code", body, "confirm_required",
                  [this, show](int status, const QString &err, const QVariant &data, const QByteArray &sent) {
                      if (status == 409 && err == "confirm_required")
                          return holdConfirmed(m_base, dialBase(), "POST", "/auth/pair/code", tr("Create an Owner pairing code"), sent,
                                               "application/json", [show](int, const QString &e, const QVariant &d) { show(e, d); });
                      show(err, data);
                  });
        return;
    }
    callStatus("POST", "/auth/pair/code", body, [show](int, const QString &err, const QVariant &data) { show(err, data); });
}

void Backend::clearPairCode() {
    if (m_pairCode.isEmpty())
        return;
    m_pairCode = {};
    m_pairCodeBaseline.clear();
    m_pairCodeBaselineKnown = false;
    emit securityDataChanged();
}

bool Backend::pairCodeSpent(const QVariantList &devices) {
    if (!m_pairCodeBaselineKnown) {
        // (the list wasn't loaded when the code was raised: this load is the baseline — but a
        //  device created after the code was raised (the server's clock) is new, not baseline)
        m_pairCodeBaselineKnown = true;
        bool spent = false;
        for (const QVariant &v : devices) {
            const QVariantMap d = v.toMap();
            if (d.value("created").toLongLong() >= m_pairCodeRaisedAt)
                spent = true;
            else
                m_pairCodeBaseline.insert(d.value("id").toString());
        }
        return spent;
    }
    for (const QVariant &v : devices)
        if (!m_pairCodeBaseline.contains(v.toMap().value("id").toString()))
            return true;
    return false;
}

void Backend::armPairCodeExpiry() {
    const qint64 expires = m_pairCode.value("expires_at").toLongLong();
    if (expires <= 0)
        return;
    // (the server's clock: expires_at is its milliseconds, and clockOffset is its now minus
    //  this computer's — a skewed computer neither keeps a dead code on screen nor drops a live one)
    const qint64 ms = expires - (QDateTime::currentMSecsSinceEpoch() + clockOffset());
    if (ms <= 0) {
        clearPairCode();
        return;
    }
    QTimer::singleShot(ms, this, [this, expires] {
        if (m_pairCode.value("expires_at").toLongLong() == expires)
            clearPairCode(); // (this code still: a newer one arms its own timer)
    });
}

void Backend::answerConfirmation(const QString &id, bool approve, const QJSValue &callback) {
    QJSValue fn = callback;
    callStatus("POST", "/auth/confirmations/" + id + "/answer", QVariantMap{{"approve", approve}},
               [this, fn](int, const QString &err, const QVariant &) {
                   if (err.isEmpty())
                       loadSecurityData();
                   refreshApprovals(); // (answered, or refused as answered elsewhere or expired)
                   if (fn.isCallable() && m_engine)
                       fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err)});
               });
}

void Backend::cancelConfirmation(const QString &id, const QJSValue &callback) {
    QJSValue fn = callback;
    callStatus("DELETE", "/auth/confirmations/" + id, {}, [this, fn](int, const QString &err, const QVariant &) {
        if (err.isEmpty())
            loadSecurityData();
        if (fn.isCallable() && m_engine)
            fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err)});
    });
}

QString Backend::deviceLabel(const QString &id) const {
    for (const QVariant &v : m_secDevices) {
        const QVariantMap d = v.toMap();
        if (d.value("id").toString() == id && !d.value("name").toString().isEmpty())
            return d.value("name").toString();
    }
    return {};
}

QVariantList Backend::approvalRequests() const {
    QVariantList out;
    for (const QVariant &v : m_approvals) {
        QVariantMap c = v.toMap();
        const QString name = deviceLabel(c.value("device_id").toString());
        c.insert("device_name", name.isEmpty() ? tr("another device") : name);
        c.insert("later", m_approvalsLater.contains(c.value("id").toString()));
        out << c;
    }
    return out;
}

void Backend::refreshApprovals() {
    if (!(m_device.valid() && m_device.scope == QLatin1String("owner"))) {
        if (!m_approvals.isEmpty()) {
            m_approvals.clear();
            emit approvalsChanged();
        }
        return;
    }
    if (!m_connected || !m_securityGate.isEmpty())
        return; // (what's shown stays until the server can be asked again)
    const qint64 seq = ++m_approvalSeq;
    call("GET", "/auth/confirmations?status=pending", {}, [this, seq](const QString &err, const QVariant &data) {
        if (seq != m_approvalSeq || !err.isEmpty())
            return;
        // (an older server ignores ?status= and lists past-due cards as pending: both filtered)
        const qint64 now = QDateTime::currentMSecsSinceEpoch() + clockOffset();
        QVariantList next;
        QSet<QString> ids;
        for (const QVariant &v : data.toList()) {
            const QVariantMap c = v.toMap();
            const qint64 exp = c.value("expires_at").toLongLong();
            const QString dev = c.value("device_id").toString();
            // (a card with no device is the bootstrap secret's: no other device raised it)
            if (c.value("status").toString() != "pending" || dev.isEmpty() || dev == m_device.deviceId || (exp > 0 && exp <= now))
                continue;
            next << c;
            ids.insert(c.value("id").toString());
        }
        std::stable_sort(next.begin(), next.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap().value("expires_at").toLongLong() < b.toMap().value("expires_at").toLongLong();
        });
        auto apply = [this, seq, next, ids] {
            if (seq != m_approvalSeq)
                return;
            QStringList gone;
            for (const QVariant &v : std::as_const(m_approvals))
                if (const QString id = v.toMap().value("id").toString(); !ids.contains(id))
                    gone << id;
            m_approvalsLater.removeIf([&ids](const QString &id) { return !ids.contains(id); });
            // (the gone ones stay listed for endApproval, which says how each ended)
            for (const QString &id : std::as_const(gone))
                endApproval(id, QStringLiteral("gone"), {});
            const bool changed = next != m_approvals;
            m_approvals = next;
            m_approvalSeq = seq; // (endApproval moved it on: this answer is still the newest)
            if (changed)
                emit approvalsChanged();
        };
        if (next.isEmpty()) {
            apply();
            return;
        }
        // (the raising devices' names first — the modal and the notification say them — read
        //  fresh, so a rename shows; without them the cards still show)
        call("GET", "/auth/devices", {}, [this, apply](const QString &e, const QVariant &d) {
            if (e.isEmpty() && d.toList() != m_secDevices) {
                m_secDevices = d.toList();
                emit securityDataChanged();
            }
            apply();
        });
    });
}

void Backend::endApproval(const QString &id, const QString &status, const QString &answeredBy) {
    int at = -1;
    for (int i = 0; i < m_approvals.size() && at < 0; ++i)
        if (m_approvals.at(i).toMap().value("id").toString() == id)
            at = i;
    if (at < 0)
        return; // (not one this device showed: its own card, or one it never listed)
    emit approvalLeaving(id);
    m_approvals.removeAt(at);
    ++m_approvalSeq; // (a list read before this ended would bring it back)
    m_approvalsLater.remove(id);
    emit approvalsChanged();
    // (how it ended is the card's own word: the event's status, or a poll's "gone", is a guess)
    call("GET", "/auth/confirmations/" + QString::fromLatin1(QUrl::toPercentEncoding(id)), {},
         [this, id, status, answeredBy](const QString &err, const QVariant &data) {
             const QVariantMap c = data.toMap();
             const QString st = err.isEmpty() && !c.value("status").toString().isEmpty() ? c.value("status").toString() : status;
             const QString by = err.isEmpty() ? deviceLabel(c.value("answered_by").toString()) : answeredBy;
             emit approvalEnded(id, st, by);
         });
}

void Backend::deferApproval(const QString &id) {
    if (m_approvalsLater.contains(id))
        return;
    m_approvalsLater.insert(id);
    emit approvalsChanged();
}

void Backend::rotateMachineToken(const QString &id, const QJSValue &callback) {
    QJSValue fn = callback;
    callStatus("POST", "/machines/" + id + "/rotate", {}, [this, fn](int, const QString &err, const QVariant &data) {
        if (fn.isCallable() && m_engine)
            fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err),
                     m_engine->toScriptValue(err.isEmpty() ? data.toMap().value("token").toString() : QString())});
    });
}

QVariantMap Backend::saveTextFile(const QString &url, const QString &text) {
    QVariantMap out;
    const QString path = QUrl(url).toLocalFile();
    if (path.isEmpty())
        return out;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return out;
    // (the vault key's .sbvk decrypts every stored secret: owner-only, like devicetoken.h's —
    // it lands in e.g. ~/Downloads, where a world-readable mode would hand the key out)
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const QByteArray bytes = text.toUtf8();
    if (f.write(bytes) != bytes.size()) {
        f.cancelWriting();
        out["path"] = path;
        return out; // (ok stays off: the file was not written)
    }
    out["ok"] = f.commit(); // (the rename is the write: a failed commit wrote nothing)
    out["path"] = path;
    return out;
}

void Backend::ackVaultExport(const QVariant &file, const QJSValue &callback) {
    QJSValue fn = callback;
    // (a JS object can arrive still wrapped, as jsonBytes unwraps it)
    const QVariantMap f = (file.metaType() == QMetaType::fromType<QJSValue>() ? file.value<QJSValue>().toVariant() : file).toMap();
    const QVariantMap body{{"key_id", f.value("key_id").toString()}, {"created", f.value("created").toLongLong()}};
    callStatus("POST", "/vault/export/ack", body, [this, fn](int status, const QString &err, const QVariant &data) {
        QString out;
        if (status >= 200 && status < 300) {
            const QVariantMap st = data.toMap();
            if (!st.isEmpty()) { // (the answer is /vault's status: exported_at now set)
                m_vaultStatus = st;
                m_vaultLoaded = true;
                m_vaultError.clear();
                emit securityDataChanged();
            }
        } else if (status == 409 && err == QLatin1String("export_stale")) {
            const QString detail = data.toMap().value("detail").toString();
            out = detail.isEmpty() ? tr("The server prepared a newer export than this file: export the vault key again.") : detail;
        } else {
            // (the file is written, but the server doesn't count it exported: say so)
            out = err.isEmpty() ? tr("The key file is saved, but the server did not record the export: export it again.") : err;
        }
        if (fn.isCallable() && m_engine)
            fn.call({out.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(out)});
    });
}

QString Backend::readTextFile(const QString &url) {
    const QString path = QUrl(url).toLocalFile();
    if (path.isEmpty())
        return {};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) // (a vault key file is small JSON: nothing else reads this)
        return {};
    const QByteArray raw = f.readAll();
    f.close();
    return QString::fromUtf8(raw);
}

// ---- the confirm dance (the high-risk changes) ----

// The canonical target (switchboard-core: client-contract.md, "Confirming a change"): the
// request's path as it goes on the wire (escaped: %2F, %3F stay as they are — Go's
// r.URL.EscapedPath()), plus its query with the keys sorted, every value kept in order and
// escaped the way Go's net/url encodes it (url.Values.Encode). Only the first '?' splits;
// a '#' is part of the query like any other byte. A query that doesn't parse — a bad %
// escape, a ';' (Go's ParseQuery refuses it) — binds exactly as sent; one that parses to no
// pairs ("&") is no query. A request with no query binds the bare path. The server re-canonicalises what a
// confirm is raised with, idempotently, so this exact string is what the token or card binds
// to. Mirrors the server's CanonicalTarget (switchboard-core: internal/api/auth.go); the
// contract's fixed vectors are the test.
static QByteArray urlUnescapeQuery(const QByteArray &in, bool &bad) {
    // Go's url.QueryUnescape: '+' is a space, %XX a byte; a bad escape is an error
    QByteArray out;
    bad = false;
    auto hexVal = [](char h) {
        if (h >= '0' && h <= '9') return h - '0';
        if (h >= 'a' && h <= 'f') return h - 'a' + 10;
        if (h >= 'A' && h <= 'F') return h - 'A' + 10;
        return -1;
    };
    for (int i = 0; i < in.size(); ++i) {
        const char c = in.at(i);
        if (c == '+') {
            out.append(' ');
        } else if (c == '%') {
            if (i + 2 >= in.size()) {
                bad = true;
                break;
            }
            const int hi = hexVal(in.at(i + 1)), lo = hexVal(in.at(i + 2));
            if (hi < 0 || lo < 0) {
                bad = true;
                break;
            }
            out.append(char(hi * 16 + lo));
            i += 2;
        } else {
            out.append(c);
        }
    }
    return out;
}

static QByteArray queryEscape(const QByteArray &in) {
    // Go's url.QueryEscape: alphanumerics and -_.~ stay, a space is '+', everything else
    // %XX (upper-case hex)
    static const char hex[] = "0123456789ABCDEF";
    QByteArray out;
    for (char ch : in) {
        const auto c = static_cast<unsigned char>(ch);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
            out.append(ch);
        else if (c == ' ')
            out.append('+');
        else {
            out.append('%');
            out.append(hex[c >> 4]);
            out.append(hex[c & 15]);
        }
    }
    return out;
}

QString Backend::canonicalTarget(const QString &target) {
    const int q = target.indexOf('?');
    if (q < 0)
        return target;
    const QString path = target.left(q);
    const QByteArray rawQuery = target.mid(q + 1).toUtf8();
    if (rawQuery.isEmpty())
        return path;
    // Go's url.ParseQuery: '&' splits (empty parts skipped), a part with ';' is an error, the
    // first '=' splits key from value, '+' a space, %XX a byte
    QVector<QPair<QByteArray, QByteArray>> pairs;
    for (const QByteArray &seg : rawQuery.split('&')) {
        if (seg.contains(';'))
            return target;
        if (seg.isEmpty())
            continue;
        const int eq = seg.indexOf('=');
        bool bad = false;
        const QByteArray key = urlUnescapeQuery(eq < 0 ? seg : seg.left(eq), bad);
        if (bad)
            return target;
        const QByteArray val = urlUnescapeQuery(eq < 0 ? QByteArray() : seg.mid(eq + 1), bad);
        if (bad)
            return target;
        pairs.append({key, val});
    }
    if (pairs.isEmpty())
        return path; // (it parses to no pairs — "&" — and encodes to nothing: no query, as the server's)
    // Go's url.Values.Encode: keys sorted (byte-wise, which for UTF-8 is code-point order),
    // each key's values in the order they came, every pair escaped
    std::stable_sort(pairs.begin(), pairs.end(),
                     [](const QPair<QByteArray, QByteArray> &a, const QPair<QByteArray, QByteArray> &b) { return a.first < b.first; });
    QByteArray out;
    for (const auto &p : pairs) {
        if (!out.isEmpty())
            out.append('&');
        out.append(queryEscape(p.first));
        out.append('=');
        out.append(queryEscape(p.second));
    }
    return path + '?' + QString::fromUtf8(out);
}

QString Backend::wireTarget(const QString &path) {
    // (the request line QNetworkAccessManager writes for this URL — its HTTP request's uri():
    //  the path and query fully encoded, dot segments normalized, the fragment dropped — so the
    //  binding is what the server reads off the wire, not the string the caller typed)
    const QUrl u(QStringLiteral("http://localhost/api/v1") + path);
    return QString::fromLatin1(u.toEncoded(QUrl::RemoveScheme | QUrl::RemoveAuthority | QUrl::RemoveUserInfo | QUrl::RemoveFragment |
                                           QUrl::NormalizePathSegments));
}

void Backend::requestConfirmed(const QString &method, const QString &path, const QVariant &body, const QString &purpose,
                               const QJSValue &callback) {
    QJSValue fn = callback;
    m_confirmError.clear();
    callKeyed(method, path, body, "confirm_required",
              [this, fn, method, path, purpose](int status, const QString &err, const QVariant &data, const QByteArray &sent) {
                  if (status == 409 && err == "confirm_required")
                      return beginConfirmHold(m_base, dialBase(), method, path, purpose, sent, fn);
                  if (fn.isCallable() && m_engine)
                      fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), m_engine->toScriptValue(data), status});
              });
}

void Backend::requestConfirmedAt(const QString &baseUrl, const QString &method, const QString &path, const QVariant &body,
                                 const QString &purpose, const QJSValue &callback) {
    QJSValue fn = callback;
    m_confirmError.clear();
    const QString base = serverAddress(baseUrl);
    auto fail = [this, fn](const QString &err) {
        if (fn.isCallable() && m_engine)
            fn.call({QJSValue(err), {}, 0});
    };
    if (base.isEmpty())
        return fail(tr("Enter the server's address, e.g. https://box.your-tailnet.ts.net or http://10.8.0.1:7777"));
    // (the restore's calls carry storage credentials and the backup key: never in the clear off
    // the mesh — the check requestAt makes, and the hold keeps the checked dial)
    checkPlain(base, [this, fn, base, method, path, body, purpose](const QString &err, bool, const QString &dial) mutable {
        if (!err.isEmpty()) {
            if (fn.isCallable() && m_engine)
                fn.call({QJSValue(err), {}, 0});
            return;
        }
        const QByteArray sent = jsonBytes(body);
        rawCall(base, dial, method, path, sent, {}, "application/json",
                [this, fn, base, dial, method, path, purpose, sent](int status, const QString &err, const QVariant &data) {
                    if (status == 409 && err == "confirm_required")
                        return beginConfirmHold(base, dial, method, path, purpose, sent, fn);
                    if (fn.isCallable() && m_engine)
                        fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), m_engine->toScriptValue(data), status});
                });
    });
}

void Backend::beginConfirmHold(const QString &base, const QString &dial, const QString &method, const QString &path,
                               const QString &purpose, const QByteArray &body, const QJSValue &callback) {
    holdConfirmed(base, dial, method, path, purpose, body, "application/json", {});
    m_confirm.callback = callback;
    emit confirmChanged(); // the dialog opens
}

void Backend::holdConfirmed(const QString &base, const QString &dial, const QString &method, const QString &path,
                            const QString &purpose, const QByteArray &body, const QString &contentType,
                            std::function<void(int, const QString &, const QVariant &)> internal) {
    m_confirmTimer.stop();
    if (m_confirm.active) // (never drop a waiting caller's answer: it hears this one replaced — and its card goes with it)
        confirmDone(0, tr("Another change is waiting for its confirmation."), {});
    m_confirm = ConfirmWait();
    m_confirm.seq = ++m_confirmSeq;
    m_confirm.active = true;
    m_confirm.base = base;
    m_confirm.dial = dial;
    m_confirm.method = method;
    m_confirm.path = path;
    m_confirm.purpose = purpose;
    m_confirm.contentType = contentType;
    m_confirm.body = body;
    m_confirm.bodyHash = QString::fromLatin1(QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex());
    m_confirm.internal = std::move(internal);
    m_confirmError.clear();
    emit confirmChanged(); // the dialog opens
}

void Backend::confirmWithSecret(const QString &secret) {
    if (!m_confirm.active || m_confirm.sent)
        return; // (the held request is already on its way: it goes up once)
    const qint64 seq = m_confirm.seq;
    rawCall(m_confirm.base, m_confirm.dial, "POST", "/auth/confirm",
            jsonBytes(QVariantMap{{"purpose", m_confirm.purpose},
                                  {"method", m_confirm.method},
                                  {"path", canonicalTarget(wireTarget(m_confirm.path))},
                                  {"body_sha256", m_confirm.bodyHash},
                                  {"secret", secret}}),
            {},
            "application/json",
            [this, seq](int, const QString &err, const QVariant &data) {
                if (m_confirm.seq != seq)
                    return; // (a newer wait replaced this one while the token was issued)
                if (err.isEmpty()) {
                    const QString id = data.toMap().value("confirmation_id").toString();
                    if (!id.isEmpty())
                        m_confirmedIds.insert(id); // (the token's row is spent even while the server still lists it pending)
                    sendConfirmed(data.toMap().value("token").toString());
                } else {
                    m_confirmError = err;
                    emit confirmChanged();
                }
            });
}

void Backend::confirmWithCard() {
    // (one card per wait: a second ask while one is being raised, or waits, would orphan the
    //  first — pending on the server with no request behind it)
    if (!m_confirm.active || m_confirm.sent || m_confirm.raising || !m_confirm.cardId.isEmpty())
        return;
    m_confirm.raising = true;
    const qint64 seq = m_confirm.seq;
    const QString base = m_confirm.base, dial = m_confirm.dial;
    rawCall(m_confirm.base, m_confirm.dial, "POST", "/auth/confirmations",
            jsonBytes(QVariantMap{{"purpose", m_confirm.purpose},
                                  {"method", m_confirm.method},
                                  {"path", canonicalTarget(wireTarget(m_confirm.path))},
                                  {"body_sha256", m_confirm.bodyHash}}),
            {},
            "application/json",
            [this, seq, base, dial](int, const QString &err, const QVariant &data) {
                const QString id = data.toMap().value("confirmation_id").toString();
                if (m_confirm.seq != seq) {
                    // (the wait was given up or replaced while the card was raised: the card
                    //  goes too, so no Owner device approves a request that will never run)
                    if (err.isEmpty() && !id.isEmpty())
                        rawCall(base, dial, "DELETE", "/auth/confirmations/" + QString::fromLatin1(QUrl::toPercentEncoding(id)), {}, {},
                                "application/json", {}, 15000);
                    return;
                }
                m_confirm.raising = false;
                if (err.isEmpty() && id.isEmpty()) { // (an answer without a card: nothing to wait on)
                    m_confirmError = tr("The server raised no confirmation to wait for.");
                    emit confirmChanged();
                    return;
                }
                if (!err.isEmpty()) {
                    m_confirmError = err;
                    emit confirmChanged();
                    return;
                }
                m_confirm.cardId = id;
                m_confirm.expiresAt = data.toMap().value("expires_at").toLongLong();
                m_confirm.approvers = data.toMap().contains("approvers_online") ? data.toMap().value("approvers_online").toInt() : -1;
                m_confirm.waited.start(); // (the wait's own clock: a card lives ten minutes)
                m_confirmTimer.start(2000); // the card waits for an Owner device: watch its state
                emit confirmChanged();
            });
}

void Backend::sendConfirmed(const QString &credential) {
    if (!m_confirm.active || credential.isEmpty() || m_confirm.sent)
        return;
    if (credential.startsWith("sbd_"))
        return runHeld(credential); // (a confirm token: the held request goes up with it, once)
    const ConfirmWait w = m_confirm; // (a copy: the reply may replace the wait while this runs)
    // (a card's answer is watched on the card itself — GET /auth/confirmations/{id}, a small
    //  request — never by re-sending the guarded request: for the server's update binary that
    //  was the whole body every two seconds. Approved: the held request goes up once, and the
    //  card runs it. The card's own route, not the list: the list is the newest 100 rows, and a
    //  busy server's pending card can fall out of it.)
    rawCall(w.base, w.dial, "GET", "/auth/confirmations/" + QString::fromLatin1(QUrl::toPercentEncoding(credential)), {}, {}, "application/json",
            [this, w, credential](int status, const QString &err, const QVariant &data) {
                if (m_confirm.seq != w.seq || m_confirm.cardId != credential || m_confirm.sent)
                    return; // (stale: a newer wait owns the dialog now, or the change already went up)
                // (no answer, or a passing one — a timeout, a mesh blip, a 502 while the server
                //  restarts: the wait goes on, on the same clock; only a definite answer ends it)
                const bool passing = status == 0 || status == 408 || status == 429 || status >= 500;
                // (the card's state is the server's word alone — a pending card past its expiry
                //  reads "expired" there: this device's clock, and another server's, say nothing)
                QString st;
                if (status >= 200 && status < 300)
                    st = data.toMap().value("status").toString();
                else if (status == 404)
                    st = "gone";
                else if (!passing)
                    return confirmDone(status, err, {}); // (a definite refusal: the server's words)
                if (st == "approved")
                    return runHeld(credential); // (answered: the held request goes up once)
                if (passing || st == "pending" || st.isEmpty()) {
                    // (the card lives ten minutes on the server: the wait ends with it, by the
                    //  time waited — a poll that hangs takes its whole timeout, so counting polls
                    //  let an unreachable server hold the dialog for over an hour)
                    if (m_confirm.waited.isValid() && m_confirm.waited.elapsed() >= m_cardWaitMs)
                        return confirmDone(0, tr("The confirmation expired."), {});
                    return void(m_confirmTimer.start(2000));
                }
                // (denied, cancelled, spent, expired or gone: the server's own words, as the send
                //  would give them; "issued" is a confirm token's record, which runs nothing)
                confirmDone(st == "denied" ? 403 : 409,
                            st == "denied"      ? tr("another Owner device denied this change")
                            : st == "cancelled" ? tr("this confirmation was cancelled")
                            : st == "used"      ? tr("this confirmation was already used")
                            : st == "issued"    ? tr("this confirmation records a confirm token, not a request another device can approve")
                            : st == "expired" || st == "gone" ? tr("this confirmation has expired")
                                                : tr("this confirmation can't run the change any more (%1)").arg(st),
                            {});
            },
            15000); // (a poll that hangs is a passing failure: the next one asks again, not ten minutes later)
}

void Backend::runHeld(const QString &credential) {
    if (!m_confirm.active || m_confirm.sent)
        return; // (once: a second credential never sends the held request again)
    m_confirm.sent = true;
    m_confirmTimer.stop();
    const ConfirmWait w = m_confirm; // (a copy: the reply may replace the wait while this runs)
    rawCall(w.base, w.dial, w.method, w.path, w.body, credential, w.contentType, [this, w](int status, const QString &err, const QVariant &data) {
        if (m_confirm.seq != w.seq)
            return; // (a stale reply: a newer wait owns the dialog now, and this change is not it)
        if (status >= 200 && status < 300) {
            // (the server answers 201/202 on created/accepted routes: the body is the change's)
            if (w.method != "GET")
                ++m_changes;
            return confirmDone(status, {}, data);
        }
        confirmDone(status, err, {});
    });
}

void Backend::confirmDone(int status, const QString &err, const QVariant &data) {
    m_confirmTimer.stop();
    const ConfirmWait w = m_confirm;
    m_confirm = ConfirmWait();
    emit confirmChanged();
    // a raised card that didn't end in its change (given up, replaced, denied, expired, a
    // refusal): it is cancelled, so no Owner device approves a request that will never run —
    // the server would otherwise keep it pending for its ten minutes
    if (!w.cardId.isEmpty() && !(status >= 200 && status < 300))
        rawCall(w.base, w.dial, "DELETE", "/auth/confirmations/" + QString::fromLatin1(QUrl::toPercentEncoding(w.cardId)), {}, {}, "application/json",
                {}, 15000);
    if (w.internal)
        w.internal(status, err, data);
    else if (w.callback.isCallable() && m_engine)
        w.callback.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), m_engine->toScriptValue(data), status});
}

void Backend::cancelConfirmWait() {
    if (!m_confirm.active)
        return;
    confirmDone(0, QStringLiteral("cancelled"), {}); // (the sentinel: the checks compare it untranslated; a raised card goes with it)
}

void Backend::request(const QString &method, const QString &path, const QVariant &body, const QJSValue &callback) {
    QJSValue fn = callback;
    call(method, path, body, [this, fn](const QString &err, const QVariant &data) mutable {
        if (!fn.isCallable() || !m_engine)
            return;
        fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), m_engine->toScriptValue(data)});
    });
}

void Backend::requestText(const QString &path, const QJSValue &callback) {
    QJSValue fn = callback;
    auto done = [this, fn](const QString &err, const QString &text) mutable {
        if (fn.isCallable() && m_engine)
            fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), QJSValue(text)});
    };
    if (QString err; !m_baseChecked || !serverOk(&err))
        return done(err.isEmpty() ? tr("Not connected") : err, {});
    switch (gate(path)) {
    case Gate::Wait:
        return void(QTimer::singleShot(100, this, [this, path, callback] { requestText(path, callback); }));
    case Gate::Refused:
        return void(QTimer::singleShot(0, this, [done]() mutable { done(refusedText(), {}); }));
    case Gate::Go:
        break;
    }
    QNetworkRequest req = serverRequest(QUrl(dialBase() + "/api/v1" + path));
    req.setTransferTimeout(60000);
    QNetworkReply *reply = m_net.get(req);
    connect(reply, &QNetworkReply::finished, this, [reply, done]() mutable {
        reply->deleteLater();
        const QByteArray body = reply->read(4 << 20);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status >= 300 || reply->error() != QNetworkReply::NoError) {
            QString err = QJsonDocument::fromJson(body).toVariant().toMap().value("error").toString();
            return done(err.isEmpty() ? reply->errorString() : err, {});
        }
        done({}, QString::fromUtf8(body));
    });
}

void Backend::fetchMedia(const QString &path, const QByteArray &range, QObject *ctx, std::function<void(int, const QByteArray &, MediaStream *)> done) {
    if (QString err; !m_baseChecked || !serverOk(&err) || !path.startsWith("/api/v1/") || gate(path.mid(7)) != Gate::Go)
        return void(QTimer::singleShot(0, ctx, [done] { done(0, {}, nullptr); }));
    QNetworkRequest req = serverRequest(QUrl(dialBase() + path));
    if (!range.isEmpty())
        req.setRawHeader("Range", range);
    QNetworkReply *reply = m_net.get(req);
    reply->setReadBufferSize(MediaStream::kLow);
    connect(ctx, &QObject::destroyed, reply, [reply] { reply->abort(); reply->deleteLater(); });
    // a minute for the headers; then no timeout, as a paused video stops reading for as long as it likes
    auto *headTimer = new QTimer(reply);
    headTimer->setSingleShot(true);
    connect(headTimer, &QTimer::timeout, reply, [reply] { if (!reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()) reply->abort(); });
    headTimer->start(60000);
    auto stream = std::make_shared<QPointer<MediaStream>>();
    auto pump = [reply, stream] {
        MediaStream *s = *stream;
        if (s && s->buffered() < 4 * MediaStream::kLow && reply->bytesAvailable() > 0)
            s->append(reply->read(4 * MediaStream::kLow - s->buffered()));
    };
    auto pending = std::make_shared<std::function<void(int, const QByteArray &, MediaStream *)>>(std::move(done));
    static const QRegularExpression asked(R"(^bytes=(\d+)-)");
    const qint64 from = asked.match(QString::fromLatin1(range)).captured(1).toLongLong();
    auto head = [reply, ctx, stream, pump, pending, from] {
        if (!*pending)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (!status && reply->isRunning())
            return;
        auto d = std::exchange(*pending, nullptr);
        if ((status != 200 && status != 206) || reply->error() != QNetworkReply::NoError)
            return d(status ? status : 502, {}, nullptr);
        qint64 start = 0, total = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        if (status == 206) { // bytes first-last/total; a part the page can't be given as asked is refused
            static const QRegularExpression re(R"(^bytes (\d+)-\d+/(\d+)$)");
            const auto m = re.match(QString::fromLatin1(reply->rawHeader("Content-Range")));
            if (!m.hasMatch() || m.captured(1).toLongLong() > from) {
                reply->abort();
                return d(502, {}, nullptr);
            }
            start = m.captured(1).toLongLong();
            total = m.captured(2).toLongLong();
        }
        auto *s = new MediaStream(start, total, ctx);
        *stream = s;
        s->wantMore = pump;
        d(status, reply->header(QNetworkRequest::ContentTypeHeader).toByteArray(), s);
        pump();
    };
    connect(reply, &QNetworkReply::metaDataChanged, ctx, head);
    connect(reply, &QNetworkReply::readyRead, ctx, [head, pump] { head(); pump(); });
    connect(reply, &QNetworkReply::finished, ctx, [reply, stream, head, pump] { // (the reply stays until ctx goes: the stream drains it)
        head();
        if (MediaStream *s = *stream) {
            const bool ok = reply->error() == QNetworkReply::NoError;
            s->wantMore = [reply, s, ok, pump] { pump(); if (!reply->bytesAvailable()) s->finish(ok); };
            s->wantMore();
        }
    });
}

void Backend::approvalDiff(const QString &itemId, const QString &commit, const QJSValue &callback) {
    QJSValue fn = callback;
    const QString path = "/inbox/" + QString::fromLatin1(QUrl::toPercentEncoding(itemId)) + "/diff";
    call("GET", path, {}, [this, fn, commit](const QString &err, const QVariant &data) mutable {
        if (!fn.isCallable() || !m_engine)
            return;
        if (!err.isEmpty())
            return void(fn.call({QJSValue(err), QJSValue(QJSValue::NullValue)}));
        const QVariantMap diff = checkStagedDiff(data, commit);
        fn.call({QJSValue(QJSValue::NullValue), m_engine->toScriptValue(diff)});
    });
}

// Only what the card shows is kept, with its types fixed; the head must be the card's commit.
QVariantMap Backend::checkStagedDiff(const QVariant &data, const QString &commit) {
    static const QRegularExpression sha("^[0-9a-f]{40}([0-9a-f]{24})?$");
    const QVariantMap in = data.toMap();
    QVariantMap out{{"repo", in.value("repo").toString()}, {"branch", in.value("branch").toString()},
                    {"base", in.value("base").toString()}, {"head", in.value("head").toString()},
                    {"truncated", in.value("truncated").toBool()}, {"error", in.value("error").toString()}};
    QVariantList commits, files;
    for (const QVariant &c : in.value("commits").toList())
        commits << c.toString();
    for (const QVariant &f : in.value("files").toList()) {
        const QVariantMap m = f.toMap();
        files << QVariantMap{{"path", m.value("path").toString()}, {"added", m.value("added").toInt()},
                             {"removed", m.value("removed").toInt()}, {"patch", m.value("patch").toString()}};
    }
    out["commits"] = commits;
    out["files"] = files;
    const QString head = out["head"].toString();
    if (!out["error"].toString().isEmpty()) {
        // the server's own reason (e.g. the approval was answered)
    } else if (!sha.match(commit).hasMatch())
        out["error"] = tr("This approval names no commit, so its changes can't be shown.");
    else if (head != commit)
        out["error"] = tr("The server's staged copy is at %1, not at the commit this approval names (%2). Deny it and ask the agent to push again.")
                           .arg(head.isEmpty() ? tr("no commit") : head.left(12), commit.left(12));
    if (!out["error"].toString().isEmpty()) { // (no diff that isn't the approval's)
        out["files"] = QVariantList{};
        out["commits"] = QVariantList{};
    }
    return out;
}

void Backend::requestStatus(const QString &method, const QString &path, const QVariant &body, const QJSValue &callback) {
    QJSValue fn = callback;
    callStatus(method, path, body, [this, fn](int status, const QString &err, const QVariant &data) mutable {
        if (!fn.isCallable() || !m_engine)
            return;
        fn.call({QJSValue(status), err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), m_engine->toScriptValue(data)});
    });
}

// ---------- the server's version, and updating it ----------

QString Backend::compareApi(int app, int appMin, const QVariant &serverApi, const QVariant &serverApiMin) {
    bool ok = false;
    const int api = serverApi.isValid() && !serverApi.isNull() ? serverApi.toInt(&ok) : 0;
    if (!ok || api <= 0) // (a server from before the levels; no level is 0 or below)
        return {};
    bool okMin = false;
    int apiMin = serverApiMin.isValid() && !serverApiMin.isNull() ? serverApiMin.toInt(&okMin) : 0;
    if (!okMin) // (a server from before the range: it serves its own level only; a present 0 is a value)
        apiMin = api;
    if (app < apiMin)
        return "app-too-old";
    if (api < appMin)
        return "server-too-old";
    if (app < api)
        return "app-older";
    if (api < app)
        return "server-older";
    return "same";
}

// The update offer: to the swbctl this app pins, when the server is older than it, never to an
// older one, and never from or to a development build ("" none, "by-hand" a build from before
// the releases, "package", "update")
QString Backend::updateOffer() const {
    const Swbctl *sw = swbctl();
    const QString pin = sw->version(), version = m_server.value("version").toString();
    bool ok = false;
    const int c = sw->lock().problem.isEmpty() && SemVer::isRelease(pin) && !SemVer::isDev(version) ? SemVer::compare(version, pin, &ok) : 0;
    if (!ok || c >= 0) // (a server above the pin, or at it: nothing to offer)
        return {};
    // a build from before the releases (0.1.0.r900.g…) takes no swbctl upload: updated once on
    // its computer, then the app updates it
    static const QRegularExpression legacy("^\\d+\\.\\d+\\.\\d+\\.r\\d+\\.g");
    if (legacy.match(version).hasMatch())
        return "by-hand";
    return m_server.value("updatable").toBool() ? "update" : "package";
}

QString Backend::serverUpdate() const {
    if (m_server.isEmpty())
        return {};
    const QString levels = compareApi(clientApi, m_clientApiMin, m_server.value("api"), m_server.value("api_min"));
    if (levels == "app-too-old" || levels == "server-too-old")
        return levels; // (blocking; Update server there when canUpdateServer)
    const QString offer = updateOffer();
    if (!offer.isEmpty())
        return offer;
    return levels == "app-older" ? levels : QString();
}

bool Backend::canUpdateServer() const {
    return !m_server.isEmpty() && serverUpdate() != "app-too-old" && updateOffer() == "update";
}

Swbctl *Backend::swbctl() const { return m_swbctl ? m_swbctl.data() : Swbctl::shared(); }

void Backend::tooOld() {
    if (m_tooOldAsked)
        return;
    m_tooOldAsked = true;
    loadServer();
}

bool Backend::blocked() const {
    const QString u = serverUpdate();
    return u == "app-too-old" || u == "server-too-old";
}

void Backend::askWhoamiAgain() {
    if (blocked() || m_streamHeld)
        whoamiAgain();
}

void Backend::whoamiAgain() {
    if (m_baseChecked)
        return loadServer();
    // (the connection dropped and the address is an http name or mesh IP: checked again first,
    // as refresh() does; refresh() itself would load everything)
    checkPlain(m_base, [this](const QString &err, bool, const QString &dial) {
        if (!err.isEmpty()) { // (and again in a moment: DNS may come back, or the network)
            setError(err);
            m_reconnect.start();
            return;
        }
        setDial(dial);
        m_baseChecked = true;
        loadServer();
    });
}

void Backend::holdStream(const QString &why) {
    if (!why.isEmpty())
        setError(why);
    // no reconnecting every 1.5 s: /whoami says (once) which side to update, and while it says
    // the two fit, the stream waits for its answer to change
    m_streamHeld = true;
    m_whoamiPoll.start();
    syncOperator(); // (its stream waits with the chats')
}

Backend::Gate Backend::gate(const QString &path) const {
    const bool levels = path == "/whoami" || path == "/health";
    if (levels)
        return Gate::Go;
    if (m_server.isEmpty() && m_whoamiAsking > 0)
        return Gate::Wait; // (the first /whoami first)
    if (blocked() && !path.startsWith("/server/"))
        return Gate::Refused;
    return Gate::Go;
}

QString Backend::refusedText() {
    return tr("Not sent: this app and the server can't work together until one of them is updated.");
}

void Backend::loadServer() {
    loadServerThen({});
}

void Backend::loadServerThen(std::function<void()> then) {
    ++m_whoamiAsking;
    call("GET", "/whoami", {}, [this, then](const QString &err, const QVariant &data) {
        --m_whoamiAsking;
        const bool wasBlocked = blocked();
        bool changed = false;
        if (err.isEmpty()) {
            const QVariantMap w = data.toMap();
            // what says which versions meet (not `network`, which may change on its own)
            for (const char *k : {"version", "api", "api_min", "build", "arch", "updatable"})
                changed = changed || w.value(k) != m_server.value(k);
            const bool usageBefore = chatUsageSupported();
            m_server = w;
            // device auth: what this server needs of this app (switchboard-core:
            // client-contract.md, "Device auth"). A server that doesn't check devices has no
            // such key, and everything stays as it was
            if (w.contains("security")) {
                const QVariantMap sec = w.value("security").toMap();
                if (sec != m_security) {
                    m_security = sec;
                    emit securityChanged();
                }
                // (this app's own device as the server holds it now — its scope, name and caps
                //  follow an Owner's re-scope at the next /whoami, not only a new pairing. A
                //  server that doesn't say leaves the record as pairing gave it.)
                if (sec.contains("device"))
                    applyDeviceInfo(sec.value("device").toMap());
            } else if (!m_security.isEmpty()) {
                // (the server answers no security at all — a legacy server, or one restored
                //  without its device state: this app's security is stale, and with it the
                //  gate. Old behaviour: everything as before)
                m_security.clear();
                emit securityChanged();
            }
            applySecurity();
            m_netBlocked = blocked();
            emit serverChanged();
            if (!usageBefore)
                loadChatUsage(); // (updated with the panel open)
        }
        if (blocked()) {
            closeStream(); // (it would only be refused)
            if (err.isEmpty()) {
                // the server answered: reachable, and the block says the rest (not a 426's text,
                // nor "not reachable" in Server settings over it) (Android's 55b7584). Unanswered
                // (down), callStatus said so and m_reconnect asks again (whoamiAgain)
                m_reconnect.stop();
                setConnected(true);
                setError({});
            }
            m_whoamiPoll.start();
            return;
        }
        if (changed)
            m_tooOldAsked = false; // (a new answer that fits: a later 426 asks again)
        if (wasBlocked) { // the two work together again: everything again, then the stream
            m_streamHeld = false;
            m_whoamiPoll.stop();
            loadAll(); // (/whoami was just answered)
            return;
        }
        if (then)
            then();
        if (m_streamHeld && changed) {
            m_streamHeld = false;
            m_whoamiPoll.stop();
            m_reconnect.start();
        } else if (m_streamHeld) {
            m_whoamiPoll.start();
        } else {
            m_whoamiPoll.stop();
        }
    });
}

void Backend::upload(const QString &path, QIODevice *body, std::function<void(const QString &, const QString &)> done) {
    if (QString err; !serverOk(&err)) {
        delete body;
        return done(err, {});
    }
    QNetworkRequest req = serverRequest(QUrl(dialBase() + "/api/v1" + path));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
    req.setTransferTimeout(600000);
    QNetworkReply *reply = m_net.put(req, body);
    body->setParent(reply);
    const QString sentToken = m_device.token; // (which token this upload carries: a 401's answer to an older one is stale)
    connect(reply, &QNetworkReply::finished, this, [this, reply, body, path, done, sentToken] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString err, code;
        const QVariantMap m = QJsonDocument::fromJson(reply->read(1 << 20)).toVariant().toMap();
        if (status < 200 || status >= 300) {
            err = m.value("error").toString();
            code = m.value("code").toString();
            if (err.isEmpty())
                err = reply->errorString();
            if (status == 401) // (the device check's refusal: the gate and the token, as every request's)
                deviceRefused(err, true, m_base, sentToken);
        }
        // an update's uploads are staging (the install is confirmed); a server from before
        // update_one_confirm holds each one, and the dialog answers for it — bound to the file itself
        if (status == 409 && err == "confirm_required") {
            // (such a server takes three cards — binary, signature, install: the Owner's list
            // says which is which, not three identical "Update the server")
            QString purpose = tr("Update the server");
            if (path.endsWith("/swbctl.sig"))
                purpose = tr("Update the server: the binary's signature");
            else if (path.endsWith("/swbctl"))
                purpose = tr("Update the server: the binary");
            body->seek(0);
            const QByteArray bytes = body->readAll();
            holdConfirmed(m_base, dialBase(), "PUT", path, purpose, bytes, "application/octet-stream",
                          [done](int, const QString &e, const QVariant &data) {
                              done(e, data.toMap().value("code").toString());
                          });
            return;
        }
        done(err, code);
    });
}

void Backend::waitForServer(const QString &version, const QString &was, int tries, std::function<void(const QString &)> done) {
    QTimer::singleShot(m_waitMs, this, [this, version, was, tries, done] {
        QNetworkRequest req = serverRequest(QUrl(dialBase() + "/api/v1/health"));
        req.setTransferTimeout(3000);
        if (QString err; !serverOk(&err)) {
            if (tries <= 0)
                return done(err);
            return waitForServer(version, was, tries - 1, done);
        }
        QNetworkReply *reply = m_net.get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, version, was, tries, done] {
            reply->deleteLater();
            const QString got = QJsonDocument::fromJson(reply->read(1 << 20)).toVariant().toMap().value("version").toString();
            if (reply->error() == QNetworkReply::NoError && (version.isEmpty() || got == version))
                return done({});
            if (tries <= 1) {
                if (reply->error() == QNetworkReply::NoError && !was.isEmpty() && got == was)
                    return done(tr("The server still runs %1: the update didn't take. On it: journalctl --user -u switchboard").arg(was));
                return done(tr("The server didn't come back in time. On it: journalctl --user -u switchboard"));
            }
            waitForServer(version, was, tries - 1, done);
        });
    });
}

// What the server's refusal of an update means, in the app's words: by its code
// (switchboard-core: internal/api/update.go, rest-api.md "Refusal codes"); a server from before the codes by its
// words. A code this app doesn't know gets a general sentence, never the server's text.
static QString updateRefusal(const QString &err, const QString &code, const QString &serverVersion, const QString &pin) {
    const QString log = Backend::tr("look at its log on the server: journalctl --user -u switchboard");
    const QString kind = !code.isEmpty() ? code
                       : err.contains("hasn't proven itself yet") ? QStringLiteral("trial_open")
                       : err.contains("older than this server") ? QStringLiteral("older_than_server")
                       : err.contains("can't be ordered") ? QStringLiteral("unordered_version")
                                                           : QString();
    if (kind == "trial_open")
        return Backend::tr("The server's last update hasn't proven itself yet: it hasn't answered since it was installed. Wait a minute and try again; "
                           "if it stays like this, %1").arg(log);
    if (kind == "older_than_server")
        return Backend::tr("The server runs a newer release (%1) than the one this app installs (%2), and a server never goes back to an older "
                           "release through the app. Update this app instead.").arg(serverVersion, pin);
    if (kind == "unordered_version")
        return Backend::tr("The server's version (%1) is from before Switchboard's releases, so it takes no update through the app: "
                           "update it on its computer (see the docs: Update the server and app).").arg(serverVersion);
    if (kind == "untrusted_key")
        return Backend::tr("The server doesn't trust the key Switchboard %1 is signed with, so it didn't install it: update the server on its computer "
                           "(see the docs: Update the server and app).").arg(pin);
    if (kind == "unsigned" || kind == "bad_sig" || kind == "bad_manifest" || kind == "manifest_mismatch" || kind == "version_mismatch")
        return Backend::tr("The server checked Switchboard %1 against its signature and refused it, so nothing was installed. Try again; if it keeps "
                           "refusing, update the server on its computer.").arg(pin);
    if (kind == "doesnt_run")
        return Backend::tr("Switchboard %1 doesn't run on the server, so nothing was installed. Try again; if it keeps failing, %2").arg(pin, log);
    if (kind == "package")
        return Backend::tr("A package installed this server: update the package on the server, then restart it.");
    if (kind == "app_older" || (code.isEmpty() && err.contains("this app is older than the server")))
        return Backend::tr("The server is newer than this app: update the app.");
    if (kind == "not_restartable")
        return Backend::tr("This server can't restart itself into an update: update it on its computer.");
    if (!code.isEmpty())
        return Backend::tr("The server refused the update. Try again; if it keeps refusing, %1").arg(log);
    return err;
}

void Backend::updateServer(const QJSValue &callback) {
    QJSValue fn = callback;
    if (m_updateRunning) {
        if (fn.isCallable() && m_engine)
            fn.call({QJSValue(tr("An update of the server is under way already."))});
        return;
    }
    m_updateRunning = true;
    auto finish = [this, fn](const QString &err) mutable {
        m_updateRunning = false;
        setStoppable(false);
        setUpdating({});
        loadServer();
        if (fn.isCallable() && m_engine)
            fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err)});
    };
    const QString arch = m_server.value("arch").toString();
    if (arch != "amd64" && arch != "arm64")
        return finish(tr("The server says its CPU is %1: there is no Switchboard release for it.").arg(arch.isEmpty() ? tr("unknown") : arch));
    Swbctl *sw = swbctl();
    const QString pin = sw->version(), was = m_server.value("version").toString();
    setUpdating(tr("Getting Switchboard's tools…"));
    setStoppable(true);
    sw->ensure([this, sw, arch, pin, was, finish](const QString &err) mutable {
        if (!err.isEmpty())
            return finish(err);
        if (!m_stoppable)
            return finish(tr("Stopped."));
        // the release for the server's CPU, checked against its signed manifest by swbctl: itself
        // when the CPU is this computer's, else a verified download (into ~/.cache/switchboard)
        setUpdating(tr("Getting Switchboard %1 for the server…").arg(pin));
        SwbctlRun *run = sw->run({"release", "fetch", "--arch", arch, "--version", pin, "--json"}, 30 * 60000, 2 * 60000, this);
        m_work = run;
        auto said = std::make_shared<QVariantMap>();
        connect(run, &SwbctlRun::event, this, [this, said, pin](const QJsonObject &e) {
            const QString type = e.value("type").toString();
            if (type == "progress" && e.value("total").toDouble() > 0 && m_stoppable)
                setUpdating(tr("Downloading Switchboard %1 for the server: %2 of %3 MB")
                                .arg(pin).arg(e.value("done").toDouble() / 1048576.0, 0, 'f', 1).arg(e.value("total").toDouble() / 1048576.0, 0, 'f', 1));
            else if (type == "result")
                *said = e.toVariantMap();
            else if (type == "error")
                (*said)["error"] = e.value("message").toString(tr("it stopped"));
            else if (type == "done")
                (*said)["done"] = true;
        });
        connect(run, &SwbctlRun::over, this, [this, sw, run, said, arch, pin, was, finish](int code, const QString &error) mutable {
            const QString binary = said->value("binary").toString(), sig = said->value("update_sig").toString();
            QString why = !error.isEmpty() ? error : said->value("error").toString();
            if (why.isEmpty() && (code != 0 || binary.isEmpty() || !said->value("done").toBool())) {
                why = run->stderrTail().right(300);
                if (why.isEmpty())
                    why = tr("swbctl exited with %1 without the release").arg(code);
            }
            if (!why.isEmpty())
                return finish(error == tr("Stopped.") ? error : tr("Couldn't get Switchboard %1 for the server: %2").arg(pin, why));
            if (said->value("version").toString() != pin)
                return finish(tr("swbctl fetched %1, not %2.").arg(said->value("version").toString(), pin));
            setStoppable(false); // (from here on it goes to the server)
            // The pinned release's own file for the server's CPU, opened once: its size and
            // SHA-256 are the lock's, and the bytes checked are the bytes uploaded; its signature
            // names that very file (the server checks the signature itself).
            auto *bin = new QFile(binary);
            if (!bin->open(QIODevice::ReadOnly)) {
                delete bin;
                return finish(tr("Can't read %1.").arg(binary));
            }
            // (~46 MB: hashed off the UI thread; the same open file is then uploaded)
            sha256OffThread(bin, this, [this, sw, bin, binary, sig, arch, pin, was, finish](const QByteArray &sum) mutable {
                QByteArray sigBytes, binSum;
                if (sw->pinned()) {
                    const auto a = sw->lock().assets.constFind("swbctl-linux-" + arch);
                    if (a == sw->lock().assets.constEnd()) {
                        delete bin;
                        return finish(tr("This app pins no Switchboard %1 for the server's CPU (%2).").arg(pin, arch));
                    }
                    if (sum.isEmpty() || bin->size() != a->size || sum != a->sha256) {
                        delete bin;
                        return finish(tr("The Switchboard %1 swbctl fetched for the server isn't the file this app pins (its SHA-256 or size differs): nothing was uploaded.").arg(pin));
                    }
                    binSum = a->sha256;
                    QFile f(sig);
                    QByteArray manifest, line;
                    if (sig.isEmpty() || !f.open(QIODevice::ReadOnly) || !Swbctl::parseUpdateSig(sigBytes = f.read((1 << 20) + 1), &manifest, &line) ||
                        !Swbctl::checkManifest(manifest, line, sw->lock(), "swbctl-linux-" + arch).isEmpty()) {
                        delete bin;
                        return finish(tr("The signature of Switchboard %1 swbctl fetched for the server doesn't name the file this app pins: nothing was uploaded.").arg(pin));
                    }
                } else if (sum.isEmpty()) { // (SB_SWBCTL, development: as it fetched it)
                    delete bin;
                    return finish(tr("Can't read %1.").arg(binary));
                } else if (binSum = sum; !sig.isEmpty()) {
                    QFile f(sig);
                    if (!f.open(QIODevice::ReadOnly)) {
                        delete bin;
                        return finish(tr("Can't read %1.").arg(sig));
                    }
                    sigBytes = f.read((1 << 20) + 1);
                }
                setUpdating(tr("Uploading the new version…"));
                // the binary, then its release's manifest and signature: a release server installs
                // only a signed release, and checks it before it runs anything
                upload("/server/update/swbctl", bin, [this, sigBytes, binSum, pin, was, finish](const QString &err, const QString &code) mutable {
                    if (!err.isEmpty())
                        return finish(updateRefusal(err, code, was, pin));
                    auto post = [this, pin, was, finish, body = serverUpdateBody(pin, binSum, sigBytes)]() mutable {
                        setUpdating(tr("Installing it…"));
                        auto install = [this, pin, was, finish](const QString &err, const QVariant &data) mutable {
                            if (!err.isEmpty())
                                return finish(updateRefusal(err, data.toMap().value("code").toString(), was, pin));
                            setUpdating(tr("Restarting the server…"));
                            waitForServer(pin, was, m_waitTries, finish);
                        };
                        // owner+confirm, the update's one confirmation (its body names the uploads'
                        // SHA-256s): when the server holds it, the confirmation dialog answers for it
                        callKeyed("POST", "/server/update", body, "confirm_required",
                                  [this, install, pin](int status, const QString &err, const QVariant &data, const QByteArray &sent) mutable {
                                      if (status == 409 && err == "confirm_required")
                                          return holdConfirmed(m_base, dialBase(), "POST", "/server/update", tr("Update the server to Switchboard %1").arg(pin), sent,
                                                               "application/json",
                                                               [install](int, const QString &e, const QVariant &d) mutable { install(e, d); });
                                      install(err, data);
                                  });
                    };
                    if (sigBytes.isEmpty()) // (none for a development build: only a development server takes it)
                        return post();
                    auto *buf = new QBuffer;
                    buf->setData(sigBytes);
                    buf->open(QIODevice::ReadOnly);
                    upload("/server/update/swbctl.sig", buf, [was, pin, post, finish](const QString &err, const QString &code) mutable {
                        if (!err.isEmpty())
                            return finish(updateRefusal(err, code, was, pin));
                        post();
                    });
                });
            });
        });
        run->start();
        run->closeInput();
    });
}

// ---------- loading ----------

void Backend::refresh() {
    if (!m_baseChecked) { // a saved http name must still be a mesh one before anything goes there
        checkPlain(m_base, [this](const QString &err, bool, const QString &dial) {
            if (!err.isEmpty()) { // (and again in a moment: DNS may come back, or the network)
                setError(err);
                m_reconnect.start();
                return;
            }
            setDial(dial);
            m_baseChecked = true;
            refresh();
        });
        return;
    }
    // /whoami first (it answers even an app the server no longer serves): while the two can't
    // work together nothing else is asked, and its changing reloads everything
    loadServerThen([this] { loadAll(); });
}

// The projects, then `then`. An answer a `project` event overtook may miss what it said (a
// rename, a delete): it's asked for again. One asked for before the list shown is dropped.
void Backend::loadProjects(std::function<void()> then) {
    call("GET", "/projects", {}, [this, then, asked = m_projectMoves, n = ++m_projectAsks](const QString &err, const QVariant &data) {
        if (!err.isEmpty() && n < m_projectShown)
            return;
        if (!err.isEmpty()) { // (the per-project views say so instead of waiting for a list that never came)
            m_projectsFailed = true;
            emit projectsChanged();
            return;
        }
        if (asked != m_projectMoves)
            return loadProjects(then);
        if (n < m_projectShown)
            return then();
        m_projectShown = n;
        m_projects = data.toList();
        m_projectsLoaded = true;
        m_projectsFailed = false;
        emit projectsChanged();
        scheduleTree();
        then();
    });
}

void Backend::loadAll() {
    if (!m_stream && !m_streamStarting) // (first in line: the chats wait for no settings list)
        startStream();
    loadProjects([this] {
        if (m_projectId.isEmpty() && !m_projects.isEmpty()) {
            // the project open when the app last closed, while the server still has it; else the newest
            const QString last = QSettings().value("project/last").toString();
            const bool known = std::any_of(m_projects.cbegin(), m_projects.cend(), [&](const QVariant &p) { return p.toMap().value("id") == last; });
            const QString pick = known && !last.isEmpty() ? last : newestProject(m_projects).value("id").toString();
            if (!pick.isEmpty()) {
                m_autoSelecting = true;
                selectProject(pick);
                m_autoSelecting = false;
            }
        }
    });
    loadUploadLimits();
    loadModels();
    loadMachines();
    loadBackup();
    loadInbox();
    loadConnections();
    loadMcpServers();
    loadAutomations();
    loadFeed();
    if (ownerSurface())
        loadPulls(); // (the open project's: a missed pulls event isn't replayed)
    loadTimers(); // (the open chat's: selectThread doesn't reload the chat that's open)
}

// GET /threads/{id}'s "start" onto a chat: set (unless a newer step came meanwhile), or
// gone when it isn't starting.
void Backend::applyStart(QVariantMap &thread, const QVariantMap &start) {
    if (start.value("phase").toString().isEmpty()) {
        if (thread.value("status") != "starting")
            thread.remove("start"); // (a start's end comes with its status: a GET asked before it began says nothing)
    } else if (!olderStart(start, thread.value("start").toMap()))
        thread.insert("start", startWithOffset(start));
}

// The open chat's start step again, after the stream was down (ephemeral steps aren't replayed).
void Backend::refreshStart() {
    const QString id = m_threadId;
    if (id.isEmpty() || m_threads.value(id).toMap().value("status") != "starting")
        return;
    call("GET", "/threads/" + id, {}, [this, id](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || !m_threads.contains(id))
            return;
        QVariantMap t = m_threads.value(id).toMap();
        applyStart(t, data.toMap().value("start").toMap());
        m_threads.insert(id, t);
        if (id == m_threadId)
            emit threadChanged();
    });
}

// One live stream for all projects (the sidebar shows every project's agents). The first
// time: note the newest event, load the chats, then stream from that event, so the replay
// applies on top of the snapshot in order. After that a reconnect resumes where it stopped.
void Backend::startStream() {
    if (blocked() || m_streamHeld)
        return; // (/whoami changing starts it again)
    if (m_lastEventId > 0) {
        openStream();
        refreshStart(); // (steps aren't replayed: the open chat's, if it's still starting)
        return;
    }
    m_streamStarting = true;
    callStatus("GET", "/last_event", {}, [this](int status, const QString &err, const QVariant &data) {
        if (!err.isEmpty()) {
            m_streamStarting = false;
            if (status == 426) // (as the stream's own 426: held until /whoami changes)
                return holdStream(err);
            if (status == 0) // (no answer at all)
                setConnected(false);
            m_reconnect.start();
            return;
        }
        const qint64 last = data.toMap().value("id").toLongLong();
        loadThreads([this, last](bool ok, int status) {
            m_streamStarting = false;
            if (!ok && status == 426)
                return holdStream({});
            if (!ok) {
                m_reconnect.start();
                return;
            }
            m_lastEventId = std::max(m_lastEventId, last);
            openStream();
        });
    });
}

// Spawns the agent limit refused, still pending, of every project (the sidebar lists them
// under the project's agents). One load at a time, one more after. An older server without
// the list answers 404: nothing to show.
void Backend::loadPendingSpawns() {
    if (m_pendingLoading) {
        m_pendingAgain = true;
        return;
    }
    m_pendingLoading = true;
    call("GET", "/pending-spawns", {}, [this](const QString &err, const QVariant &data) {
        m_pendingLoading = false;
        if (err.isEmpty() && data.toList() != m_pendingSpawns) {
            m_pendingSpawns = data.toList();
            emit pendingSpawnsChanged();
            scheduleTree();
        }
        if (m_pendingAgain) {
            m_pendingAgain = false;
            loadPendingSpawns();
        }
    });
}

// The user drops a pending spawn: its row goes at once, then the list is read again (a
// refusal brings it back; one started or dropped meanwhile is gone either way).
void Backend::dropPendingSpawn(const QString &id) {
    for (int i = 0; i < m_pendingSpawns.size(); ++i)
        if (m_pendingSpawns[i].toMap().value("id") == id) {
            m_pendingSpawns.removeAt(i);
            emit pendingSpawnsChanged();
            scheduleTree();
            break;
        }
    callStatus("DELETE", "/pending-spawns/" + id, {}, [this](int status, const QString &err, const QVariant &) {
        if (!err.isEmpty() && status != 404)
            emit toast(err);
        loadPendingSpawns();
    });
}

// The pool changes often (every machine's sign of life); one load at a time, one more after.
void Backend::loadMachines() {
    if (!ownerSurface()) // (an Owner's list, as the MCP servers and the backup: a Device is refused them)
        return;
    loadShared("/machines", [this](const QString &err, const QVariant &data) {
        if (!ownerSurface()) // (demoted meanwhile)
            return;
        bool changed = false;
        if (err.isEmpty()) {
            if (!m_machinesLoaded) {
                m_machinesLoaded = true;
                changed = true;
            }
            if (data.toList() != m_machines) {
                m_machines = data.toList();
                changed = true;
            }
        }
        if (changed)
            emit machinesChanged();
        // chat resources: read whole once the server shows it has them (then kept by events)
        if (err.isEmpty() && !m_resLoaded && resourcesSupported()) {
            loadResources();
            loadChatResources(m_threadId, m_threads.value(m_threadId).toMap().value("kind") == "orchestrator");
        }
    });
}

QString Backend::chatLabel(const QString &threadId) const {
    const QVariantMap t = m_threads.value(threadId).toMap();
    QString title = t.value("title").toString();
    if (title.isEmpty())
        title = t.value("role").toString();
    if (title.isEmpty())
        title = tr("a chat");
    for (const auto &p : m_projects) {
        const QString project = p.toMap().value("name").toString();
        if (p.toMap().value("id") == t.value("project_id"))
            return title == project ? project : tr("%1, %2").arg(title, project); // the main chat is named after it
    }
    return title;
}

QString Backend::chatTitle(const QString &threadId) const {
    const QVariantMap t = m_threads.value(threadId).toMap();
    return t.value("title").toString().isEmpty() ? t.value("role").toString() : t.value("title").toString();
}

QHash<QString, QString> Backend::chatTitles() const {
    QHash<QString, QString> out;
    out.reserve(m_threads.size());
    for (auto it = m_threads.cbegin(); it != m_threads.cend(); ++it) {
        const QString title = it.value().toMap().value("title").toString().simplified();
        const QString role = it.value().toMap().value("role").toString();
        // an untitled agent by its role, as its card names it ("Agent", "Agent · reviewer")
        out.insert(it.key(), !title.isEmpty()                                     ? title
                             : role.isEmpty() || role == "agent" || role == "helper" ? tr("Agent")
                                                                                  : tr("Agent · %1").arg(role));
    }
    return out;
}

QString Backend::rootChat(const QString &threadId) const {
    QString cur = threadId;
    for (int depth = 0; depth < 64; ++depth) { // (a cycle can't hang it)
        const QString parent = m_threads.value(cur).toMap().value("parent_id").toString();
        if (parent.isEmpty() || !m_threads.contains(parent))
            return cur;
        cur = parent;
    }
    return cur;
}

bool Backend::isUnder(const QString &threadId, const QString &ancestor) const {
    QString cur = threadId;
    for (int depth = 0; depth < 64 && !cur.isEmpty(); ++depth) { // (a cycle can't hang it)
        if (cur == ancestor)
            return true;
        cur = m_threads.value(cur).toMap().value("parent_id").toString();
    }
    return false;
}

int Backend::openPulls() const {
    int n = 0;
    for (const auto &v : m_pulls)
        n += v.toMap().value("state").toString() == "open";
    return n;
}

void Backend::loadPulls(bool refresh) {
    if (m_projectId.isEmpty())
        return;
    if (m_pullsLoading) { // (one at a time: an older answer can't overwrite a newer one)
        m_pullsAgain = true;
        m_pullsRefresh |= refresh;
        return;
    }
    m_pullsLoading = true;
    emit pullsLoadingChanged();
    const QString pid = m_projectId;
    // refresh: the server reads each open request from GitHub/GitLab first (the Reload button)
    call("GET", "/projects/" + pid + "/pulls" + (refresh ? "?refresh=1" : ""), {}, [this, pid](const QString &err, const QVariant &data) {
        m_pullsLoading = false;
        emit pullsLoadingChanged();
        if (err.isEmpty() && pid == m_projectId) {
            m_pulls = data.toList();
            emit pullsChanged();
        } else if (!err.isEmpty()) {
            emit toast(err);
        }
        if (m_pullsAgain || pid != m_projectId) {
            const bool again = m_pullsRefresh;
            m_pullsAgain = m_pullsRefresh = false;
            loadPulls(again);
        }
    });
}

void Backend::loadTimers() {
    const int gen = ++m_timersGen;
    if (m_threadId.isEmpty())
        return;
    call("GET", "/threads/" + m_threadId + "/timers", {}, [this, gen](const QString &err, const QVariant &data) {
        if (gen != m_timersGen || !err.isEmpty()) // (a server without timers answers 404: none to show)
            return;
        const QVariantList list = data.toList();
        if (list != m_timers) {
            m_timers = list;
            emit timersChanged();
        }
    });
}

QString Backend::machineName(const QString &machineId) const {
    if (machineId.isEmpty() || machineId == "local")
        return {};
    for (const auto &m : m_machines)
        if (m.toMap().value("id").toString() == machineId)
            return m.toMap().value("name").toString();
    return machineId;
}

// A list that came back the same is no change: the views showing it stay as they are.
void Backend::loadModels(bool fresh) {
    loadShared("/models", [this](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || data.typeId() != QMetaType::QVariantList || (m_modelsLoaded && data.toList() == m_models))
            return;
        m_models = data.toList();
        m_modelsLoaded = true;
        emit modelsChanged();
    }, fresh ? QStringLiteral("?fresh=1") : QString());
    loadShared("/providers", [this](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || data.typeId() != QMetaType::QVariantList || data.toList() == m_providers)
            return;
        m_providers = data.toList();
        emit modelsChanged();
    });
}

// One load at a time, one more after: two answers landing out of order would leave a
// question that was closed meanwhile.
void Backend::loadInbox() {
    loadShared("/inbox", [this](const QString &err, const QVariant &data) {
        if (err.isEmpty()) {
            m_inbox = data.toList();
            m_inboxKnown = m_inboxKnown || m_loads["/inbox"].sentAt >= m_inboxStale;
            m_unlisted.removeIf([sentAt = m_loads["/inbox"].sentAt](const auto &i) { return i.value() <= sentAt; });
            m_inbox.removeIf([this, sentAt = m_loads["/inbox"].sentAt](const QVariant &i) { return settledSince(i.toMap().value("id").toString(), sentAt); });
            emit inboxChanged();
        }
    });
}

// (what shows the cards reads them as it opens)
void Backend::readWorkSoon() {
    if (m_workReadAfter >= 0 && !m_workTimer.isActive())
        m_workTimer.start(m_workReadAfter);
}

// The cards are the open coordinator's; while one of its agents' chats is open they stay for
// the way back.
void Backend::loadWork() {
    m_workTimer.stop();
    const QVariantMap t = thread();
    const QString owner = t.value("project_id").toString();
    const bool here = owner.isEmpty() || owner == m_projectId; // (not: another project was picked, its chat not open yet)
    if (here && t.value("kind").toString() == "orchestrator" && t.value("parent_id").toString().isEmpty() && m_threadId != m_workChat) {
        m_workChat = m_threadId;
        m_workError.clear();
        if (!m_workView.isEmpty()) {
            m_workView.clear();
            emit workChanged();
        }
    }
    if (!workSupported() || m_workChat.isEmpty() || m_projectId.isEmpty())
        return;
    if (m_workLoading) {
        m_workAgain = true;
        return;
    }
    m_workLoading = true;
    const QString chat = m_workChat;
    call("GET", "/projects/" + m_projectId + "/work?chat=" + chat, {}, [this, chat, sentAt = m_changes](const QString &err, const QVariant &data) {
        m_workLoading = false;
        if (chat == m_workChat) {
            m_workError = err; // (what was read before stays on screen)
            if (err.isEmpty()) {
                m_workView = data.toMap();
                dropSettled(m_workView, "cards", sentAt);
            }
            emit workChanged();
        }
        if (m_workAgain || chat != m_workChat) {
            m_workAgain = false;
            loadWork();
        }
    });
}

void Backend::markWorkSeen(const QVariantList &cards) {
    if (cards.isEmpty() || m_workChat.isEmpty())
        return;
    call("POST", "/projects/" + m_projectId + "/work/seen", QVariantMap{{"chat", m_workChat}, {"cards", cards}}, [this](const QString &err, const QVariant &) {
        if (!err.isEmpty())
            emit toast(err);
        loadWork();
    });
}

// The feed: one page of the scope's items, newest content first; events patch it from then on.
void Backend::loadFeed(const QString &project) {
    if (!feedSupported()) // (an older server has no /feed: no card, and nothing asked)
        return;
    m_feedProject = project;
    const QString path = "/feed?limit=50" + (project.isEmpty() ? QString() : "&project=" + QString::fromLatin1(QUrl::toPercentEncoding(project)));
    call("GET", path, {}, [this, project, asked = m_feedMoves](const QString &err, const QVariant &data) {
        if (project != m_feedProject) // (a newer scope was asked for meanwhile)
            return;
        if (err.isEmpty() && asked != m_feedMoves) // (an item's event overtook it)
            return loadFeed(project);
        m_feedError = err;
        if (err.isEmpty()) {
            const QVariantMap m = data.toMap();
            m_feed = m.value("items").toList();
            m_feedNext = m.value("next").toString();
            m_feedUnread = m.value("unread").toInt();
            m_feedLoaded = true;
        }
        emit feedChanged();
    });
}

void Backend::loadMoreFeed() {
    const QString before = m_feedNext;
    if (before.isEmpty() || m_feedMore || !feedSupported())
        return;
    m_feedMore = true;
    const QString project = m_feedProject;
    const QString path = "/feed?limit=50&before=" + QString::fromLatin1(QUrl::toPercentEncoding(before))
        + (project.isEmpty() ? QString() : "&project=" + QString::fromLatin1(QUrl::toPercentEncoding(project)));
    call("GET", path, {}, [this, before, project](const QString &err, const QVariant &data) {
        m_feedMore = false;
        if (!err.isEmpty()) {
            emit toast(err);
            return;
        }
        if (before != m_feedNext || project != m_feedProject) // (the first page reloaded meanwhile)
            return;
        const QVariantMap m = data.toMap();
        for (const auto &v : m.value("items").toList())
            m_feed.append(v);
        m_feedNext = m.value("next").toString();
        emit feedChanged();
    });
}

void Backend::patchFeed(const QString &id, const QVariantMap &fields) {
    call("PATCH", "/feed/" + QString::fromLatin1(QUrl::toPercentEncoding(id)), fields, [this](const QString &err, const QVariant &data) {
        if (!err.isEmpty()) {
            emit toast(err);
            return;
        }
        applyFeedEvent(QVariantMap{{"item", data}}); // (the event brings the same; applying it twice is harmless)
    });
}

void Backend::feedReadAll(const QString &project) {
    call("POST", "/feed/read-all", QVariantMap{{"project", project}}, [this](const QString &err, const QVariant &) {
        if (!err.isEmpty()) {
            emit toast(err);
            return;
        }
        loadFeed(m_feedProject);
    });
}

// One item changed: dismissed ones leave, others move to the top (their content is newest).
void Backend::applyFeedEvent(const QVariantMap &p) {
    if (!feedSupported())
        return;
    if (p.value("read_all").toBool()) { // many at once: the page is the truth
        loadFeed(m_feedProject);
        return;
    }
    const QVariantMap item = p.value("item").toMap();
    const QString id = item.value("id").toString();
    if (id.isEmpty())
        return;
    if (!m_feedProject.isEmpty() && item.value("project_id").toString() != m_feedProject)
        return; // (not in this page: the card shows one project)
    ++m_feedMoves;
    bool had = false;
    int wasUnread = 0;
    for (int i = 0; i < m_feed.size(); ++i) {
        if (m_feed[i].toMap().value("id").toString() != id)
            continue;
        if (item.value("rev").toInt() < m_feed[i].toMap().value("rev").toInt())
            return; // (a late event, older than what the page shows)
        const QVariantMap old = m_feed[i].toMap();
        wasUnread = (old.value("read").toBool() || old.value("dismissed").toBool()) ? 0 : 1;
        had = true;
        m_feed.removeAt(i);
        break;
    }
    // the card's "N new" is the server's count over every page, so one item's read or dismiss
    // moves it by one and a new unread item adds one (the loaded page is only one of them)
    const int nowUnread = (item.value("read").toBool() || item.value("dismissed").toBool()) ? 0 : 1;
    m_feedUnread = qMax(0, m_feedUnread + nowUnread - (had ? wasUnread : 0));
    if (item.value("dismissed").toBool()) {
        emit feedChanged();
        return;
    }
    m_feed.prepend(item);
    m_feedError.clear();
    emit feedChanged();
}

void Backend::loadArtifacts() {
    if (m_projectId.isEmpty())
        return;
    const QString pid = m_projectId;
    loadChatArtifacts(true);
    call("GET", "/projects/" + pid + "/artifacts?limit=1000", {}, [this, pid](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || pid != m_projectId)
            return;
        m_artifacts = data.toList();
        m_artifactsTotal = m_replyTotal;
        emit artifactsChanged();
        for (const auto &a : std::as_const(m_artifacts)) { // keep the open artifact's "latest" current
            const QVariantMap m = a.toMap();
            if (m.value("id") == m_artifact.value("id") && m.value("version").toInt() > m_artifact.value("latest").toInt()) {
                m_artifact.insert("latest", m.value("version"));
                m_artifact.remove("userOpen"); // a list refresh is not a click: the guard must not see one
                emit artifactChanged();
            }
        }
    });
}

QVariantMap Backend::artifactBrief(const QString &id) const {
    for (const auto &v : m_artifacts) {
        const QVariantMap a = v.toMap();
        if (a.value("id").toString() == id)
            return {{"id", id}, {"title", a.value("title").toString().simplified()}, {"kind", a.value("kind")}, {"version", a.value("version")}};
    }
    return {};
}

QString Backend::artifactNames(const QString &text) const { return Mentions::named(text, m_artifacts); }

QVariantList Backend::artifactRefRows(const QString &query, int cap) const { return Mentions::artifactRowsFor(m_artifacts, query, cap); }


QString Backend::artifactScopeOf(const QVariantMap &t) const {
    const QString id = t.value("id").toString();
    if (id.isEmpty())
        return {};
    if (t.value("parent_id").toString().isEmpty() && (t.value("kind") == "orchestrator" || id == mainOf(t.value("project_id").toString())))
        return {};
    return id;
}

// The open chat's own artifacts, asked of the server by chat (the project's list holds only
// its newest 1000, so filtering that would lose a chat's older ones): when another chat opens
// or the chats' records say otherwise (the scope changes), and `again` when the project's
// artifacts changed. Replies to an older request, or for another chat, are dropped.
void Backend::loadChatArtifacts(bool again) {
    const QVariantMap t = thread();
    const QString chat = artifactScopeOf(t);
    if (chat == m_artifactScope && !again)
        return;
    ++m_chatArtifactsSeq;
    if (chat != m_artifactScope) {
        m_artifactScope = chat;
        m_chatArtifacts.clear();
        m_chatArtifactsTotal = 0;
        emit chatArtifactsChanged();
    }
    if (chat.isEmpty())
        return;
    const int seq = m_chatArtifactsSeq;
    const QString path = "/projects/" + t.value("project_id").toString() + "/artifacts?limit=1000&chat=" + QString::fromLatin1(QUrl::toPercentEncoding(chat));
    call("GET", path, {}, [this, seq, chat](const QString &err, const QVariant &data) {
        if (seq != m_chatArtifactsSeq || !err.isEmpty())
            return;
        // (only this chat's, whatever the server answers: one that doesn't know ?chat= gives the project's)
        const QVariantList all = data.toList();
        QVariantList own;
        for (const auto &a : all)
            if (a.toMap().value("thread_id").toString() == chat)
                own << a;
        m_chatArtifactsTotal = own.size() == all.size() ? m_replyTotal : 0;
        m_chatArtifacts = own;
        emit chatArtifactsChanged();
    });
}

// ---- automations ----

void Backend::loadAutomations() {
    loadShared("/automations", [this](const QString &err, const QVariant &data) {
        if (!err.isEmpty())
            return;
        const QVariantMap m = data.toMap();
        m_automations = m.value("automations").toList();
        m_serverTz = m.value("server_tz").toString();
        emit automationsChanged();
    });
}

QVariantMap Backend::automation(const QString &id) const {
    for (const auto &a : m_automations)
        if (a.toMap().value("id").toString() == id)
            return a.toMap();
    return {};
}

QString Backend::threadAutomation(const QString &threadId) const {
    return m_threads.value(threadId).toMap().value("automation").toString();
}

// An `automation` event: the definition as it is now (or gone), maybe with a run.
void Backend::applyAutomation(const QVariantMap &p) {
    const QVariantMap a = p.value("automation").toMap();
    const QString id = a.value("id").toString(), action = p.value("action").toString();
    if (id.isEmpty())
        return;
    if (SharedLoad &s = m_loads["/automations"]; s.busy) // (a list on its way may miss this: the one after it says)
        s.overtaken = s.again = true;
    int at = -1;
    for (int i = 0; i < m_automations.size(); ++i)
        if (m_automations[i].toMap().value("id").toString() == id) {
            at = i;
            break;
        }
    if (action == "deleted") {
        if (at >= 0)
            m_automations.removeAt(at);
    } else if (at >= 0) {
        m_automations[at] = a;
    } else {
        m_automations.append(a);
    }
    emit automationsChanged();
    emit automationEvent(id, action);
    if (p.value("notify").toBool()) {
        const QString msg = automationToast(p);
        if (!msg.isEmpty())
            emit toast(msg);
    }
}

QString Backend::automationToast(const QVariantMap &p) {
    const QString name = p.value("automation").toMap().value("name").toString().simplified().left(80);
    const QVariantMap run = p.value("run").toMap();
    const QString st = run.value("status").toString(), err = run.value("error").toString().simplified().left(160);
    if (st == "done")
        return run.value("answered").toBool() ? tr("%1 finished after your answer").arg(name) : tr("%1 finished").arg(name);
    if (st == "needs_you")
        return tr("%1 needs you").arg(name);
    if (st == "error")
        return err.isEmpty() ? tr("%1 failed").arg(name) : tr("%1 failed: %2").arg(name, err);
    if (st == "stopped")
        return tr("%1 was stopped").arg(name);
    if (st == "start_failed")
        return err.isEmpty() ? tr("%1 couldn't start").arg(name) : tr("%1 couldn't start: %2").arg(name, err);
    if (st == "skipped")
        return tr("%1 skipped: the previous run is still going").arg(name);
    return {};
}

void Backend::loadProject() {
    const QString pid = m_projectId;
    call("GET", "/projects/" + pid, {}, [this, pid](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || pid != m_projectId)
            return;
        const QVariantMap r = data.toMap();
        m_project = r.value("project").toMap();
        m_project.insert("secrets", r.value("secrets"));
        m_project.insert("repo_problems", r.value("repo_problems")); // (the repository policy's flags)
        if (r.contains("repo_mirrors")) // (the server's shared copies; a server from before sends none, and has no Resync)
            m_project.insert("repo_mirrors", r.value("repo_mirrors"));
        // its registry logins ({host, username}), beside the secrets; a server without them sends
        // none, and Project settings then shows none (switchboard-core:
        // docs/site/reference/client-contract.md, "Registry logins")
        if (r.contains("registry_logins"))
            m_project.insert("registry_logins", r.value("registry_logins").toList());
        m_buildLog = m_project.value("build_log").toString();
        emit projectChanged();
        emit buildLogChanged();
    });
}

// Loads every chat and merges it with what the stream already told us: a chat the stream
// updated after the snapshot was taken keeps its newer status (the rest is the list's: a new
// model or title), and a chat the app knew before asking that the list no longer has was
// deleted meanwhile (a reconnect after a sleep: its thread_deleted may predate the replay).
// One made while the list was on its way stays.
void Backend::loadThreads(std::function<void(bool ok, int status)> done) {
    const QStringList keys = m_threads.keys();
    const QSet<QString> before(keys.cbegin(), keys.cend());
    const qint64 mark = m_lastEventId; // (a thread event after it is newer than the list)
    callStatus("GET", "/threads", {}, [this, done, before, mark](int status, const QString &err, const QVariant &data) {
        if (err.isEmpty()) {
            QSet<QString> listed;
            for (const auto &v : data.toList()) {
                QVariantMap t = v.toMap();
                const QString id = t.value("id").toString();
                listed.insert(id);
                if (before.contains(id) && !m_threads.contains(id))
                    continue; // deleted while the list was on its way: not brought back
                if (m_threadEventAt.value(id) > mark)
                    continue; // a thread event (rename, model, archive) came meanwhile: it's newer
                const QVariantMap local = m_threads.value(id).toMap();
                if (!local.isEmpty() && local.value("updated").toLongLong() > t.value("updated").toLongLong()) {
                    for (const char *k : {"status", "updated", "pending"}) // (the stream's newer state)
                        if (local.contains(k))
                            t.insert(k, local.value(k));
                    if (t.value("status") == "error" && !t.contains("model_wait") && local.contains("model_wait"))
                        t.insert("model_wait", local.value("model_wait")); // (the stream's newer error: as read for it)
                }
                t.insert("unread", local.value("unread", false));
                if (local.contains("placement"))
                    t.insert("placement", local.value("placement")); // (not in the list)
                if (local.contains("start") && t.value("status") == "starting")
                    t.insert("start", local.value("start")); // (a start under way: not in the list)
                if (t.value("status") != "error")
                    t.remove("model_wait"); // (the stream's newer status: it doesn't wait)
                m_threads.insert(id, t);
            }
            bool gone = false, openGone = false;
            for (const QString &id : before)
                if (!listed.contains(id) && m_threads.contains(id)) {
                    openGone = openGone || id == m_threadId;
                    forgetThread(id, false);
                    gone = true;
                }
            if (gone)
                emit threadsChanged();
            if (openGone)
                openMain(); // (once, after all of them went: its main may have gone too)
            scheduleTree();
            emit threadChanged();
            if (!m_threadId.isEmpty())
                loadHelperTodos(m_threadId); // helpers the list didn't know at selection
        }
        if (done)
            done(err.isEmpty(), status);
    });
}

// Drops a chat the server no longer has (deleted, here or elsewhere): its copies, and the
// chat itself; the open one gives way to the project's main chat. True if it was known.
bool Backend::forgetThread(const QString &id, bool reopen) {
    m_todosOf.remove(id);
    m_stageOf.remove(id);
    m_history.remove(id);
    m_historyOrder.removeOne(id);
    m_threadEventAt.remove(id);
    const bool known = m_threads.remove(id) > 0;
    if (known)
        scheduleTree();
    if (reopen && id == m_threadId)
        openMain(); // (also one the list never had: a 404 when opened)
    return known;
}

void Backend::scheduleTree() {
    if (!m_treeTimer.isActive())
        m_treeTimer.start();
}

// The project's main chat: its first top-level orchestrator.
QString Backend::mainOf(const QString &projectId) const {
    QString best;
    qint64 created = 0;
    for (const auto &v : std::as_const(m_threads)) {
        const QVariantMap t = v.toMap();
        if (t.value("project_id") == projectId && t.value("kind") == "orchestrator" && t.value("parent_id").toString().isEmpty()
            && (best.isEmpty() || t.value("created").toLongLong() < created)) {
            best = t.value("id").toString();
            created = t.value("created").toLongLong();
        }
    }
    return best;
}

// What the sidebar shows for an agent, in the order that matters to the user:
// needs you > working > queued > the thread's own status.
QString Backend::stateOf(const QVariantMap &t, int attention) const {
    const QString s = t.value("status").toString();
    if (attention > 0)
        return "needs";
    if (s == "running" || s == "starting")
        return "working";
    if (t.value("pending").toInt() > 0 && (s == "idle" || s == "stopped" || s.isEmpty()))
        return "queued";
    // its model couldn't be reached: it waits for it and carries on by itself (not failed, not
    // red, nothing to do: CHAT-018, switchboard-core: docs/site/reference/client-contract.md)
    if (waitsForModel(t))
        return "waiting";
    return s.isEmpty() ? "idle" : s;
}

// The whole sidebar as one list: each project (collapsible) with its agents. Archived ones are
// in Settings, but one that works or needs you shows with the others; a helper of an archived
// agent is archived with it.
void Backend::rebuildTree() {
    QHash<QString, int> attention;
    for (const auto &i : std::as_const(m_inbox))
        attention[i.toMap().value("thread_id").toString()]++;
    QHash<QString, QList<QVariantMap>> kids;
    for (const auto &v : std::as_const(m_threads)) {
        const QVariantMap t = v.toMap();
        if (!t.value("parent_id").toString().isEmpty())
            kids[t.value("parent_id").toString()].append(t);
    }
    for (auto &list : kids)
        std::sort(list.begin(), list.end(), [](const QVariantMap &a, const QVariantMap &b) {
            return a.value("created").toLongLong() < b.value("created").toLongLong();
        });

    QVariantList rows, switchRows;
    const QVariantList projects = sortedProjects(m_projects);
    for (const auto &pv : std::as_const(projects)) {
        const QVariantMap p = pv.toMap();
        const QString pid = p.value("id").toString();
        const QString mainId = mainOf(pid);
        const QVariantMap main = m_threads.value(mainId).toMap();
        // active: the main chat's helpers; others: the project's other top-level chats (made
        // through the API or swbctl, shown muted after the helpers), each with its helpers
        QList<QVariantMap> active, others;
        auto place = [&](QVariantMap c, int depth, bool underArchived, QList<QVariantMap> &into) {
            const QString st = stateOf(c, attention.value(c.value("id").toString()));
            const bool busy = st == "working" || st == "needs" || st == "queued"; // (a queued chat waits to run: listed, not archived)
            const bool inArchive = (underArchived || c.value("archived").toBool()) && !busy;
            c.insert("depth", depth);
            if (!inArchive)
                into.append(c);
            return inArchive;
        };
        std::function<void(const QString &, int, bool, QList<QVariantMap> &)> walk = [&](const QString &id, int depth, bool underArchived, QList<QVariantMap> &into) {
            for (const QVariantMap &c : kids.value(id))
                walk(c.value("id").toString(), depth + 1, place(c, depth, underArchived, into), into);
        };
        if (!mainId.isEmpty())
            walk(mainId, 1, false, active);
        QList<QVariantMap> tops;
        for (const auto &v : std::as_const(m_threads)) {
            const QVariantMap t = v.toMap();
            if (t.value("project_id") == pid && t.value("parent_id").toString().isEmpty() && t.value("id") != mainId)
                tops.append(t);
        }
        std::sort(tops.begin(), tops.end(), [](const QVariantMap &a, const QVariantMap &b) {
            return a.value("created").toLongLong() < b.value("created").toLongLong();
        });
        for (const auto &t : std::as_const(tops))
            walk(t.value("id").toString(), 2, place(t, 1, false, others), others);
        int working = 0, needs = attention.value(mainId);
        const QString mainState = stateOf(main, attention.value(mainId));
        if (mainState == "working")
            working++;
        for (const auto *list : {&active, &others})
            for (const auto &c : *list) {
                const QString st = stateOf(c, attention.value(c.value("id").toString()));
                working += st == "working";
                needs += attention.value(c.value("id").toString());
            }
        if (!mainId.isEmpty()) {
            switchRows.append(QVariantMap{{"type", "coordinator"}, {"projectId", pid}, {"project", p.value("name")}, {"threadId", mainId},
                                          {"agentState", mainState}, {"modelId", main.value("model_id")}, {"working", working}, {"attention", needs}});
            for (const auto *list : {&active, &others})
                for (const auto &c : *list) {
                    const QString id = c.value("id").toString();
                    const QString st = stateOf(c, attention.value(id));
                    if (st != "working" && st != "needs" && st != "queued" && st != "waiting")
                        continue;
                    const QString title = c.value("title").toString();
                    const QString parent = c.value("parent_id").toString();
                    switchRows.append(QVariantMap{{"type", "agent"}, {"projectId", pid}, {"project", p.value("name")}, {"threadId", id},
                                                  {"title", title.isEmpty() ? c.value("role").toString() : title}, {"role", c.value("role")},
                                                  {"agentState", st}, {"depth", c.value("depth")}, {"consult", c.value("consult")},
                                                  {"modelId", c.value("model_id")},
                                                  {"under", parent == mainId || parent.isEmpty() ? QString() : chatTitle(parent)}});
                }
        }
        const bool expanded = m_expanded.contains(pid);
        rows.append(QVariantMap{{"key", "p:" + pid}, {"rowType", "project"}, {"projectId", pid}, {"threadId", mainId},
                                {"title", p.value("name")}, {"agentState", mainState}, {"working", working}, {"attention", needs},
                                {"count", active.size() + others.size()}, {"expanded", expanded}, {"unread", main.value("unread")}});
        if (!expanded)
            continue;
        // what deleting a chat takes with it: its helpers (theirs too), and a workspace that
        // may hold unsaved work (kept as unsaved, or not checked and freed yet)
        std::function<int(const QString &)> helpers = [&](const QString &id) {
            int n = 0;
            for (const auto &k : kids.value(id))
                n += 1 + helpers(k.value("id").toString());
            return n;
        };
        auto agentRow = [&](const QVariantMap &c) {
            const QString id = c.value("id").toString();
            const QString disk = c.value("disk").toString();
            const bool unsaved = disk == "kept" || (!c.value("machine_id").toString().isEmpty() && disk != "freed");
            QString title = c.value("title").toString();
            if (title.isEmpty())
                title = c.value("role").toString();
            return QVariantMap{{"key", "t:" + id}, {"rowType", "agent"}, {"projectId", pid}, {"threadId", id}, {"title", title},
                               {"agentState", stateOf(c, attention.value(id))}, {"depth", c.value("depth")}, {"unread", c.value("unread")},
                               {"attention", attention.value(id)}, {"kind", c.value("kind")}, {"modelId", c.value("model_id")},
                               {"helpers", helpers(id)}, {"unsaved", unsaved}, {"consult", c.value("consult")}};
        };
        // A coordinator's spawns the agent limit refused, oldest first: not agents yet, listed
        // after the agents of the chat that asked (the main chat's, or another top-level chat's
        // at its agents' depth) until it starts or drops them, or the user drops one. One whose
        // chat isn't listed (archived) goes after the main chat's agents.
        QSet<QString> anchors{mainId};
        for (const auto &c : std::as_const(others))
            if (c.value("depth").toInt() == 1)
                anchors.insert(c.value("id").toString());
        auto pendingOf = [&](const QString &chat, int depth, bool orphans = false) {
            for (const auto &v : std::as_const(m_pendingSpawns)) {
                const QVariantMap ps = v.toMap();
                const QString asker = ps.value("thread_id").toString();
                if (ps.value("project_id") != pid || (orphans ? anchors.contains(asker) : asker != chat))
                    continue;
                const QString task = ps.value("task").toString().trimmed();
                rows.append(QVariantMap{{"key", "w:" + ps.value("id").toString()}, {"rowType", "pending"}, {"projectId", pid},
                                        {"threadId", asker}, {"pendingId", ps.value("id")}, {"title", ps.value("role")},
                                        {"detail", task.section('\n', 0, 0).trimmed()}, {"since", ps.value("created")},
                                        {"count", ps.value("refusals")}, {"modelId", ps.value("model")}, {"depth", depth}});
            }
        };
        for (const auto &c : std::as_const(active))
            rows.append(agentRow(c));
        pendingOf(mainId, 1);
        pendingOf({}, 1, true); // (its chat isn't listed)
        QString top;
        for (int i = 0; i < others.size(); ++i) {
            if (others[i].value("depth").toInt() == 1)
                top = others[i].value("id").toString();
            rows.append(agentRow(others[i]));
            if (i + 1 == others.size() || others[i + 1].value("depth").toInt() == 1)
                pendingOf(top, 2);
        }
    }
    m_threadModel.update(rows);
    m_switchRows = switchRows;
    emit threadsChanged();
}

void Backend::toggleProject(const QString &projectId) {
    if (!m_expanded.remove(projectId))
        m_expanded.insert(projectId);
    QSettings().setValue("sidebar/open", QStringList(m_expanded.begin(), m_expanded.end()));
    rebuildTree();
}

void Backend::archiveThread(const QString &threadId, bool archived) {
    call("PATCH", "/threads/" + threadId, QVariantMap{{"archived", archived}}, [this](const QString &err, const QVariant &) {
        if (!err.isEmpty())
            emit toast(err);
    });
}

void Backend::deleteThread(const QString &threadId) {
    call("DELETE", "/threads/" + threadId, {}, [this](const QString &err, const QVariant &) {
        emit toast(err.isEmpty() ? tr("Chat deleted") : err);
    });
}

// Why a bulk delete left chats: the one's own reason, or how many for each (rest-api.md, `code`;
// a server without codes only ever kept what's in use).
static QString whyKept(const QVariantList &skipped) {
    if (skipped.size() == 1)
        return skipped.first().toMap().value("reason").toString();
    int unsaved = 0, unmerged = 0, unknown = 0, failed = 0;
    for (const QVariant &v : skipped) {
        const QString code = v.toMap().value("code").toString();
        unsaved += code == "unsaved";
        unmerged += code == "unmerged";
        unknown += code == "unknown";
        failed += code == "changed" || code == "gone" || code == "failed";
    }
    const int inUse = skipped.size() - unsaved - unmerged - unknown - failed;
    QStringList out;
    if (unsaved)
        out << Backend::tr("%1 with unsaved work").arg(unsaved);
    if (unmerged)
        out << Backend::tr("%1 with work that isn't merged").arg(unmerged);
    if (unknown)
        out << Backend::tr("%1 whose work couldn't be checked").arg(unknown);
    if (failed)
        out << Backend::tr("%1 that changed meanwhile, or failed").arg(failed);
    if (inUse)
        out << Backend::tr("%1 in use").arg(inUse);
    return out.join(", ");
}

// Two lists of kept chats as one, a chat in both by what the later one says.
static QVariantList keptOnce(QVariantList kept, const QVariantList &later) {
    for (const QVariant &v : later) {
        kept.removeIf([&](const QVariant &k) { return k.toMap().value("id") == v.toMap().value("id"); });
        kept << v;
    }
    return kept;
}

void Backend::forgetBulkDelete(const QString &projectId) {
    if (const BulkDelete d = m_bulkDeletes.value(projectId); d.asked == 0 && d.running == 0)
        m_bulkDeletes.remove(projectId);
}

void Backend::deleteArchived(const QVariantList &requests) {
    struct Told { // one toast for all the projects
        int left, deleted = 0, agents = 0;
        QVariantList skipped;
    };
    auto told = std::make_shared<Told>(Told{int(requests.size())});
    for (const QVariant &v : requests) {
        const QVariantMap want = v.toMap();
        const QString projectId = want.value("project").toString();
        ++m_bulkDeletes[projectId].asked;
        QVariantMap body{{"ids", want.value("ids")}};
        if (want.value("discard").toBool())
            body.insert("discard_work", true);
        call("POST", "/projects/" + projectId + "/archive/delete", body, [this, projectId, told, ids = want.value("ids").toList()](const QString &err, const QVariant &res) {
            BulkDelete &mine = m_bulkDeletes[projectId];
            mine.asked = qMax(0, mine.asked - 1);
            --told->left;
            if (!err.isEmpty()) {
                forgetBulkDelete(projectId);
                emit toast(err);
            } else {
                const QVariantMap ended = mine.ended.isEmpty() ? QVariantMap() : mine.ended.takeFirst().toMap();
                const QVariantMap r = res.toMap();
                const int planned = r.value("deleted").toList().size();
                const QVariantList skipped = r.value("skipped").toList() + ended.value("skipped").toList();
                mine.kept = keptOnce(mine.kept, skipped);
                mine.running += ended.isEmpty() && planned > 0;
                forgetBulkDelete(projectId);
                const int gone = ended.value("deleted", planned).toInt();
                int agents = 0; // (the answer lists a chat's agents too)
                for (const QVariant &id : r.value("deleted").toList())
                    agents += !ids.contains(id);
                told->deleted += gone;
                told->agents += qMin(agents, qMax(0, gone - 1));
                told->skipped += skipped;
            }
            if (told->left > 0 || (!err.isEmpty() && told->deleted == 0 && told->skipped.isEmpty()))
                return;
            const int chats = told->deleted - told->agents;
            QString msg = chats == 0 ? tr("No archived chats to delete") : chats == 1 ? tr("Deleting 1 archived chat") : tr("Deleting %1 archived chats").arg(chats);
            if (told->agents > 0)
                msg += told->agents == 1 ? tr(", with 1 agent") : tr(", with %1 agents").arg(told->agents);
            if (!told->skipped.isEmpty())
                msg += " · " + tr("%1 kept: %2").arg(told->skipped.size()).arg(whyKept(told->skipped));
            emit toast(msg);
        });
    }
}

void Backend::deleteProject(const QString &projectId) {
    // (an owner+confirm route: when the server holds it, the confirmation dialog answers for it,
    // and the outcome — deleted, refused, or given up — lands in the toast like the plain path's)
    callKeyed("DELETE", "/projects/" + projectId, {}, "confirm_required",
              [this, projectId](int status, const QString &err, const QVariant &, const QByteArray &sent) {
                  if (status == 409 && err == "confirm_required")
                      return holdConfirmed(m_base, dialBase(), "DELETE", "/projects/" + projectId, tr("Delete this project"), sent, "application/json",
                                           [this](int, const QString &e, const QVariant &) {
                                               if (e.isEmpty())
                                                   emit toast(tr("Project deleted"));
                                               else if (e != QStringLiteral("cancelled")) // (given up: nothing was deleted, nothing to say)
                                                   emit toast(e);
                                           });
                  emit toast(err.isEmpty() ? tr("Project deleted") : err);
              });
}

// ---------- selection ----------

// Makes another project the open one: its settings, artifacts and build log load; the
// open chat is left to the caller.
void Backend::switchProject(const QString &id) {
    emit projectClosing();
    m_projectId = id;
    m_project.clear();
    for (const auto &p : std::as_const(m_projects))
        if (p.toMap().value("id") == id)
            m_project = p.toMap();
    m_mainError.clear();
    m_artifacts.clear();
    m_artifactsTotal = 0;
    m_artifact.clear();
    dropArtifactCache();
    m_pulls.clear();
    m_workView.clear();
    m_workChat.clear();
    m_workError.clear();
    m_buildLog.clear();
    scheduleTree();
    emit mainErrorChanged();
    emit projectChanged();
    emit artifactsChanged();
    emit artifactChanged();
    emit pullsChanged();
    emit workChanged();
    emit buildLogChanged();
    if (id.isEmpty())
        return;
    QSettings().setValue("project/last", id); // (opened on the next start)
    loadProject();
    loadArtifacts();
    loadPulls();
}

void Backend::selectProject(const QString &id) {
    if (id == m_projectId)
        return;
    const QScopedValueRollback opening(m_projectOpening, true);
    switchProject(id);
    if (const QString main = mainOf(id); !main.isEmpty()) { // known: it opens at once (main warms it up)
        selectThread(main);
        findMain(false);
        return;
    }
    m_threadId.clear();
    clearCommands();
    setHistoryLoading(false); // (a load under way for the chat that was open is dropped)
    m_todos.clear();
    m_chat.clear();
    emit threadSelected();
    emit threadChanged();
    emit todosChanged();
    if (!id.isEmpty())
        findMain(false);
}

void Backend::selectProjectBehind(const QString &id) {
    const QScopedValueRollback behind(m_autoSelecting, true);
    selectProject(id);
}

void Backend::watchChatUsage(bool on) {
    m_chatUsageWatched = on;
    if (on)
        loadChatUsage();
    else
        m_chatUsageTimer.stop();
}

void Backend::loadChatUsage() {
    if (!m_chatUsageWatched || !chatUsageSupported() || m_threadId.isEmpty() || m_chatUsageTimer.isActive())
        return;
    if (m_chatUsageRead.isValid() && m_chatUsageRead.elapsed() < m_chatUsageEvery) {
        m_chatUsageTimer.start(m_chatUsageEvery - int(m_chatUsageRead.elapsed()));
        return;
    }
    m_chatUsageRead.start();
    const quint64 asked = ++m_chatUsageAsked;
    const QString id = m_threadId;
    call("GET", "/threads/" + id + "/usage/summary", {}, [this, id, asked](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || id != m_threadId || asked < m_chatUsageLanded)
            return; // (what's shown stays; the next event or opening asks again)
        m_chatUsageLanded = asked;
        m_chatUsage = data.toMap();
        m_chatUsage.insert("skew", m_chatUsage.value("now").toDouble() - double(QDateTime::currentMSecsSinceEpoch()));
        emit chatUsageChanged();
    });
}

// Another chat is open: its figures are read afresh, if they show.
void Backend::dropChatUsage() {
    m_chatUsageTimer.stop();
    m_chatUsageRead.invalidate();
    m_chatUsageLanded = m_chatUsageAsked + 1;
    m_chatUsage.clear();
    emit chatUsageChanged();
    loadChatUsage();
}

void Backend::selectThread(const QString &id) {
    emit threadRequested(id);
    if (id == m_threadId)
        return;
    const QString pid = m_threads.value(id).toMap().value("project_id").toString();
    if (!pid.isEmpty() && pid != m_projectId) // a chat of another project
        switchProject(pid);
    m_threadId = id;
    m_todos.clear();
    m_stats.clear();
    emit statsChanged();
    dropChatUsage();
    setActivity({});
    clearCommands();
    if (m_threads.contains(id) && m_threads.value(id).toMap().value("unread").toBool()) {
        QVariantMap t = m_threads.value(id).toMap();
        t.insert("unread", false);
        m_threads.insert(id, t);
        scheduleTree();
    }
    m_chat.setQueued(thread().value("queued").toList()); // (the list's; the chat's own record follows)
    const auto cached = m_history.constFind(id);
    if (cached != m_history.constEnd()) { // shown at once, as it was; then whatever is newer
        m_chat.load(cached->events);
        if (!QStringList{"running", "starting"}.contains(thread().value("status").toString()))
            m_chat.endStreaming();
        m_historyOrder.removeOne(id);
        m_historyOrder.append(id);
    } else {
        m_chat.clear();
    }
    emit threadSelected();
    emit threadChanged();
    emit todosChanged();
    const int commandGen = m_commandGen;
    callStatus("GET", "/threads/" + id, {}, [this, id, commandGen](int status, const QString &err, const QVariant &data) {
        if (status == 404) { // deleted while this app wasn't listening
            if (forgetThread(id))
                emit threadsChanged();
            return;
        }
        if (err.isEmpty() && id == m_threadId) {
            // the user's messages its agent hasn't taken yet ("Queued" bubbles)
            m_chat.setQueued(data.toMap().value("thread").toMap().value("queued").toList());
            m_todos = data.toMap().value("todos").toList();
            m_todosOf.insert(id, m_todos);
            emit todosChanged();
            m_stats = data.toMap().value("stats").toMap();
            emit statsChanged();
            if (m_threads.contains(id)) {
                QVariantMap t = m_threads.value(id).toMap();
                const QVariant placement = data.toMap().value("placement");
                if (placement.isValid())
                    t.insert("placement", placement); // why it runs where it does
                applyStart(t, data.toMap().value("start").toMap());
                applyModelWait(t, data.toMap().value("thread").toMap());
                m_threads.insert(id, t);
                scheduleTree();
                emit threadChanged();
            }
            // the shell command its agent runs now, until the events say more
            seedCommand(data.toMap(), commandGen);
        }
    });
    m_historyBuffer.clear();
    m_olderLoading = false; // (a page on its way for the chat that was open is dropped)
    if (cached != m_history.constEnd()) {
        setHistoryLoading(false); // live events go straight to the chat (and the copy)
        catchUp(id, cached->last, {}, ++m_historyGeneration);
        readBackToUser(); // (if it was left before that)
    } else {
        setHistoryLoading(true);
        loadThreadHistory(id, ++m_historyGeneration);
    }
    emit historyPageChanged();
    loadHelperTodos(id);
}

QString Backend::historyPath(const QString &id) const {
    return "/threads/" + id + "/events?" + (m_showDetails ? QString() : QStringLiteral("lean=1&"));
}

// A chat opens at its end: its newest events, a page of them; older pages come as it's
// scrolled up (loadOlderHistory). Live events for the chat are buffered meanwhile and applied
// after the load; ids de-duplicate.
void Backend::loadThreadHistory(const QString &id, int gen) {
    call("GET", historyPath(id) + "last=" + QString::number(kHistoryPage), {},
         [this, id, gen](const QString &err, const QVariant &data) {
             if (id != m_threadId || gen != m_historyGeneration)
                 return;
             if (!err.isEmpty() && m_chat.rowCount() > 0) { // keep what's shown
                 setHistoryLoading(false);
                 for (const auto &ev : std::as_const(m_historyBuffer))
                     m_chat.apply(ev.toMap());
                 m_historyBuffer.clear();
                 return;
             }
             const QVariantList page = err.isEmpty() ? data.toList() : QVariantList{};
             if (page.size() > kHistoryPage) // a server without ?last= answered with the chat's start
                 return page.size() >= 5000 ? loadWholeHistory(id, page, gen) : showHistory(id, page, false, true);
             showHistory(id, page, page.size() == kHistoryPage, err.isEmpty());
         });
}

// The rest of the history, 5000 events a call, from a server that can't give the newest first
// (acc: what it gave so far, its last page full).
void Backend::loadWholeHistory(const QString &id, QVariantList acc, int gen) {
    call("GET", historyPath(id) + "since=" + QString::number(acc.last().toMap().value("id").toLongLong()), {},
         [this, id, acc, gen](const QString &err, const QVariant &data) mutable {
             if (id != m_threadId || gen != m_historyGeneration)
                 return;
             const QVariantList page = err.isEmpty() ? data.toList() : QVariantList{};
             acc += page;
             if (page.size() >= 5000)
                 return loadWholeHistory(id, acc, gen);
             showHistory(id, acc, false, err.isEmpty());
         });
}

void Backend::showHistory(const QString &id, const QVariantList &events, bool older, bool remember) {
    m_chat.load(events);
    if (remember)
        rememberHistory(id, events, older);
    setHistoryLoading(false);
    for (const auto &ev : std::as_const(m_historyBuffer)) {
        cacheLive(id, ev.toMap());
        m_chat.apply(ev.toMap());
    }
    m_historyBuffer.clear();
    if (!QStringList{"running", "starting"}.contains(thread().value("status").toString()))
        m_chat.endStreaming();
    emit historyPageChanged();
    readBackToUser();
}

bool Backend::historyOlder() const {
    const auto it = m_history.constFind(m_threadId);
    return it != m_history.constEnd() && it->older;
}

// The page before the oldest event shown. The transcript is built again with it (rows join
// across the pages: a run of steps, a card and its later status); the view keeps its place.
void Backend::loadOlderHistory() {
    const auto it = m_history.constFind(m_threadId);
    if (m_olderLoading || m_historyLoading || it == m_history.constEnd() || !it->older || it->events.isEmpty())
        return;
    const QString id = m_threadId;
    const int gen = m_historyGeneration;
    const qint64 first = it->events.first().toMap().value("id").toLongLong();
    m_olderLoading = true;
    emit historyPageChanged();
    call("GET", historyPath(id) + "last=" + QString::number(kHistoryPage) + "&before=" + QString::number(first), {},
         [this, id, gen, first](const QString &err, const QVariant &data) {
             if (id != m_threadId || gen != m_historyGeneration)
                 return; // (another chat is open: its own state was set when it opened)
             m_olderLoading = false;
             auto it = m_history.find(id);
             if (!err.isEmpty() || it == m_history.end()) {
                 emit historyPageChanged(); // (scrolling up again asks again)
                 return;
             }
             QVariantList older;
             for (const auto &v : data.toList()) {
                 const QVariantMap ev = v.toMap();
                 const qint64 eid = ev.value("id").toLongLong();
                 if (eid > 0 && eid < first && (older.isEmpty() || eid > older.last().toMap().value("id").toLongLong()))
                     older << historyEvent(ev);
             }
             it->older = !fromLastClear(older) && older.size() >= kHistoryPage; // (nothing before a clear is shown)
             if (!older.isEmpty()) {
                 it->events = older + it->events;
                 emit historyExtending();
                 m_chat.load(it->events); // (what the stream brought meanwhile is in the copy too)
                 if (!QStringList{"running", "starting"}.contains(thread().value("status").toString()))
                     m_chat.endStreaming();
             }
             emit historyPageChanged();
             readBackToUser();
         });
}

// A coordinator's plan (teamPlan) is its helpers since the user's last message: what's held
// of its chat reaches back to that message, page by page.
void Backend::readBackToUser() {
    const auto it = m_history.constFind(m_threadId);
    if (it == m_history.constEnd() || !it->older || thread().value("kind") != QLatin1String("orchestrator"))
        return;
    for (auto ev = it->events.crbegin(); ev != it->events.crend(); ++ev)
        if (ev->toMap().value("type") == QLatin1String("user_message"))
            return;
    loadOlderHistory();
}

void Backend::setHistoryLoading(bool on) {
    if (on == m_historyLoading)
        return;
    m_historyLoading = on;
    emit historyLoadingChanged();
}

// What the tidy view reads of an event: tool calls without their output, reasoning without
// its text (the server's lean=1 drops the same).
QVariantMap Backend::leanEvent(const QVariantMap &ev) {
    const QString type = ev.value("type").toString();
    const char *drop = type == QLatin1String("tool_call") ? "output" : type == QLatin1String("reasoning") ? "text" : nullptr;
    if (!drop)
        return ev;
    QVariantMap p = ev.value("payload").toMap();
    if (!p.contains(drop))
        return ev;
    p.remove(drop);
    QVariantMap out = ev;
    out.insert("payload", p);
    return out;
}

// The user's /clear starts the chat shown afresh (ChatModel::dropAll): a copy of its history
// keeps the events from its newest clear on, and has nothing older to load. True when events
// held a clear.
bool Backend::fromLastClear(QVariantList &events) {
    for (qsizetype i = events.size() - 1; i >= 0; --i)
        if (events.at(i).toMap().value("type") == QLatin1String("context_cleared")) {
            events.erase(events.begin(), events.begin() + i);
            return true;
        }
    return false;
}

void Backend::rememberHistory(const QString &id, const QVariantList &events, bool older) {
    if (id.isEmpty())
        return;
    CachedHistory h;
    h.older = older;
    h.events.reserve(events.size());
    for (const auto &v : events) {
        const QVariantMap ev = v.toMap();
        const qint64 eid = ev.value("id").toLongLong();
        if (eid > h.last) { // (stored events only, in order)
            h.events.append(historyEvent(ev));
            h.last = eid;
        }
    }
    if (fromLastClear(h.events))
        h.older = false;
    m_history.insert(id, h);
    m_historyOrder.removeOne(id);
    m_historyOrder.append(id);
    while (m_historyOrder.size() > kHistoryChats)
        m_history.remove(m_historyOrder.takeFirst());
}

// A stored event of a chat with a copy joins the copy. The stream brings every event in
// order (after a reconnect, from the last one seen), so the copy has no gaps.
void Backend::cacheLive(const QString &tid, const QVariantMap &ev) {
    auto it = m_history.find(tid);
    if (it == m_history.end())
        return;
    const qint64 id = ev.value("id").toLongLong();
    if (id <= it->last)
        return; // ephemeral (progress, deltas), or already in it
    it->events.append(historyEvent(ev));
    it->last = id;
    if (ev.value("type") == QLatin1String("context_cleared") && fromLastClear(it->events)) {
        it->older = false; // (the chat shown starts at the clear: nothing above it to load)
        if (tid == m_threadId)
            emit historyPageChanged();
    }
}

// After a chat was shown from its copy: anything newer the server has (normally nothing:
// the stream kept the copy current). Those join the copy and the chat as if the stream had
// brought them, without reloading what's shown.
void Backend::catchUp(const QString &id, qint64 since, QVariantList acc, int gen) {
    call("GET", historyPath(id) + "since=" + QString::number(since), {},
         [this, id, acc, gen](const QString &err, const QVariant &data) mutable {
             if (!err.isEmpty())
                 return; // the copy stays as shown; the stream goes on adding to it
             const QVariantList page = data.toList();
             acc += page;
             if (page.size() >= 5000) {
                 catchUp(id, page.last().toMap().value("id").toLongLong(), acc, gen);
                 return;
             }
             const bool shown = id == m_threadId && gen == m_historyGeneration;
             for (const auto &v : std::as_const(acc)) { // (all newer than the copy was: since=)
                 const QVariantMap ev = v.toMap();
                 cacheLive(id, ev); // (one the stream brought meanwhile is skipped by id, here and below)
                 if (shown)
                     m_chat.apply(ev);
             }
             // (late arrivals show as live ones would; a run they leave open closes unless it runs)
             if (shown && !acc.isEmpty() && !QStringList{"running", "starting"}.contains(thread().value("status").toString()))
                 m_chat.endStreaming();
             if (shown && !acc.isEmpty()) // (replayed user messages say queued; what still is, the record says)
                 refreshQueued(id);
         });
}

// ---------- actions ----------

QVariantMap Backend::messageBody(const QString &text, bool push, bool pr, const QVariantList &attachments, const QVariantList &mentions, bool now) {
    QVariantMap body{{"text", text}, {"grant", QVariantMap{{"push", push}, {"pr", pr}}}};
    if (now) { // (a running shell command goes on: the message waits for it, as Send now's)
        body.insert("now", true);
        body.insert("defer", true);
    }
    if (!attachments.isEmpty())
        body.insert("attachments", attachments);
    QVariantList sent; // [{model_id, text}] only, and only tokens whole in the text
    for (const auto &v : Mentions::payloadFor(text, mentions))
        if (const QVariantMap m = v.toMap(); m.value("text").toString().startsWith(QLatin1Char('@')) && !m.value("model_id").toString().isEmpty())
            sent << m;
    if (!sent.isEmpty())
        body.insert("mentions", sent);
    return body;
}

void Backend::sendMessage(const QString &text, bool push, bool pr, const QVariantList &attachments, const QVariantList &mentions, bool now) {
    if (m_threadId.isEmpty() || (text.trimmed().isEmpty() && attachments.isEmpty()))
        return;
    const QVariantMap body = messageBody(text, push, pr, attachments, mentions, now);
    const QVariantList sent = body.value("mentions").toList();
    const QString tid = m_threadId;
    call("POST", "/threads/" + tid + "/messages", body, [this, text, attachments, sent, tid](const QString &err, const QVariant &) {
        if (!err.isEmpty())
            emit messageFailed(text, err, attachments, sent, tid);
    });
}

void Backend::interrupt(bool anyway, const QJSValue &done) {
    if (m_threadId.isEmpty())
        return;
    const QString tid = m_threadId;
    QVariantMap body;
    if (!anyway) // (a running shell command goes on: the messages wait for it; Interrupt anyway ends it too)
        body.insert("defer", true);
    QJSValue fn = done;
    call("POST", "/threads/" + tid + "/interrupt", body, [this, tid, fn](const QString &err, const QVariant &data) mutable {
        if (!err.isEmpty())
            emit toast(tr("Couldn't interrupt the agent: %1").arg(err));
        // (deferred: a shell command runs, the messages wait for it and the interrupt_deferred
        // line says so; neither: the agent took them meanwhile, or the turn ended)
        else if (!data.toMap().value("interrupted").toBool() && !data.toMap().value("deferred").toBool())
            refreshQueued(tid);
        if (fn.isCallable() && m_engine)
            fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err)});
    });
}

// An answer's Date ("Fri, 11 Dec 2026 06:00:00 GMT", always GMT) in ms; 0 when it's none.
qint64 Backend::httpDate(const QByteArray &header) {
    const QString text = QString::fromLatin1(header).trimmed();
    if (!text.endsWith(QLatin1String(" GMT")))
        return 0;
    QDateTime at = QLocale::c().toDateTime(text.chopped(4), QStringLiteral("ddd, dd MMM yyyy HH:mm:ss"));
    if (!at.isValid())
        return 0;
    at.setTimeZone(QTimeZone::UTC);
    return at.toMSecsSinceEpoch();
}

// The server's clock, as something it stamped says, against this one's now: a lower bound of the
// offset (it came after it was stamped), the largest seen being the closest.
void Backend::serverClock(qint64 serverMs) {
    if (serverMs <= 0)
        return;
    const qint64 off = serverMs - QDateTime::currentMSecsSinceEpoch();
    if (m_clockKnown && off <= m_clockOffset)
        return;
    m_clockOffset = off;
    m_clockKnown = true;
    emit securityChanged(); // (clockOffset)
}

// The command shown: of the ones running, the one running longest (as the chat's record says it:
// switchboard-core: internal/core/runcmd.go), with its stage and subject.
void Backend::showCommand() {
    QVariantMap first;
    for (const QVariantMap &c : std::as_const(m_commands)) {
        const qint64 a = c.value("since").toLongLong(), b = first.value("since").toLongLong();
        if (first.isEmpty() || a < b || (a == b && c.value("id").toString() < first.value("id").toString()))
            first = c;
    }
    if (!first.isEmpty()) {
        const QString title = first.value("title").toString();
        first.insert("stage", ChatModel::stage("execute", title));
        first.insert("subject", ChatModel::subject("execute", title));
    }
    if (first != m_command) {
        m_command = first;
        emit commandChanged();
    }
}

void Backend::clearCommands() {
    ++m_commandGen;
    m_commands.clear();
    m_commandsEnded.clear();
    showCommand();
}

// The open chat's events for its running commands: a running shell call's progress with since
// sets one (a pending one may still wait for the user's permission: not yet; its since stays as
// first said, its title as last said), its call or finished progress ends it, and a status but
// running/starting, a turn's start and its end end them all.
void Backend::commandEvent(const QString &type, const QVariantMap &p) {
    const QString id = p.value("id").toString();
    if (type == "tool_progress" && p.value("kind") == "execute" && p.value("status") == "in_progress" && !id.isEmpty()
        && p.value("since").toLongLong() > 0) {
        QVariantMap c = m_commands.value(id);
        if (c.isEmpty())
            c = {{"id", id}, {"since", p.value("since").toLongLong()}};
        if (!p.value("title").toString().trimmed().isEmpty())
            c.insert("title", p.value("title").toString());
        m_commandsEnded.remove(id);
        m_commands.insert(id, c);
        showCommand();
    } else if (type == "tool_call" || type == "tool_progress") {
        const QString st = p.value("status").toString();
        if (!id.isEmpty() && (type == "tool_call" || st == "completed" || st == "failed")) {
            m_commandsEnded.insert(id); // (also one not known here: its record may be on its way)
            if (m_commands.remove(id) > 0)
                showCommand();
        }
    } else if (type == "run_finished" || type == "run_started"
               || (type == "status" && p.value("status") != "running" && p.value("status") != "starting")) {
        clearCommands();
    }
}

// The record's command (the one running longest when it was read): taken unless the turn ended
// or began meanwhile, or its call ended; one known already keeps what the stream said of it.
void Backend::seedCommand(const QVariantMap &record, int gen) {
    const QVariantMap c = record.value("command").toMap();
    const QString id = c.value("id").toString();
    if (gen != m_commandGen || id.isEmpty() || c.value("since").toLongLong() <= 0 || m_commandsEnded.contains(id) || m_commands.contains(id))
        return;
    // (a chat opened before the list knew it: the record's own status)
    const QString status = m_threads.contains(m_threadId) ? thread().value("status").toString() : record.value("thread").toMap().value("status").toString();
    if (status != "running" && status != "starting")
        return;
    m_commands.insert(id, {{"id", id}, {"title", c.value("title").toString()}, {"since", c.value("since").toLongLong()}});
    showCommand();
}

// After the stream came back: the open chat's running command, whose progress isn't replayed
// (one that ended meanwhile went with its replayed tool_call or the turn's end).
void Backend::refreshCommand() {
    const QString id = m_threadId;
    const QString status = m_threads.value(id).toMap().value("status").toString();
    if (id.isEmpty() || (status != "running" && status != "starting"))
        return;
    const int gen = m_commandGen;
    call("GET", "/threads/" + id, {}, [this, id, gen](const QString &err, const QVariant &data) {
        if (err.isEmpty() && id == m_threadId)
            seedCommand(data.toMap(), gen);
    });
}

// How long the command has run: now on the server's clock (this one's plus the offset known)
// minus its since; a since still ahead of that is taken as now.
QString Backend::commandTime(double now) const {
    const qint64 since = m_command.value("since").toLongLong();
    return since > 0 ? ChatModel::runTime(qint64(now) + (m_clockKnown ? m_clockOffset : 0) - since) : QString();
}

QString Backend::commandLine(double now) const {
    if (m_command.value("id").toString().isEmpty())
        return {};
    const QString what = m_command.value("subject").toString();
    return what.isEmpty() ? tr("%1 · %2").arg(m_command.value("stage").toString(), commandTime(now))
                          : tr("%1 %2 · %3").arg(m_command.value("stage").toString(), what, commandTime(now));
}

bool Backend::waitsForModel(const QVariantMap &t) {
    return t.value("status") == "error" && !t.value("model_wait").toMap().isEmpty() && !t.value("archived").toBool()
           && t.value("done_by").toString().isEmpty();
}

void Backend::applyModelWait(QVariantMap &thread, const QVariantMap &record) {
    const QVariantMap wait = record.value("model_wait").toMap();
    if (thread.value("status") == "error" && !wait.isEmpty())
        thread.insert("model_wait", wait);
    else
        thread.remove("model_wait");
}

// A chat that went to status error (or whose wait may have ended): its record says whether it
// waits for its model. Read once for a burst.
void Backend::askModelWait(const QString &id) {
    m_modelWaitAsk.insert(id);
    if (!m_modelWaitTimer.isActive())
        m_modelWaitTimer.start();
}

void Backend::askModelWaits() {
    const QSet<QString> ids = std::exchange(m_modelWaitAsk, {});
    for (const QString &id : ids) {
        if (m_threads.value(id).toMap().value("status") != "error")
            continue;
        const int seq = ++m_modelWaitSeq;
        m_modelWaitAsking.insert(id, seq);
        call("GET", "/threads/" + id, {}, [this, id, seq](const QString &err, const QVariant &data) {
            if (m_modelWaitAsking.value(id) != seq)
                return; // (asked again since: that answer is the newer one)
            m_modelWaitAsking.remove(id);
            if (!err.isEmpty() || !m_threads.contains(id))
                return;
            QVariantMap t = m_threads.value(id).toMap();
            if (t.value("status") != "error")
                return; // (it went on meanwhile)
            const bool waited = waitsForModel(t);
            const QVariant was = t.value("model_wait");
            applyModelWait(t, data.toMap().value("thread").toMap());
            if (was == t.value("model_wait"))
                return;
            m_threads.insert(id, t);
            scheduleTree();
            if (id == m_threadId)
                emit threadChanged();
            if (waited && !t.contains("model_wait"))
                emit modelWaitEnded(id); // (given up: it failed after all)
        });
    }
}

void Backend::refreshQueued(const QString &id) {
    call("GET", "/threads/" + id, {}, [this, id](const QString &err, const QVariant &data) {
        if (err.isEmpty() && id == m_threadId)
            m_chat.setQueued(data.toMap().value("thread").toMap().value("queued").toList());
    });
}

// ---------- attachments ----------

int Backend::uploadAttachment(const QString &holder, const QString &fileUrl, const QString &name, const QJSValue &progress, const QJSValue &done) {
    const int handle = ++m_uploadSeq;
    QJSValue onDone = done, onProgress = progress;
    auto finish = [this, onDone](const QString &err, const QVariant &ref) mutable {
        if (onDone.isCallable() && m_engine)
            onDone.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), m_engine->toScriptValue(ref)});
    };
    auto *f = new QFile(QUrl(fileUrl).toLocalFile());
    if (QString err; !serverOk(&err)) {
        delete f;
        QTimer::singleShot(0, this, [finish, err]() mutable { finish(err, {}); });
        return handle;
    }
    if (gate(holder + "/attachments") != Gate::Go) { // (a chat is open: the levels are known)
        delete f;
        QTimer::singleShot(0, this, [finish]() mutable { finish(refusedText(), {}); });
        return handle;
    }
    if (holder.isEmpty() || !f->open(QIODevice::ReadOnly)) {
        delete f;
        QTimer::singleShot(0, this, [finish, err = tr("Can't read this file.")]() mutable { finish(err, {}); });
        return handle;
    }
    const qint64 size = f->size();
    if (size > smallUpload && m_uploadLimits.value("chunked").toBool()) { // large: in chunks, in its turn
        const QString path = f->fileName();
        delete f;
        auto *up = new ChunkedUpload(
            holder, path, name, size, qint64(m_uploadLimits.value("max_file").toDouble()),
            [this](const QString &method, const QString &p, const QByteArray &body, int timeoutMs, ChunkedUpload::Done d) {
                return sendRaw(method, p, body, timeoutMs, std::move(d));
            },
            this);
        m_chunked.insert(handle, up);
        m_chunkTurn.append(handle);
        QPointer<ChunkedUpload> self(up);
        auto report = [this, self, onProgress]() mutable {
            if (!self || !onProgress.isCallable() || !m_engine)
                return;
            const QVariantMap i = self->info();
            const double total = i.value("total").toDouble();
            onProgress.call({total > 0 ? i.value("sent").toDouble() / total : 0.0, m_engine->toScriptValue(i)});
        };
        connect(up, &ChunkedUpload::changed, this, report);
        connect(up, &ChunkedUpload::finished, this, [this, handle, self, finish](const QString &err, const QVariantMap &ref) mutable {
            m_chunked.remove(handle);
            m_chunkTurn.removeAll(handle);
            if (self)
                self->deleteLater();
            finish(err, err.isEmpty() ? QVariant(ref) : QVariant());
            nextChunked();
        });
        QTimer::singleShot(0, this, report); // (its chip says it waits its turn, or starts)
        nextChunked();
        return handle;
    }
    QUrl url(dialBase() + "/api/v1" + holder + "/attachments");
    url.setQuery("name=" + QString::fromLatin1(QUrl::toPercentEncoding(name)), QUrl::StrictMode);
    QNetworkRequest req = serverRequest(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
    req.setTransferTimeout(600000);
    const QString sentToken = m_device.token; // (which token this upload carries: a 401's answer to an older one is stale)
    QNetworkReply *reply = m_net.post(req, f);
    f->setParent(reply);
    m_uploads.insert(handle, reply);
    connect(reply, &QNetworkReply::uploadProgress, this, [onProgress](qint64 sent, qint64 total) mutable {
        if (onProgress.isCallable() && total > 0)
            onProgress.call({double(sent) / double(total)});
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, handle, finish, sentToken]() mutable {
        reply->deleteLater();
        m_uploads.remove(handle);
        if (reply->property("sbCancelled").toBool())
            return; // removed before it finished
        if (stalled(reply))
            return finish(tr("The upload timed out."), {});
        const QVariant json = QJsonDocument::fromJson(reply->readAll()).toVariant();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString err;
        if (status < 200 || status >= 300) {
            err = json.toMap().value("error").toString();
            if (err.isEmpty())
                err = reply->errorString();
            if (status == 401) // (the device check's refusal: the gate and the token, as every request's)
                deviceRefused(err, true, m_base, sentToken);
        }
        finish(err, err.isEmpty() ? json : QVariant());
    });
    return handle;
}

void Backend::cancelUpload(int handle) {
    if (QPointer<ChunkedUpload> up = m_chunked.take(handle)) { // (stopped, and the partial file deleted on the server)
        m_chunkTurn.removeAll(handle);
        up->cancel();
        up->deleteLater();
        nextChunked();
        return;
    }
    if (QNetworkReply *r = m_uploads.take(handle)) {
        r->setProperty("sbCancelled", true);
        r->abort();
    }
}

// one chunked upload at a time: a phone's or a home line's uplink isn't split between files
void Backend::nextChunked() {
    for (int h : std::as_const(m_chunkTurn))
        if (const auto up = m_chunked.value(h); up && up->state() != ChunkedUpload::State::Queued)
            return; // (one is under way)
    for (int h : std::as_const(m_chunkTurn))
        if (const auto up = m_chunked.value(h); up && up->state() == ChunkedUpload::State::Queued)
            return up->start();
}

QVariantMap Backend::olderServerLimits() {
    return {{"max_file", double(smallUpload)}, {"max_message", 50.0 * 1024 * 1024}, {"max_files", 10}, {"chunk", 8.0 * 1024 * 1024}, {"chunked", false}};
}

void Backend::loadUploadLimits() {
    callStatus("GET", "/uploads/limits", {}, [this](int status, const QString &err, const QVariant &data) {
        if (status == 0)
            return; // (not reached: what was known stays)
        const QVariantMap m = data.toMap();
        const double file = m.value("max_file").toDouble(), message = m.value("max_message").toDouble();
        QVariantMap limits = olderServerLimits();
        // (anything but a whole answer is an older server's: its 404, or a page a proxy made)
        if (status == 200 && err.isEmpty() && file >= double(smallUpload) && message >= file) {
            const int files = m.value("max_files").toInt();
            const double chunk = m.value("chunk").toDouble();
            limits = {{"max_file", file}, {"max_message", message}, {"max_files", files > 0 ? files : 10},
                      {"chunk", chunk > 0 ? chunk : 8.0 * 1024 * 1024}, {"chunked", true}};
        }
        if (limits != m_uploadLimits) {
            m_uploadLimits = limits;
            emit uploadLimitsChanged();
        }
    });
}

QNetworkReply *Backend::sendRaw(const QString &method, const QString &path, const QByteArray &body, int timeoutMs, ChunkedUpload::Done done,
                                const QByteArray &type) {
    auto unreached = [this, done] {
        QTimer::singleShot(0, this, [done] { // (answered later, as a request would be)
            if (done)
                done(0, {}, false);
        });
    };
    if (QString err; !m_baseChecked || !serverOk(&err)) {
        unreached();
        return nullptr;
    }
    switch (gate(path)) {
    case Gate::Wait:
        QTimer::singleShot(100, this, [this, method, path, body, timeoutMs, done, type] { sendRaw(method, path, body, timeoutMs, done, type); });
        return nullptr;
    case Gate::Refused:
        unreached();
        return nullptr;
    case Gate::Go:
        break;
    }
    if (method != "GET")
        ++m_changes;
    QNetworkRequest req = serverRequest(QUrl(dialBase() + "/api/v1" + path));
    req.setHeader(QNetworkRequest::ContentTypeHeader, !type.isEmpty() ? type : method == "PATCH" ? QByteArray("application/octet-stream") : QByteArray("application/json"));
    req.setTransferTimeout(timeoutMs);
    const QString sentToken = m_device.token; // (which token this chunk carries: a 401's answer to an older one is stale)
    QNetworkReply *reply = m_net.sendCustomRequest(req, method.toUtf8(), body);
    connect(reply, &QNetworkReply::finished, this, [this, reply, done, sentToken] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QVariant json = QJsonDocument::fromJson(reply->read(1 << 20)).toVariant();
        if (status == 401) // (the device check's refusal: the gate and the token, as every request's)
            deviceRefused(json.toMap().value("error").toString(), true, m_base, sentToken);
        if (done)
            done(status, json, status > 0);
    });
    return reply;
}

void Backend::deleteAttachment(const QString &holder, const QString &sha) {
    static const QRegularExpression hex("^[0-9a-f]{64}$");
    if (!holder.isEmpty() && hex.match(sha).hasMatch())
        call("DELETE", holder + "/attachments/" + sha, {});
}

QVariantMap Backend::localFile(const QString &fileUrl) const {
    const QUrl url(fileUrl);
    const QFileInfo fi(url.isLocalFile() ? url.toLocalFile() : fileUrl);
    static const QMimeDatabase db;
    return {{"url", QUrl::fromLocalFile(fi.absoluteFilePath()).toString()}, {"name", fi.fileName()}, {"size", fi.size()},
            {"mime", fi.isFile() ? db.mimeTypeForFile(fi).name() : QString()}, {"dir", fi.isDir()}, {"exists", fi.exists()}};
}

QVariantList Backend::pasteFiles() {
    const QMimeData *md = QGuiApplication::clipboard()->mimeData();
    if (!md)
        return {};
    QVariantList out;
    QList<QUrl> urls = md->urls(); // files copied in a file manager
    if (urls.isEmpty()) // (only in file managers' own format: Clipboard::copyImage)
        for (const QByteArray &line : md->data(QStringLiteral("x-special/gnome-copied-files")).split('\n').mid(1))
            urls << QUrl::fromEncoded(line.trimmed());
    for (const QUrl &u : std::as_const(urls))
        if (u.isLocalFile())
            out << localFile(u.toString());
    if (!out.isEmpty())
        return out;
    if (md->hasText()) // text with a picture of it (an office app) pastes as text
        return {};
    const QImage img = md->hasImage() ? qvariant_cast<QImage>(md->imageData()) : QImage::fromData(md->data(QStringLiteral("image/png")));
    if (img.isNull())
        return {};
    // into the attachment cache, which forgets it in two weeks
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/attachments";
    QDir().mkpath(dir);
    const QString path = dir + "/pasted-" + QString::number(QDateTime::currentMSecsSinceEpoch()) + ".png";
    if (!img.save(path, "PNG"))
        return {};
    QVariantMap f = localFile(QUrl::fromLocalFile(path).toString());
    f.insert("name", tr("Pasted image %1.png").arg(QDateTime::currentDateTime().toString("HH.mm.ss")));
    return {f};
}

void Backend::openMain() {
    const QScopedValueRollback opening(m_projectOpening, true);
    if (const QString main = mainOf(m_projectId); !main.isEmpty()) {
        selectThread(main);
        findMain(false);
    } else {
        findMain(true);
    }
}

// Finds (or creates) the open project's chat. Unless asked to, it doesn't take over from a
// chat the user opened while the request was out.
void Backend::findMain(bool open) {
    if (m_projectId.isEmpty())
        return;
    const QString pid = m_projectId;
    call("POST", "/projects/" + pid + "/main", {}, [this, pid, open](const QString &err, const QVariant &data) {
        if (pid != m_projectId)
            return;
        if (m_mainError != err) {
            m_mainError = err;
            emit mainErrorChanged();
        }
        if (!err.isEmpty())
            return;
        const QVariantMap t = data.toMap();
        const QString id = t.value("id").toString();
        if (!m_threads.contains(id))
            m_threads.insert(id, t);
        scheduleTree();
        if (open || m_threadId.isEmpty()) {
            const QScopedValueRollback opening(m_projectOpening, true);
            m_autoSelecting = !open;
            selectThread(id);
            m_autoSelecting = false;
        }
    });
}

void Backend::loadConnections() {
    loadShared("/connections", [this](const QString &err, const QVariant &data) {
        if (err.isEmpty()) {
            m_connections = data.toList();
            emit connectionsChanged();
        }
    });
}

void Backend::connectGitHub(const QString &name, const QJSValue &callback) {
    QVariantMap body;
    if (!name.trimmed().isEmpty())
        body.insert("name", name.trimmed());
    QJSValue fn = callback;
    // (an owner+confirm route: when the server holds it, the confirmation dialog answers for
    // it — the QML side hears the outcome, never the 409)
    auto done = [this, fn](int status, const QString &err, const QVariant &data) {
        // (the QML side filters "cancelled" — the form it came from stays, as it was; nothing was created)
        if (fn.isCallable())
            fn.call({QJSValue(status), err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err)});
        else if (!err.isEmpty() && err != QStringLiteral("cancelled"))
            emit toast(err);
        if (!err.isEmpty())
            return;
        // Our own setup page on the daemon, which hands over to github.com.
        const QUrl u(data.toMap().value("url").toString());
        if (u.scheme() == "https" || u.host() == QUrl(m_base).host()) // GitHub, or the server's own setup page
            QDesktopServices::openUrl(u);
        emit toast(tr("Finish in your browser: create the app, then pick repositories."));
    };
    callKeyed("POST", "/connections/github", body, "confirm_required",
              [this, done](int status, const QString &err, const QVariant &data, const QByteArray &sent) {
                  if (status == 409 && err == "confirm_required")
                      return holdConfirmed(m_base, dialBase(), "POST", "/connections/github", tr("Connect a GitHub account"), sent, "application/json", done);
                  done(status, err, data);
              });
}

namespace {
// One OpenRouter sign-in: the server's nonce for it once known, whether it has ended, and
// whom to tell.
struct OpenRouterSignIn {
    QString nonce;
    bool ended = false;
    QJSValue callback;
};
}

void Backend::connectOpenRouter(const QString &providerId, const QString &name, const QJSValue &callback) {
    cancelOpenRouter(); // a sign-in already under way ends (its callback hears "cancelled")
    auto *auth = new LoopbackAuth(this);
    m_orAuth = auth;
    auto si = std::make_shared<OpenRouterSignIn>();
    si->callback = callback;
    // The end of this sign-in, whichever way it ends, once: the server forgets its verifier
    // (unless the code was handed over), the listener goes, and the caller hears.
    auto finish = [this, auth, si](const QString &err, const QVariant &data) {
        if (si->ended)
            return;
        si->ended = true;
        if (!err.isEmpty() && !si->nonce.isEmpty())
            call("DELETE", "/openrouter/auth/" + si->nonce, {});
        if (m_orAuth == auth) {
            m_orAuth = nullptr;
            setOrStep("");
        }
        auth->deleteLater();
        if (si->callback.isCallable() && m_engine)
            si->callback.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), m_engine->toScriptValue(data)});
    };
    // connected before it listens: a timeout or cancel can't go unheard
    connect(auth, &LoopbackAuth::failed, this, [finish](const QString &why) { finish(why, {}); });
    connect(auth, &LoopbackAuth::received, this, [this, finish, si, providerId, name](const QString &code) {
        if (si->ended)
            return;
        setOrStep("finishing");
        // (an owner+confirm route: the dialog answers for it, and the 201's body is the provider's)
        auto connected = [this, finish](const QString &err, const QVariant &data) {
            finish(err, data);
            if (err.isEmpty())
                refresh();
        };
        callKeyed("POST", "/openrouter/connect", QVariantMap{{"state", si->nonce}, {"code", code}, {"provider_id", providerId}, {"name", name}},
                  "confirm_required",
                  [this, connected](int status, const QString &err, const QVariant &data, const QByteArray &sent) {
                      if (status == 409 && err == "confirm_required")
                          return holdConfirmed(m_base, dialBase(), "POST", "/openrouter/connect", tr("Connect OpenRouter"), sent, "application/json",
                                               [connected](int, const QString &e, const QVariant &d) { connected(e, d); });
                      connected(err, data);
                  });
    });
    if (!auth->listen()) {
        finish(tr("Couldn't open a local port for the browser to come back to."), {});
        return;
    }
    setOrStep("starting");
    // (an owner+confirm route: the dialog answers for it before the sign-in starts)
    auto starting = [this, auth, si, finish](const QString &err, const QVariant &data) {
        const QVariantMap m = data.toMap();
        const QString nonce = m.value("state").toString();
        if (si->ended) { // cancelled or superseded meanwhile: the server forgets this one too
            if (!nonce.isEmpty())
                call("DELETE", "/openrouter/auth/" + nonce, {});
            return;
        }
        if (!err.isEmpty()) {
            finish(err, {});
            return;
        }
        si->nonce = nonce;
        const QUrl page(m.value("url").toString());
        const QString back = m.value("callback_url").toString();
        // only OpenRouter's own page, sending the browser back to this listener's path
        if (page.scheme() != "https" || page.host() != "openrouter.ai" || nonce.isEmpty() || back != auth->callbackBase() + "/" + nonce) {
            finish(tr("The server sent an unexpected sign-in address."), {});
            return;
        }
        auth->expectPath("/callback/" + nonce);
        setOrStep("browser");
        if (!QDesktopServices::openUrl(page))
            emit toast(tr("Couldn't open the browser."));
    };
    callKeyed("POST", "/openrouter/auth", QVariantMap{{"callback_url", auth->callbackBase()}}, "confirm_required",
              [this, starting](int status, const QString &err, const QVariant &data, const QByteArray &sent) {
                  if (status == 409 && err == "confirm_required")
                      return holdConfirmed(m_base, dialBase(), "POST", "/openrouter/auth", tr("Connect OpenRouter"), sent, "application/json",
                                           [starting](int, const QString &e, const QVariant &d) { starting(e, d); });
                  starting(err, data);
              });
}

void Backend::cancelOpenRouter() {
    if (m_orAuth)
        m_orAuth->cancel(); // ends it through its own finish: callback, server state, listener
}

// ---------- the ChatGPT plan ----------

void Backend::finishChatGpt(const QString &err, const QVariant &data) {
    if (!err.isEmpty() && !m_gptState.isEmpty())
        call("DELETE", "/chatgpt-plan/auth/" + QString::fromUtf8(QUrl::toPercentEncoding(m_gptState)), {});
    m_gptState.clear();
    if (LoopbackAuth *auth = m_gptAuth) {
        m_gptAuth = nullptr;
        auth->answer(err.isEmpty(), err.isEmpty() ? tr("ChatGPT is connected") : tr("Not connected"),
                     err.isEmpty() ? tr("You can close this tab and go back to Switchboard.") : tr("You can close this tab: Switchboard says what happened."));
        auth->disconnect(this);
        auth->cancel();
        QTimer::singleShot(5000, auth, &QObject::deleteLater); // (its last page is on its way)
    }
    setGptStep("");
    QJSValue cb = m_gptDone;
    m_gptDone = QJSValue();
    if (cb.isCallable() && m_engine)
        cb.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), m_engine->toScriptValue(data)});
}

// Sends the browser to a sign-in page the server named: OpenAI's own only (or this computer,
// a stand-in for development).
bool Backend::openChatGptPage(const QVariantMap &m) {
    const QUrl page(m.value("url").toString());
    m_gptState = m.value("state").toString();
    const bool standIn = page.scheme() == "http" && page.host() == "127.0.0.1";
    if (m_gptState.isEmpty() || !page.userInfo().isEmpty() || !(standIn || (page.scheme() == "https" && page.host() == "auth.openai.com"))) {
        finishChatGpt(tr("The server sent an unexpected sign-in address."), {});
        return false;
    }
    m_gptAuth->expectState(m_gptState);
    if (!m_gptAuth->sendOn(page) && !QDesktopServices::openUrl(page))
        emit toast(tr("Couldn't open the browser."));
    setGptStep("browser");
    return true;
}

void Backend::connectChatGptPlan(bool otherAccount, const QJSValue &done) {
    cancelChatGptPlan();
    auto *auth = new LoopbackAuth(this);
    auth->holdReply();
    m_gptAuth = auth;
    m_gptDone = done;
    connect(auth, &LoopbackAuth::failed, this, [this](const QString &why) { finishChatGpt(why, {}); });
    connect(auth, &LoopbackAuth::receivedQuery, this, [this](const QVariantMap &q) {
        completeChatGpt(q.value("error").toString(),
                        {{"state", q.value("state")}, {"code", q.value("code")}, {"client_id", q.value("client_id")}, {"iss", q.value("iss")}, {"error", q.value("error")}});
    });
    if (!auth->listen(10 * 60 * 1000)) {
        finishChatGpt(tr("Couldn't open a local port for the browser to come back to."), {});
        return;
    }
    setGptStep("starting");
    call("POST", "/chatgpt-plan/auth", QVariantMap{{"callback", auth->callbackUrl()}, {"other_account", otherAccount}},
         [this, auth = QPointer(auth)](const QString &err, const QVariant &data) {
        if (!auth || m_gptAuth != auth) { // given up meanwhile: the server forgets it too
            if (const QString state = data.toMap().value("state").toString(); !state.isEmpty())
                call("DELETE", "/chatgpt-plan/auth/" + QString::fromUtf8(QUrl::toPercentEncoding(state)), {});
            return;
        }
        if (!err.isEmpty())
            finishChatGpt(err, {});
        else
            openChatGptPage(data.toMap());
    });
}

// What the browser came back with, handed to the server, which does the exchange.
void Backend::completeChatGpt(const QString &refusal, const QVariantMap &body) {
    if (refusal == "access_denied") { // (nothing to exchange, so nothing to confirm)
        call("DELETE", "/chatgpt-plan/auth/" + QString::fromUtf8(QUrl::toPercentEncoding(m_gptState)) + "?declined=true", {});
        m_gptState.clear();
        finishChatGpt(tr("You didn't allow Switchboard to use your ChatGPT plan, so nothing was connected."), {});
        return;
    }
    setGptStep("finishing");
    auto answered = [this, auth = m_gptAuth](int status, const QString &err, const QVariant &data) {
        if (!auth || m_gptAuth != auth)
            return;
        if (err.isEmpty() && status == 202) { // OpenAI wants its page passed once more
            openChatGptPage(data.toMap());
            return;
        }
        if (err.isEmpty())
            m_gptState.clear(); // (used up; after an error the server may still hold it)
        finishChatGpt(err, data);
        if (err.isEmpty())
            refresh();
    };
    callKeyed("POST", "/chatgpt-plan/connect", body, "confirm_required",
              [this, answered](int status, const QString &err, const QVariant &data, const QByteArray &sent) {
                  if (status == 409 && err == "confirm_required")
                      return holdConfirmed(m_base, dialBase(), "POST", "/chatgpt-plan/connect", tr("Connect your ChatGPT plan"), sent, "application/json", answered);
                  answered(status, err, data);
              });
}

void Backend::cancelChatGptPlan() {
    if (m_gptAuth)
        finishChatGpt(QStringLiteral("cancelled"), {});
}

QString Backend::pasteChatGptPlan(const QString &address) {
    if (m_gptStep != "browser")
        return {};
    const QUrl url(address.trimmed());
    QString rest = url.fragment(QUrl::FullyEncoded);
    if (rest.startsWith('?'))
        rest.remove(0, 1);
    const QUrlQuery query(url), fragment(rest); // (the server reads both too)
    auto value = [&](const QString &key) {
        const QString v = query.queryItemValue(key, QUrl::FullyDecoded);
        return v.isEmpty() ? fragment.queryItemValue(key, QUrl::FullyDecoded) : v;
    };
    if (value("state").isEmpty() || (value("code").isEmpty() && value("error").isEmpty()))
        return tr("That isn't the whole address the browser ended on: it has code=… and state=… in it.");
    if (value("state") != m_gptState)
        return tr("That address belongs to another sign-in. Paste the one the browser ended on now.");
    m_gptAuth->pause(); // (the browser may still come back)
    completeChatGpt(value("error"), {{"state", m_gptState}, {"redirect", address.trimmed()}});
    return {};
}

// ---------- connected tools ----------

void Backend::loadMcpServers() {
    if (!ownerSurface())
        return;
    loadShared("/mcp/servers", [this](const QString &err, const QVariant &data) {
        if (err.isEmpty() && ownerSurface() && data.toList() != m_mcpServers) {
            m_mcpServers = data.toList();
            ChatModel::setMcpNames(m_mcpServers); // (the transcript says "Using Jira")
            emit mcpServersChanged();
        }
    });
}

void Backend::finishMcp(const QString &err, const QVariant &data) {
    if (!err.isEmpty() && !m_mcpState.isEmpty() && err != "finished")
        call("DELETE", "/mcp/auth/" + QString::fromUtf8(QUrl::toPercentEncoding(m_mcpState)), {});
    if (m_mcpAuth) {
        m_mcpAuth->disconnect(this);
        m_mcpAuth->cancel();
        m_mcpAuth->deleteLater();
        m_mcpAuth = nullptr;
    }
    m_mcpState.clear();
    m_mcpUrl.clear();
    setMcpStep("");
    QJSValue cb = m_mcpDone;
    m_mcpDone = QJSValue();
    if (cb.isCallable() && m_engine)
        cb.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), m_engine->toScriptValue(data)});
    loadMcpServers();
    loadInbox();
}

void Backend::completeMcp(const QVariantMap &body) {
    setMcpStep("finishing");
    call("POST", "/mcp/auth/complete", body, [this](const QString &err, const QVariant &data) {
        m_mcpState.clear(); // used up either way
        finishMcp(err, data);
    });
}

void Backend::connectMcp(const QString &serverId, const QJSValue &scopes, const QJSValue &done) {
    if (!m_mcpStep.isEmpty())
        finishMcp(QStringLiteral("cancelled"), {});
    auto *auth = new LoopbackAuth(this);
    m_mcpAuth = auth;
    m_mcpDone = done;
    connect(auth, &LoopbackAuth::failed, this, [this, auth](const QString &why) {
        if (m_mcpAuth == auth)
            finishMcp(why, {});
    });
    connect(auth, &LoopbackAuth::receivedQuery, this, [this, auth](const QVariantMap &q) {
        if (m_mcpAuth != auth)
            return;
        QVariantMap body{{"state", q.value("state")}, {"code", q.value("code")}, {"error", q.value("error")}};
        if (q.value("has_iss").toBool()) // (present, even empty: the server tells them apart)
            body.insert("iss", q.value("iss"));
        completeMcp(body);
    });
    // 33418 first (what a pre-registered client is registered with), else a random port
    if (!auth->listen(10 * 60 * 1000, 33418)) {
        finishMcp(tr("Couldn't open a local port for the browser to come back to."), {});
        return;
    }
    setMcpStep("starting");
    QJSValue scopesCb = scopes;
    call("POST", "/mcp/servers/" + serverId + "/auth", QVariantMap{{"callback_url", auth->callbackUrl()}},
         [this, auth, scopesCb](const QString &err, const QVariant &data) mutable {
        if (m_mcpAuth != auth)
            return;
        const QVariantMap m = data.toMap();
        if (!err.isEmpty()) {
            if (scopesCb.isCallable() && m_engine)
                scopesCb.call({QJSValue(err), QJSValue()});
            finishMcp(err, {});
            return;
        }
        const QUrl page(m.value("url").toString());
        m_mcpState = m.value("state").toString();
        if (page.scheme() != "https" && !(page.scheme() == "http" && (page.host() == "127.0.0.1" || page.host() == "localhost"))) {
            finishMcp(tr("The server sent an unexpected sign-in address."), {});
            return;
        }
        if (m_mcpState.isEmpty() || m.value("callback_url").toString() != auth->callbackUrl()) {
            finishMcp(tr("The server sent an unexpected sign-in address."), {});
            return;
        }
        m_mcpUrl = page.toString();
        auth->expectState(m_mcpState);
        setMcpStep("scopes");
        if (scopesCb.isCallable() && m_engine)
            scopesCb.call({QJSValue(QJSValue::NullValue), m_engine->toScriptValue(data)});
    });
}

void Backend::continueMcp() {
    if (m_mcpStep != "scopes" || m_mcpUrl.isEmpty())
        return;
    setMcpStep("browser");
    if (!openLink(m_mcpUrl))
        emit toast(tr("Couldn't open the browser: paste the address instead."));
}

void Backend::cancelMcp() {
    if (!m_mcpStep.isEmpty())
        finishMcp(QStringLiteral("cancelled"), {});
}

void Backend::pasteMcp(const QString &address) {
    if (m_mcpState.isEmpty())
        return;
    if (m_mcpAuth) { // the listener is no longer needed
        m_mcpAuth->disconnect(this);
        m_mcpAuth->cancel();
        m_mcpAuth->deleteLater();
        m_mcpAuth = nullptr;
    }
    completeMcp(QVariantMap{{"state", m_mcpState}, {"redirect", address.trimmed()}});
}

void Backend::approveAlways(const QString &inboxId) {
    sendAnswer(inboxId, "always", {{"text", "approve"}, {"always", true}});
}

void Backend::stop(bool tree) {
    if (m_threadId.isEmpty())
        return;
    call("POST", "/threads/" + m_threadId + "/stop" + (tree ? "?tree=1" : ""), {}, [this](const QString &err, const QVariant &) {
        if (!err.isEmpty())
            emit toast(err);
    });
}

void Backend::setModel(const QString &modelId, const QVariant &effort) {
    if (m_threadId.isEmpty())
        return;
    QVariantMap body;
    if (!modelId.isEmpty())
        body.insert("model_id", modelId);
    if (effort.isValid() && !effort.isNull())
        body.insert("effort", effort.toString());
    if (body.isEmpty())
        return;
    m_settingModel = true;
    emit settingModelChanged();
    call("PATCH", "/threads/" + m_threadId, body, [this](const QString &err, const QVariant &data) {
        m_settingModel = false;
        emit settingModelChanged();
        if (!err.isEmpty()) {
            emit toast(err);
            return;
        }
        const QVariantMap t = data.toMap();
        QVariantMap cur = m_threads.value(t.value("id").toString()).toMap();
        cur.insert("model_id", t.value("model_id"));
        cur.insert("effort", t.value("effort").toString()); // (kept, or cleared when the new model hasn't the level)
        m_threads.insert(t.value("id").toString(), cur);
        scheduleTree();
        emit threadChanged();
    });
}

void Backend::setEffort(const QString &effort) { setModel(QString(), effort); }

void Backend::answer(const QString &inboxId, const QString &text) {
    sendAnswer(inboxId, text, {{"text", text}});
}

// One answer at a time per item; the server's word settles it, or gives the card back.
void Backend::sendAnswer(const QString &inboxId, const QString &shown, const QVariantMap &body) {
    if (inboxId.isEmpty() || m_answering.contains(inboxId))
        return;
    m_answering.insert(inboxId, shown);
    emit answeringChanged();
    call("POST", "/inbox/" + inboxId + "/answer", body, [this, inboxId, sentAt = m_changes](const QString &err, const QVariant &) {
        // answered already (on another device, or twice) or gone: settled as well; so is one the
        // stream settled meanwhile, whatever became of this request
        if (!err.isEmpty() && err != "version conflict" && err != "not found" && !settledSince(inboxId, sentAt)) {
            emit toast(tr("Not answered: %1").arg(err));
        } else {
            m_drafts.remove(inboxId);
            m_unlisted.insert(inboxId, ++m_changes); // (its answer event may still be on its way)
            inboxSettled(inboxId);
        }
        m_answering.remove(inboxId); // (after the card is settled: its buttons don't come back for a moment)
        emit answeringChanged();
        loadInbox();
    });
}

// It waits no more: off every list now, not when they're next read.
void Backend::inboxSettled(const QString &inboxId) {
    if (inboxId.isEmpty())
        return;
    m_settled.insert(inboxId, ++m_changes);
    if (m_inbox.removeIf([&](const QVariant &i) { return i.toMap().value("id") == inboxId; }) > 0)
        emit inboxChanged();
    const quint64 before = m_changes - 1;
    if (QVariantMap next = m_workView; !next.isEmpty()) {
        dropSettled(next, "cards", before);
        if (next != m_workView) {
            m_workView = next;
            emit workChanged();
        }
    }
    QVariantMap all = m_workAll;
    QVariantList projects = all.value("projects").toList();
    for (QVariant &v : projects) {
        QVariantMap p = v.toMap();
        dropSettled(p, "rows", before);
        v = p;
    }
    if (all.isEmpty() || projects == all.value("projects").toList())
        return;
    all["projects"] = projects;
    m_workAll = all;
    emit workAllChanged();
}

void Backend::openArtifact(const QString &id, int version, bool fromLink, bool user) {
    const QString path = "/artifacts/" + id + (version > 0 ? "?version=" + QString::number(version) : QString());
    const quint64 click = user ? ++m_artifactClicks : 0;
    int listed = 0;
    if (user) {
        // the view opens now, on its list, while the artifact comes (Main.qml): a canvas is a
        // large answer, and nothing showed until all of it was there
        QString kind;
        for (const auto &a : std::as_const(m_artifacts)) {
            const QVariantMap m = a.toMap();
            if (m.value("id") == id) {
                kind = m.value("kind").toString();
                listed = m.value("version").toInt();
                break;
            }
        }
        emit artifactOpening(id, kind);
        // A version fetched before is shown from memory: the one asked for, or, for the artifact
        // itself, the one the list says is the newest. (A refresh, user false, always asks.)
        const auto hit = m_artifactCache.constFind(id + "@" + QString::number(version > 0 ? version : listed));
        if ((version > 0 || listed > 0) && hit != m_artifactCache.constEnd()
            && !(fromLink && hit->value("project_id").toString() != m_projectId)) {
            const QVariantMap data = *hit;
            QTimer::singleShot(0, this, [this, data, click] { // (answered later, as a fetch would be)
                if (click == m_artifactClicks)
                    showArtifact(data, true);
            });
            return;
        }
    }
    callStatus("GET", path, {}, [this, id, fromLink, user, click, held = m_artifactHeld, drops = m_artifactDrops](int status, const QString &err, const QVariant &data) {
        if (user && click != m_artifactClicks)
            return; // (a later click, or the view hid while this one was on its way)
        if (!err.isEmpty()) {
            if (status == 404) { // an old card or link: it was deleted
                artifactsAreGone({id});
                emit toast(tr("This artifact was deleted."));
                if (m_artifact.value("id") == id)
                    closeArtifact();
            } else {
                emit toast(err);
            }
            if (user)
                emit artifactOpenFailed(id);
            return;
        }
        if (fromLink && data.toMap().value("project_id").toString() != m_projectId) {
            emit toast(tr("That artifact belongs to another project."));
            if (user)
                emit artifactOpenFailed(id);
            return;
        }
        if (drops == m_artifactDrops) // (asked before word of a change came: perhaps the version before it)
            cacheArtifact(data.toMap());
        // A refresh (not a click) answers for the artifact that was open when it was asked:
        // closed or swapped for another meanwhile, it must not bring this one back.
        // Nor replace the version the user began to comment on since (asked while held, it's the user's step).
        if (!user && (m_artifact.value("id").toString() != id || (m_artifactHeld && !held && data.toMap().value("version") != m_artifact.value("version"))))
            return;
        showArtifact(data.toMap(), user);
    });
}

void Backend::showArtifact(const QVariantMap &data, bool user) {
    const QVariantMap prev = m_artifact;
    m_artifact = data;
    // (the reopen guard in Main.qml tells a click from a server-side refresh: only a click
    // stamps userOpen, so a refresh landing while the large view dismisses cannot undo it)
    m_artifact.insert("userOpen", user);
    // "latest" never goes backwards: list refreshes and opens can arrive in any order.
    int latest = m_artifact.value("version").toInt();
    if (prev.value("id") == m_artifact.value("id"))
        latest = std::max(latest, prev.value("latest").toInt());
    for (const auto &a : std::as_const(m_artifacts))
        if (a.toMap().value("id") == m_artifact.value("id"))
            latest = std::max(latest, a.toMap().value("version").toInt());
    m_artifact.insert("latest", latest);
    emit artifactChanged();
}

void Backend::cacheArtifact(const QVariantMap &a) {
    const QString id = a.value("id").toString();
    const int version = a.value("version").toInt();
    if (id.isEmpty() || version <= 0)
        return;
    const QString key = id + "@" + QString::number(version);
    QVariantMap kept = a;
    kept.remove("userOpen");
    kept.remove("latest");
    m_artifactCache.insert(key, kept);
    m_artifactCacheOrder.removeAll(key);
    m_artifactCacheOrder.append(key);
    // the last eight, and at most about 24 MB of text (the strings are shared with what shows)
    qsizetype size = 0;
    for (const QString &k : std::as_const(m_artifactCacheOrder)) {
        const QVariantMap &m = m_artifactCache[k];
        size += m.value("content").toString().size() + m.value("page").toString().size();
    }
    while (m_artifactCacheOrder.size() > 8 || (size > 12 * 1024 * 1024 && m_artifactCacheOrder.size() > 1)) {
        const QVariantMap gone = m_artifactCache.take(m_artifactCacheOrder.takeFirst());
        size -= gone.value("content").toString().size() + gone.value("page").toString().size();
    }
}

void Backend::dropArtifactCache(const QString &id) {
    ++m_artifactDrops;
    const QString of = id + "@";
    for (qsizetype i = m_artifactCacheOrder.size() - 1; i >= 0; --i)
        if (m_artifactCacheOrder.at(i).startsWith(of))
            m_artifactCache.remove(m_artifactCacheOrder.takeAt(i));
}

void Backend::artifactsAreGone(const QStringList &ids) {
    if (ids.isEmpty())
        return;
    for (const QString &id : ids) {
        dropArtifactCache(id);
        removeVideoNotes(id); // (a video's notes on this computer go with it)
        removeCanvasNotes(id);
    }
    m_chat.markArtifactsDeleted(ids);
    emit artifactsGone(ids);
}

void Backend::fetchArtifact(const QString &id, int version, const QJSValue &callback) {
    QJSValue fn = callback;
    callStatus("GET", "/artifacts/" + id + (version > 0 ? "?version=" + QString::number(version) : QString()), {},
               [this, id, fn](int status, const QString &err, const QVariant &data) mutable {
                   if (status == 404)
                       artifactsAreGone({id});
                   if (fn.isCallable() && m_engine)
                       fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), m_engine->toScriptValue(data)});
               });
}

void Backend::closeArtifact() {
    m_artifact.clear();
    emit artifactChanged();
}

// baseVersion is the version the user started editing from, so an agent update made
// meanwhile is detected (409) instead of silently overwritten.
void Backend::saveArtifact(const QString &content, int baseVersion) {
    if (m_artifact.isEmpty())
        return;
    const QString id = m_artifact.value("id").toString();
    call("PUT", "/artifacts/" + id, QVariantMap{{"content", content}, {"base_version", baseVersion}},
         [this, id](const QString &err, const QVariant &data) {
             if (!err.isEmpty()) {
                 call("GET", "/artifacts/" + id, {}, [this, err](const QString &, const QVariant &cur) {
                     emit artifactSaveFailed(err, cur.toMap().value("version").toInt());
                 });
                 return;
             }
             m_artifact = data.toMap();
             const QString refused = m_artifact.take("canvas_refused").toString();
             m_artifact.insert("latest", m_artifact.value("version"));
             emit artifactChanged();
             emit artifactSaved(m_artifact.value("version").toInt(), refused);
             loadArtifacts();
         });
}

// QML's network access goes through GuardedNetworkAccessManager, which only fetches blobs.
QString Backend::blobUrl(const QString &sha) const { return dialBase() + "/api/v1/blobs/" + sha; }

QUrl Backend::videoUrl(const QString &sha, const QString &name) {
    QUrl url;
    url.setScheme(videoScheme);
    url.setPath("/" + sha + "/" + QString(name).replace('/', '_'));
    return url;
}

QString Backend::posterUrl(const QString &sha) const {
    static const QRegularExpression hex("^[0-9a-f]{64}$");
    return hex.match(sha).hasMatch() ? "image://poster/" + sha : QString();
}

void Backend::setEngine(QJSEngine *engine) {
    m_engine = engine;
    if (auto *qml = qobject_cast<QQmlEngine *>(engine); qml && !qml->imageProvider("poster")) {
        qml->addImageProvider("poster", new BlobImageProvider(this, BlobImageProvider::Poster));
        qml->addImageProvider("picture", new BlobImageProvider(this, BlobImageProvider::Picture));
    }
}

// The attachment cache keeps what was opened in the last two weeks, at most `most` bytes of it,
// the longest unused going first (the server has it all).
void Backend::pruneCache(qint64 most) {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/attachments";
    const QDateTime cutoff = QDateTime::currentDateTime().addDays(-14);
    qint64 size = 0;
    for (const QFileInfo &f : QDir(dir).entryInfoList(QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDir::Time)) {
        size += f.size();
        if (size > most || (f.lastModified() < cutoff && f.lastRead() < cutoff)) {
            size -= f.size();
            QFile::remove(f.absoluteFilePath());
        }
    }
}

QString Backend::blobPath(const QString &sha, const QString &name) {
    static const QRegularExpression unsafe("[^A-Za-z0-9._-]");
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/attachments/" + sha + "-" + QString(name).replace(unsafe, "_").right(80);
}

// Downloads a blob once into the cache, for everyone who asks meanwhile; streaming: hears of it on its way.
void Backend::cacheBlob(const QString &sha, const QString &name, std::function<void(const QString &path)> done,
                        std::function<void(const QString &error)> failed, std::function<void(qint64, qint64)> progress, int handle,
                        std::function<void(const std::shared_ptr<BlobParts> &)> streaming, bool persists) {
    static const QRegularExpression hex("^[0-9a-f]{64}$");
    auto fail = [this, failed](const QString &why) {
        m_blobStatus = 0;
        if (failed)
            failed(why);
        else
            emit toast(tr("Couldn't download the file: %1").arg(why));
    };
    if (!hex.match(sha).hasMatch()) {
        m_blobStatus = 0;
        if (failed)
            failed(tr("not a file id"));
        return;
    }
    const QString path = blobPath(sha, name), dir = QFileInfo(path).path();
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    if (QFile::exists(path)) {
        QFile f(path); // used again: kept two more weeks
        if (f.open(QIODevice::ReadWrite))
            f.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
        done(path);
        return;
    }
    const BlobWaiter waiter{handle, done, failed ? failed : std::function<void(const QString &)>(fail), progress, bool(streaming) || persists};
    if (BlobJob *job = m_blobJobs.value(path)) { // (on its way already: wait for it too)
        job->waiters.append(waiter);
        const std::shared_ptr<BlobParts> parts = job->parts;
        if (progress && parts->received() > 0)
            progress(parts->received(), parts->total());
        if (streaming)
            streaming(parts);
        return;
    }
    if (QString err; !serverOk(&err))
        return fail(err);
    switch (gate("/blobs/" + sha)) {
    case Gate::Wait:
        if (handle)
            m_blobsHeld.insert(handle);
        return void(QTimer::singleShot(100, this, [this, sha, name, done, failed, progress, handle, streaming, persists] {
            if (!handle || m_blobsHeld.remove(handle)) // (else cancelled meanwhile)
                cacheBlob(sha, name, done, failed, progress, handle, streaming, persists);
        }));
    case Gate::Refused:
        return void(QTimer::singleShot(0, this, [fail] { fail(refusedText()); }));
    case Gate::Go:
        break;
    }
    auto *job = new BlobJob;
    job->waiters.append(waiter);
    if (const auto last = m_lostBlobs.take(path).lock())
        last->giveWay();
    job->parts = std::make_shared<BlobParts>(path);
    m_blobJobs.insert(path, job);
    if (!job->parts->open())
        return endBlobJob(path, tr("couldn't save it to %1").arg(path), BlobNotWritten);
    connect(job->parts.get(), &BlobParts::wanted, this, [this, sha, path] { steerBlobJob(sha, path); });
    if (streaming)
        streaming(job->parts);
    fetchBlobPart(sha, path);
}

// Asks for what isn't here: where a player waits, else after what it read last, else from the start.
void Backend::fetchBlobPart(const QString &sha, const QString &path) {
    BlobJob *job = m_blobJobs.value(path);
    if (!job)
        return;
    const std::shared_ptr<BlobParts> parts = job->parts;
    const qint64 total = parts->total();
    qint64 from = parts->missingFrom(0);
    if (job->ranges && total >= 0) {
        const qint64 wanted = parts->wantedAt();
        const qint64 next = wanted >= 0 ? wanted : parts->missingFrom(parts->readTo());
        if (next < total)
            from = next;
    }
    const qint64 until = parts->hereFrom(from); // (-1: to the end)
    QNetworkRequest req = serverRequest(QUrl(blobUrl(sha)));
    if (from > 0 || until >= 0)
        req.setRawHeader("Range", "bytes=" + QByteArray::number(from) + "-" + (until >= 0 ? QByteArray::number(until - 1) : QByteArray()));
    req.setTransferTimeout(60000); // (between bytes: a large file takes as long as it takes)
    QNetworkReply *reply = m_net.get(req);
    job->reply = reply;
    job->at = from;
    job->until = until;
    job->got = 0;
    job->had = std::max(job->had, parts->received());
    auto checked = std::make_shared<bool>(false); // (the answer's head was read)
    auto restart = std::make_shared<bool>(false);
    auto take = [this, reply, sha, path, parts, from, checked, restart] {
        BlobJob *job = m_blobJobs.value(path);
        if (!job || job->reply != reply)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status >= 300)
            return; // (the error says why: finished)
        if (!*checked) {
            *checked = true;
            const QByteArray range = reply->rawHeader("Content-Range"); // bytes a-b/total
            const qint64 length = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
            if (status == 206) {
                static const QRegularExpression re("^bytes (\\d+)-(\\d+)/(\\d+)$");
                const auto m = re.match(QString::fromLatin1(range));
                if (!m.hasMatch() || m.captured(1).toLongLong() != from) { // not what was asked: from the start
                    *restart = true;
                    reply->abort();
                    return;
                }
                parts->setTotal(m.captured(3).toLongLong());
            } else { // 200: the whole file, whatever was asked
                if (from > 0) {
                    job->ranges = false;
                    parts->restart();
                    job->at = 0;
                    job->until = -1;
                }
                parts->setTotal(length > 0 ? length : -1);
            }
        }
        const QByteArray chunk = reply->readAll();
        if (!parts->write(job->at, chunk)) {
            reply->setProperty("sbWriteFailed", true);
            reply->abort();
            return;
        }
        job->at += chunk.size();
        job->got += chunk.size();
        const qint64 since = QDateTime::currentMSecsSinceEpoch() - job->shownAt;
        if (since >= 100 || since < 0 || parts->complete()) {
            showBlobProgress(path);
        } else if (!job->showsLater) { // (the last bytes before a stall are told too)
            job->showsLater = true;
            QTimer::singleShot(100 - since, parts.get(), [this, path, parts = parts.get()] {
                if (BlobJob *job = m_blobJobs.value(path); job && job->parts.get() == parts)
                    showBlobProgress(path);
            });
        }
        steerBlobJob(sha, path);
    };
    connect(reply, &QNetworkReply::readyRead, this, take);
    connect(reply, &QNetworkReply::finished, this, [this, reply, sha, path, parts, restart, take] {
        reply->deleteLater();
        if (reply->bytesAvailable() > 0 && !*restart)
            take(); // (what came with the end)
        BlobJob *job = m_blobJobs.value(path);
        if (!job || job->reply != reply) // (dropped, or asking elsewhere already)
            return;
        job->reply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if ((*restart || status == 416) && !job->fresh) { // the part doesn't fit the file: once more from 0
            job->fresh = true;
            job->ranges = false;
            parts->restart();
            return fetchBlobPart(sha, path);
        }
        if (reply->property("sbWriteFailed").toBool())
            return endBlobJob(path, tr("couldn't save it to %1").arg(path), BlobNotWritten);
        if (parts->received() > job->had) // (not each time it starts over)
            job->tries = 0;
        if (status >= 300 || reply->error() != QNetworkReply::NoError) {
            QString why = stalled(reply) ? timedOut() : reply->errorString();
            if (status == 404) {
                why = tr("the server no longer has it");
                parts->restart(); // (the file is gone: so is the use of its part; a 5xx keeps it for the next try)
            }
            return retryBlobJob(sha, path, why, status < 300 ? 0 : status);
        }
        if (parts->total() < 0) // (a server that didn't say: this is all of it)
            parts->setTotal(job->at);
        if (parts->complete())
            return parts->finish() ? endBlobJob(path, QString()) : endBlobJob(path, tr("couldn't save it to %1").arg(path), BlobNotWritten);
        if (job->at < (job->until >= 0 ? job->until : parts->total())) // (cut short)
            return retryBlobJob(sha, path, tr("the download stopped before the end"));
        fetchBlobPart(sha, path);
    });
}

// Asks for the part a player waits for, unless it comes soon or the player goes back and forth.
void Backend::steerBlobJob(const QString &sha, const QString &path) {
    constexpr qint64 near = 256 * 1024, piece = 1024 * 1024;
    BlobJob *job = m_blobJobs.value(path);
    if (!job || !job->reply || !job->ranges || job->parts->total() < 0)
        return;
    const qint64 wanted = job->parts->wantedAt();
    if (wanted < 0 || (wanted >= job->at && wanted - job->at < near))
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - job->turnedAt > 2000)
        job->turns = 0;
    if (job->turns >= 6 && job->got < piece)
        return;
    ++job->turns;
    job->turnedAt = now;
    QNetworkReply *reply = std::exchange(job->reply, nullptr);
    reply->abort();
    fetchBlobPart(sha, path);
}

void Backend::showBlobProgress(const QString &path) {
    BlobJob *job = m_blobJobs.value(path);
    job->shownAt = QDateTime::currentMSecsSinceEpoch();
    job->showsLater = false;
    const qint64 received = job->parts->received(), total = job->parts->total();
    const QList<BlobWaiter> waiters = job->waiters;
    for (const BlobWaiter &w : waiters)
        if (w.progress)
            w.progress(received, total);
}

// A video that plays and a download the user asked for go on by themselves after a drop (status 0): others resume when asked again.
void Backend::retryBlobJob(const QString &sha, const QString &path, const QString &why, int status) {
    static constexpr int waits[] = {1000, 2000, 5000, 10000};
    BlobJob *job = m_blobJobs.value(path);
    const bool persists = std::any_of(job->waiters.cbegin(), job->waiters.cend(), [](const BlobWaiter &w) { return w.persists; });
    if (status != 0 || !persists || job->tries >= int(std::size(waits)))
        return endBlobJob(path, why, status);
    QTimer::singleShot(waits[job->tries++], job->parts.get(), [this, sha, path, why, parts = job->parts.get()] {
        BlobJob *job = m_blobJobs.value(path);
        if (!job || job->parts.get() != parts || job->reply)
            return;
        QString err;
        if (!serverOk(&err) || gate("/blobs/" + sha) != Gate::Go) // (the server's state again, as at the start)
            return retryBlobJob(sha, path, err.isEmpty() ? why : err);
        fetchBlobPart(sha, path);
    });
}

void Backend::endBlobJob(const QString &path, const QString &error, int status) {
    BlobJob *job = m_blobJobs.take(path);
    if (!job)
        return;
    const QList<BlobWaiter> waiters = job->waiters;
    if (!error.isEmpty()) {
        job->parts->putAside();
        m_lostBlobs.insert(path, job->parts);
    }
    delete job;
    for (const BlobWaiter &w : waiters) {
        m_blobStatus = status;
        if (!error.isEmpty())
            w.failed(error);
        else
            w.done(path);
    }
}

bool Backend::cancelBlobFetch(int handle) {
    if (handle == 0) // (those who can't cancel)
        return false;
    if (m_blobsHeld.remove(handle))
        return true;
    for (auto it = m_blobJobs.begin(); it != m_blobJobs.end(); ++it) {
        BlobJob *job = it.value();
        if (job->waiters.removeIf([handle](const BlobWaiter &w) { return w.handle == handle; }) == 0)
            continue;
        if (job->waiters.isEmpty()) { // nobody waits: it stops, its part kept
            const QString path = it.key();
            m_blobJobs.erase(it);
            const QPointer<QNetworkReply> reply = job->reply;
            job->parts->putAside();
            m_lostBlobs.insert(path, job->parts);
            delete job;
            if (reply)
                reply->abort();
        }
        return true;
    }
    return false;
}

QObject *Backend::downloads() const { return m_downloads; }

void Backend::fetchDocument(const QString &sha, const QString &name, const QJSValue &callback) {
    QJSValue fn = callback;
    auto shared = std::make_shared<QJSValue>(fn);
    cacheBlob(
        sha, name,
        [shared](const QString &path) {
            if (shared->isCallable())
                shared->call({QUrl::fromLocalFile(path).toString(), QString()});
        },
        [shared](const QString &error) {
            if (shared->isCallable())
                shared->call({QString(), error.isEmpty() ? QStringLiteral("unknown error") : error});
        });
}

// ---------- review notes on videos ----------

QString Backend::videoNotesDir() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/video-notes"; }

// (an artifact's id becomes a file name: nothing else may)
static bool notesId(const QString &id) {
    static const QRegularExpression ok("^[A-Za-z0-9_-]{1,64}$");
    return ok.match(id).hasMatch();
}

static QVariantMap readNotes(const QString &dir, const QString &artifactId) {
    QFile f(dir + "/" + artifactId + ".json");
    if (f.size() > 8 * 1024 * 1024 || !f.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(f.readAll()).toVariant().toMap();
}

// "" when saved (at once, whole or not at all), else why not
static QString writeNotes(const QString &dir, const QString &artifactId, const QVariantMap &notes) {
    QDir().mkpath(dir);
    QSaveFile f(dir + "/" + artifactId + ".json");
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument::fromVariant(notes).toJson(QJsonDocument::Compact)) < 0 || !f.commit())
        return f.errorString();
    return {};
}

QVariantMap Backend::videoNotes(const QString &artifactId) {
    if (!notesId(artifactId))
        return {};
    if (const auto it = m_videoNotes.constFind(artifactId); it != m_videoNotes.constEnd())
        return *it;
    QVariantMap notes = readNotes(videoNotesDir(), artifactId);
    notes.remove("removed"); // (an Undo doesn't outlive the viewer it was offered in)
    m_videoNotes.insert(artifactId, notes);
    return notes;
}

QString Backend::setVideoNotes(const QString &artifactId, const QVariantMap &notes) {
    if (!notesId(artifactId))
        return tr("not an artifact id");
    const QString dir = videoNotesDir();
    QDir().mkpath(dir + "/" + artifactId);
    if (const QString err = writeNotes(dir, artifactId, notes); !err.isEmpty())
        return err;
    m_videoNotes.insert(artifactId, notes);
    // the thumbnails no note names any more (a removed note's stays while its Undo is offered)
    const QByteArray all = QJsonDocument::fromVariant(notes).toJson(QJsonDocument::Compact);
    for (const QFileInfo &t : QDir(dir + "/" + artifactId).entryInfoList({"*.jpg"}, QDir::Files))
        if (const QUrl u = QUrl::fromLocalFile(t.absoluteFilePath()); !all.contains(u.toEncoded()) && !all.contains(u.toString().toUtf8()))
            QFile::remove(t.absoluteFilePath());
    ++m_videoNotesRev;
    emit videoNotesChanged();
    return {};
}

void Backend::removeVideoNotes(const QString &artifactId) {
    if (!notesId(artifactId))
        return;
    const QString dir = videoNotesDir();
    const bool had = QFile::remove(dir + "/" + artifactId + ".json");
    QDir(dir + "/" + artifactId).removeRecursively();
    if (m_videoNotes.remove(artifactId) || had) {
        ++m_videoNotesRev;
        emit videoNotesChanged();
    }
}

// ---------- comments on a design canvas ----------

QString Backend::canvasNotesDir() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/canvas-notes"; }

QVariantMap Backend::canvasNotes(const QString &artifactId) {
    if (!notesId(artifactId))
        return {};
    auto it = m_canvasNotes.find(artifactId);
    if (it == m_canvasNotes.end())
        it = m_canvasNotes.insert(artifactId, readNotes(canvasNotesDir(), artifactId));
    return *it;
}

QString Backend::setCanvasNotes(const QString &artifactId, const QVariantMap &notes) {
    if (!notesId(artifactId))
        return tr("not an artifact id");
    if (notes.value("items").toList().isEmpty()) {
        removeCanvasNotes(artifactId);
        return {};
    }
    m_canvasNotes.insert(artifactId, notes); // (kept while the app runs, whatever the disk says)
    return writeNotes(canvasNotesDir(), artifactId, notes);
}

void Backend::removeCanvasNotes(const QString &artifactId) {
    if (!notesId(artifactId))
        return;
    QFile::remove(canvasNotesDir() + "/" + artifactId + ".json");
    m_canvasNotes.remove(artifactId);
}

int Backend::videoDraftCount(const QString &artifactId) {
    int n = 0;
    const QVariantMap drafts = videoNotes(artifactId).value("drafts").toMap();
    for (const QVariant &v : drafts)
        n += int(v.toList().size());
    return n;
}

static QVideoSink *sinkOf(QObject *o) { return qobject_cast<QVideoSink *>(o); }

double Backend::videoFrameTime(QObject *videoSink) const {
    QVideoSink *sink = sinkOf(videoSink);
    if (!sink)
        return -1;
    const QVideoFrame frame = sink->videoFrame();
    return frame.isValid() && frame.startTime() >= 0 ? double(frame.startTime()) / 1e6 : -1;
}

QString Backend::grabVideoThumb(QObject *videoSink, const QString &artifactId, const QString &key, int w, int h) {
    static const QRegularExpression safeKey("^[A-Za-z0-9_-]{1,40}$");
    QVideoSink *sink = sinkOf(videoSink);
    if (!sink || !notesId(artifactId) || !safeKey.match(key).hasMatch())
        return {};
    const QVideoFrame frame = sink->videoFrame();
    if (!frame.isValid())
        return {};
    const QImage img = frame.toImage();
    if (img.isNull())
        return {};
    const QString dir = videoNotesDir() + "/" + artifactId;
    QDir().mkpath(dir);
    const QString path = dir + "/" + key + ".jpg";
    if (!img.scaled(std::max(1, w), std::max(1, h), Qt::KeepAspectRatio, Qt::SmoothTransformation).save(path, "JPEG", 85))
        return {};
    return QUrl::fromLocalFile(path).toString();
}

QString Backend::saveVideoFrame(QObject *videoSink, const QString &file) {
    QVideoSink *sink = sinkOf(videoSink);
    const QVideoFrame frame = sink ? sink->videoFrame() : QVideoFrame();
    const QImage img = frame.isValid() ? frame.toImage() : QImage();
    if (img.isNull())
        return tr("No frame to save yet.");
    const QString path = file.startsWith(QLatin1String("file:"), Qt::CaseInsensitive) ? QUrl(file).toLocalFile() : file;
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || !img.save(&out, "PNG") || !out.commit())
        return out.errorString();
    return {};
}

QString Backend::videoNotesText(const QVariantMap &meta, const QVariantList &notes) const {
    return VideoReview::message(meta, VideoReview::cleanNotes(notes, meta.value("duration").toDouble(), meta.value("fps").toDouble()));
}

void Backend::sendVideoNotes(const QString &threadId, const QVariantMap &meta, const QVariantList &notes, const QVariantList &mentions,
                             const QString &clientId, const QJSValue &done) {
    auto finish = [this, fn = done](const QString &err) mutable {
        if (fn.isCallable() && m_engine)
            fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err)});
    };
    const QVariantList clean = VideoReview::cleanNotes(notes, meta.value("duration").toDouble(), meta.value("fps").toDouble());
    const QString id = meta.value("artifact").toString();
    if (threadId.isEmpty() || clean.isEmpty() || !notesId(id))
        return void(QTimer::singleShot(0, this, [finish]() mutable { finish(tr("Nothing to send.")); }));
    const QByteArray file = VideoReview::notesJson(meta, clean);
    if (file.size() > VideoReview::maxFileBytes)
        return void(QTimer::singleShot(0, this, [finish]() mutable { finish(tr("Too many words for one review: send some of the notes first.")); }));
    const QString text = VideoReview::message(meta, clean);
    const QString name = VideoReview::fileName(id, meta.value("version").toInt());
    QVariantList ments; // (at most ten, as any message)
    for (const QVariant &m : mentions)
        if (ments.size() < VideoReview::maxMentions)
            ments << m;
    const QString path = "/threads/" + threadId + "/attachments?name=" + QString::fromLatin1(QUrl::toPercentEncoding(name));
    sendRaw("POST", path, file, 60000, [this, threadId, text, name, ments, clientId, finish](int status, const QVariant &json, bool reached) mutable {
        if (!reached)
            return finish(tr("The server can't be reached."));
        const QVariantMap ref = json.toMap();
        if (status < 200 || status >= 300 || ref.value("sha").toString().isEmpty()) {
            const QString err = ref.value("error").toString();
            return finish(err.isEmpty() ? tr("The server answered %1.").arg(status) : err);
        }
        QVariantMap body = messageBody(text, false, false, {QVariantMap{{"sha", ref.value("sha")}, {"name", name}}}, ments);
        if (!clientId.isEmpty())
            body.insert("client_id", clientId);
        call("POST", "/threads/" + threadId + "/messages", body, [finish](const QString &err, const QVariant &) mutable { finish(err); });
    }, "application/octet-stream");
}

static QString localPath(const QString &file) {
    return file.startsWith(QLatin1String("file:"), Qt::CaseInsensitive) ? QUrl(file).toLocalFile() : file;
}

void Backend::download(const QString &path, const QString &file, const QJSValue &progress, const QJSValue &done) {
    QJSValue onProgress = progress, onDone = done;
    auto finish = [this, onDone](const QString &err, const QString &saved) mutable {
        if (onDone.isCallable() && m_engine)
            onDone.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), QJSValue(saved)});
    };
    const QString target = localPath(file);
    if (target.isEmpty())
        return finish(tr("No file to save to."), {});
    if (m_download)
        return finish(tr("A download is already under way."), {});
    if (!m_baseChecked && m_error.isEmpty() && ServerAddress::check(QUrl(m_base)) != ServerAddress::Plain::Refused) // (as callStatus: once refresh() checked it)
        return void(QTimer::singleShot(250, this, [this, path, file, onProgress, onDone] { download(path, file, onProgress, onDone); }));
    if (QString err; !serverOk(&err))
        return finish(err, {});
    switch (gate(path)) { // (an export too: refused while blocked, like every other request)
    case Gate::Wait:
        return void(QTimer::singleShot(100, this, [this, path, file, onProgress, onDone] { download(path, file, onProgress, onDone); }));
    case Gate::Refused:
        return void(QTimer::singleShot(0, this, [finish]() mutable { finish(refusedText(), {}); }));
    case Gate::Go:
        break;
    }
    auto out = std::make_shared<QSaveFile>(target);
    if (!out->open(QIODevice::WriteOnly))
        return finish(tr("Couldn't write %1: %2").arg(target, out->errorString()), {});
    QNetworkRequest req = serverRequest(QUrl(dialBase() + "/api/v1" + path));
    req.setTransferTimeout(120000); // (between bytes: a big export streams as it's made)
    QNetworkReply *reply = m_net.get(req);
    m_download = reply;
    auto failed = std::make_shared<QByteArray>(); // an error answer's body, never written to the file
    auto bytes = std::make_shared<qint64>(0);
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, out, failed, bytes, onProgress]() mutable {
        const QByteArray chunk = reply->readAll();
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() >= 300) {
            failed->append(chunk.left(qMax(qsizetype(0), 65536 - failed->size())));
            return;
        }
        if (out->write(chunk) != chunk.size())
            return reply->abort();
        *bytes += chunk.size();
        if (onProgress.isCallable() && m_engine)
            onProgress.call({QJSValue(double(*bytes))});
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, out, failed, target, finish]() mutable {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString err;
        if (status >= 300) {
            failed->append(reply->readAll());
            err = QJsonDocument::fromJson(*failed).toVariant().toMap().value("error").toString();
            if (err.isEmpty())
                err = tr("The server answered %1.").arg(status);
        } else if (out->error() != QFileDevice::NoError) {
            err = tr("Couldn't write %1: %2").arg(target, out->errorString());
        } else if (reply->error() == QNetworkReply::OperationCanceledError) {
            err = tr("Cancelled.");
        } else if (reply->error() != QNetworkReply::NoError) {
            err = reply->errorString();
        } else if (out->write(reply->readAll()) < 0 || !out->commit()) {
            err = tr("Couldn't write %1: %2").arg(target, out->errorString());
        }
        if (!err.isEmpty())
            out->cancelWriting(); // (the file isn't touched)
        finish(err, err.isEmpty() ? target : QString());
    });
}

void Backend::cancelDownload() {
    if (m_download)
        m_download->abort();
}

void Backend::showInFolder(const QString &file) {
    const QString path = localPath(file);
    if (!path.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}

QString Backend::saveText(const QString &file, const QString &text) {
    const QString path = localPath(file);
    if (path.isEmpty())
        return tr("Not a file on this computer.");
    QSaveFile f(path);
    // (a folder where a temporary file can't be made, but the file itself can be written)
    f.setDirectWriteFallback(true);
    if (!f.open(QIODevice::WriteOnly) || f.write(text.toUtf8()) < 0 || !f.commit())
        return f.errorString();
    return {};
}

QString Backend::downloadPath(const QString &name) const {
    // the Downloads folder (made if it isn't there), and a name nothing there has yet:
    // "Plan.html", then "Plan (2).html"…
    QString dir = m_downloadDir.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : m_downloadDir;
    if (dir.isEmpty())
        dir = QDir::homePath();
    QDir().mkpath(dir);
    return newFile(QUrl::fromLocalFile(QDir(dir).filePath(name)).toString());
}

QString Backend::newFile(const QString &file) const {
    // file (a file:// URL) as it is when nothing is there, else "name (2).ext", "name (3).ext"…
    const QString path = localPath(file);
    if (path.isEmpty() || !QFileInfo::exists(path))
        return file;
    const QFileInfo info(path);
    const QString name = info.fileName();
    const int dot = name.lastIndexOf('.');
    const QString base = dot > 0 ? name.left(dot) : name, ext = dot > 0 ? name.mid(dot) : QString();
    QString next = path;
    for (int n = 2; QFileInfo::exists(next) && n < 10000; ++n)
        next = info.dir().filePath(QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(ext));
    return QUrl::fromLocalFile(next).toString();
}

// The extensions a code artifact keeps from its title: source and text only. Anything else
// (a page, a program, a shortcut) saves as text, so a download never runs as something else.
static const QSet<QString> &codeExtensions() {
    static const QSet<QString> exts{
        "py", "pyi", "js", "mjs", "cjs", "ts", "mts", "cts", "tsx", "jsx", "java", "kt", "kts", "gradle", "groovy",
        "c", "h", "cc", "cpp", "cxx", "hpp", "hh", "hxx", "cs", "fs", "go", "rs", "rb", "php", "swift", "m", "mm",
        "scala", "clj", "ex", "exs", "erl", "hs", "lua", "pl", "pm", "r", "jl", "dart", "zig", "nim", "ml", "mli",
        "sh", "bash", "zsh", "fish", "sql", "graphql", "gql", "proto", "json", "jsonc", "json5", "yaml", "yml",
        "toml", "ini", "cfg", "conf", "xml", "csv", "tsv", "txt", "md", "markdown", "rst", "tex", "css", "scss",
        "sass", "less", "vue", "svelte", "cmake", "mk", "tf", "hcl", "nix", "diff", "patch", "log", "qml", "glsl",
        "wgsl", "hlsl", "vim", "el", "lisp", "scm", "sol", "asm", "s", "v", "sv", "vhd", "elm", "purs", "astro"};
    return exts;
}

// The same rule as Android's (switchboard-android core/src/main/java/app/switchboard/core/text/FileNames.kt):
// change both. No path separators, nothing Windows or Android refuse, no control characters, no
// odd spaces; no marks that turn the text's direction around (U+202E shows "gnp.exe" as
// "exe.png": a name must read as what it is); no leading dots (a hidden file, or ".."); no
// trailing dots or spaces.
static QString tidyName(QString s) {
    while (s.startsWith(QLatin1Char('.')) || s.startsWith(QLatin1Char(' '))) // (".. .. etc" from "../../etc")
        s.remove(0, 1);
    while (s.endsWith(QLatin1Char('.')) || s.endsWith(QLatin1Char(' ')))
        s.chop(1);
    return s;
}

static QString cleanName(const QString &title) {
    static const QRegularExpression bad(R"([\\/:*?"<>|\x00-\x1f\x7f])");
    static const QRegularExpression space(
        R"([\t\n\x{000B}\f\r \x{0085}\x{00A0}\x{1680}\x{2000}-\x{200B}\x{2028}\x{2029}\x{202F}\x{205F}\x{3000}\x{FEFF}]+)");
    static const QRegularExpression turn(R"([\x{061C}\x{200E}\x{200F}\x{202A}-\x{202E}\x{2066}-\x{2069}])");
    return tidyName(QString(title).remove(turn).replace(bad, " ").replace(space, " "));
}

// a name's own extension: a letter first ("v1.2" has none), at most 8 characters
static QString ownExtension(const QString &name) {
    static const QRegularExpression own(R"(\.([A-Za-z][A-Za-z0-9+]{0,7})$)");
    const auto m = own.match(name);
    return m.hasMatch() ? m.captured(1) : QString();
}

// name within room bytes of UTF-8, cut between characters, never in a pair
static QString cutName(const QString &name, int room) {
    int bytes = 0, end = 0;
    while (end < name.size()) {
        const int len = name.at(end).isHighSurrogate() && end + 1 < name.size() ? 2 : 1;
        const int b = int(name.mid(end, len).toUtf8().size());
        if (bytes + b > room)
            break;
        bytes += b;
        end += len;
    }
    return name.left(end);
}

// (Windows keeps CON, NUL, COM1… for devices, whatever follows a dot: "CON.html.png" too)
static QString unreserved(QString name) {
    static const QRegularExpression reserved(R"(^(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])(?= *(\.|$)))", QRegularExpression::CaseInsensitiveOption);
    return name.replace(reserved, QStringLiteral("\\1_"));
}

// title as a safe file name ending in .e (" vN" before it for version > 0), fallback when
// nothing is left of the title; at most 200 bytes of UTF-8 before the extension
static QString safeFileName(const QString &title, const QString &e, int version, const QString &fallback) {
    QString name = cleanName(title);
    if (name.endsWith("." + e, Qt::CaseInsensitive))
        name.chop(e.size() + 1);
    name = tidyName(name);
    // at most 200 bytes of UTF-8 with the version
    const QString suffix = version > 0 ? QStringLiteral(" v%1").arg(version) : QString();
    name = tidyName(cutName(name, 200 - int(suffix.toUtf8().size())));
    if (name.isEmpty())
        name = fallback;
    name += suffix;
    return unreserved(name) + "." + e;
}

// a file's own name made safe, its extension as it is (it is saved, never opened)
QString Backend::attachmentFileName(const QString &name) {
    const QString clean = cleanName(name), own = ownExtension(clean);
    if (!own.isEmpty())
        return safeFileName(name, own, 0, QStringLiteral("file"));
    const QString s = tidyName(cutName(clean, 200));
    return s.isEmpty() ? QStringLiteral("file") : unreserved(s);
}

QString Backend::artifactFileName(const QString &title, const QString &ext, int version) {
    QString e = ext;
    if (e.isEmpty()) { // code: its own extension when it is source or text, else txt
        const QString own = ownExtension(cleanName(title));
        e = !own.isEmpty() && codeExtensions().contains(own.toLower()) ? own : QStringLiteral("txt");
    }
    return safeFileName(title, e, version, QStringLiteral("artifact"));
}

QString Backend::partTitle(const QString &title, const QString &part) {
    const QString tail = QStringLiteral(" - ") + cutName(cleanName(part), 90);
    return cutName(cleanName(title), 190 - int(tail.toUtf8().size())) + tail; // (10: a version)
}

// the extensions a picture type keeps, the first the one added (none: the apps don't show it as a picture)
static QStringList pictureExts(const QString &mime) {
    static const QHash<QString, QStringList> types{{"image/png", {"png"}}, {"image/jpeg", {"jpg", "jpeg"}}, {"image/gif", {"gif"}},
                                                   {"image/webp", {"webp"}}, {"image/bmp", {"bmp"}}};
    return types.value(mime.section(QLatin1Char(';'), 0, 0).trimmed().toLower());
}

bool Backend::isPicture(const QString &mime) { return !pictureExts(mime).isEmpty(); }

QString Backend::pictureFileName(const QString &name, const QString &mime) {
    static const QStringList pictures{"png", "jpg", "jpeg", "gif", "webp", "bmp"};
    const QStringList exts = pictureExts(mime);
    const QString own = ownExtension(cleanName(name));
    QString e;
    if (!own.isEmpty() && exts.contains(own.toLower()))
        e = own;
    else if (!exts.isEmpty())
        e = exts.first();
    else // (a type the apps don't show as a picture: its own extension when it is a picture's)
        e = !own.isEmpty() && pictures.contains(own.toLower()) ? own : QStringLiteral("bin");
    return safeFileName(name, e, 0, QStringLiteral("image"));
}

// Links in agent-written text: an artifact or a chat opens in the app; only web and mail links
// leave it, without credentials in them (they disguise where a link goes) and without a
// prefilled mail.
bool Backend::openLink(const QString &url) {
    if (url.startsWith(QLatin1String("artifact:"), Qt::CaseInsensitive)) {
        const QString id = artifactLinkId(url);
        if (id.isEmpty()) {
            emit toast(tr("Not an artifact link: %1").arg(url.left(120)));
            return false;
        }
        openArtifact(id, 0, true, true); // a clicked link is a click: the large view shows it
        return true;
    }
    if (url.startsWith(QLatin1String("chat:"), Qt::CaseInsensitive)) { // a chat named in agent text (Markdown::linkChats)
        const QString id = url.mid(5).trimmed().toLower();
        if (!m_threads.contains(id)) {
            emit toast(tr("That chat is gone"));
            return false;
        }
        selectThread(id);
        return true;
    }
    if (url.startsWith(QLatin1String("color:"), Qt::CaseInsensitive)) { // a colour's swatch in agent text (Markdown::colorSwatches)
        const QString color = HexColors::normalized(url.mid(6).trimmed());
        if (color.isEmpty())
            return false;
        QGuiApplication::clipboard()->setText(color);
        emit toast(tr("Copied %1").arg(color));
        return true;
    }
    QUrl u(url);
    const QString scheme = u.scheme().toLower();
    if (!QStringList{"http", "https", "mailto"}.contains(scheme) || !u.userInfo().isEmpty()) {
        emit toast(tr("Not opening this link from agent content: %1").arg(url.left(120)));
        return false;
    }
    if (scheme == "mailto")
        u.setQuery(QString());
    return QDesktopServices::openUrl(u);
}

// artifact:ar_0123456789 (or artifact://ar_…): only an id of the server's own form.
QString Backend::artifactLinkId(const QString &url) {
    static const QRegularExpression re(QStringLiteral("^artifact:(?://)?(ar_[0-9a-f]{10})/?$"), QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = re.match(url.trimmed());
    return m.hasMatch() ? m.captured(1).toLower() : QString();
}

QVariantMap Backend::modelInfo(const QString &modelId) const {
    for (const auto &m : m_models)
        if (m.toMap().value("id") == modelId)
            return m.toMap();
    return {};
}

QVariantList Backend::ownCallModels() const {
    QSet<QString> subscriptions;
    for (const auto &p : m_providers)
        if (ModelNames::isSubscription(p.toMap().value("kind").toString()))
            subscriptions.insert(p.toMap().value("id").toString());
    QVariantList out;
    for (const auto &m : m_models)
        if (!subscriptions.contains(m.toMap().value("provider_id").toString()))
            out << m;
    return out;
}

QString Backend::modelLabel(const QString &modelId) const {
    const QVariantMap m = modelInfo(modelId);
    if (m.isEmpty())
        return modelId.section('/', -1);
    QString provider, name = m.value("name").toString();
    for (const auto &p : m_providers)
        if (p.toMap().value("id") == m.value("provider_id")) {
            provider = p.toMap().value("name").toString();
            // OpenRouter's ids say little ("anthropic/claude-opus-5.5"): its label, without
            // the vendor ("Anthropic: Claude Opus 5.5" → "Claude Opus 5.5")
            const QString label = m.value("caps").toMap().value("label").toString();
            if (p.toMap().value("kind") == "openrouter" && !label.isEmpty())
                name = label.section(QStringLiteral(": "), -1);
        }
    // the user's own name for it (Settings → Models: Display name) before any other
    if (const QString own = m.value("caps").toMap().value("label_user").toString().trimmed(); !own.isEmpty())
        name = own;
    return provider.isEmpty() ? name : provider + QStringLiteral(" · ") + name;
}

const QHash<QString, ModelNames::Name> &Backend::modelNames() const {
    if (!m_namedModels.isSharedWith(m_models) || !m_namedProviders.isSharedWith(m_providers)) {
        m_namedModels = m_models;
        m_namedProviders = m_providers;
        m_modelNames = ModelNames::names(m_models, m_providers);
    }
    return m_modelNames;
}

QVariantMap Backend::modelParts(const QString &modelId) const {
    const auto &names = modelNames();
    if (const auto n = names.constFind(modelId); n != names.cend())
        return {{"name", n->name}, {"account", n->account}, {"shared", n->shared && !n->account.isEmpty()}, {"gone", false}};
    return {{"name", ModelNames::shortName({{"name", modelId}})}, {"account", QString()}, {"shared", false}, {"gone", m_modelsLoaded && !modelId.isEmpty()}};
}

QString Backend::modelText(const QString &modelId) const {
    const QVariantMap p = modelParts(modelId);
    const QString name = p.value("name").toString();
    if (p.value("gone").toBool())
        return tr("%1 (not available)").arg(name);
    return p.value("shared").toBool() ? name + QStringLiteral(" · ") + p.value("account").toString() : name;
}

QString Backend::modelFriendly(const QString &modelId) const {
    if (modelId.isEmpty())
        return {};
    const QVariantMap m = modelInfo(modelId);
    const QString name = ModelNames::friendlyName(m.isEmpty() ? QVariantMap{{"name", modelId}} : m), account = modelParts(modelId).value("account").toString();
    if (name.isEmpty())
        return tr("Unknown model");
    return account.isEmpty() ? name : account + QStringLiteral(" · ") + name;
}

QString Backend::withModelNames(const QString &text) const {
    // (the server takes the "_" out of an outcome, as markup, and cuts a long one with "…"; "pvc…" is a word)
    static const QRegularExpression ids(QStringLiteral(R"(\bpv(?:_?([0-9a-f]{10}\b(?:/[\w.:/@+-]*(?:\w|(?=…)))?)|(?:_[0-9a-f]{0,9}|(?=[a-f]*[0-9])[0-9a-f]{4,9})(?=…)))"));
    QString out;
    qsizetype from = 0;
    for (auto it = ids.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        out += QStringView(text).mid(from, m.capturedStart() - from) + modelFriendly(QStringLiteral("pv_") + m.captured(1));
        from = m.capturedEnd();
    }
    return out + QStringView(text).mid(from);
}

QVariantList Backend::modelRows(const QVariantList &models, const QString &query, const QStringList &keep, const QStringList &unfolded) const {
    return ModelNames::rows(models, m_providers, modelNames(), query, keep, unfolded);
}

QVariantList Backend::accountModels(const QString &providerId) const {
    QVariantList own;
    for (const auto &m : m_models)
        if (m.toMap().value("provider_id").toString() == providerId)
            own << m;
    QString kind;
    for (const auto &p : m_providers)
        if (p.toMap().value("id").toString() == providerId)
            kind = p.toMap().value("kind").toString();
    return ModelNames::ordered(own, kind);
}

QStringList Backend::olderModels(const QVariantList &models, const QStringList &keep) const {
    return ModelNames::olderIds(models, keep).values();
}

// ---------- live events (SSE) ----------

void Backend::openStream() {
    closeStream();
    if (!m_securityGate.isEmpty())
        return; // (the pairing gate stands in for the app: the stream would only be refused)
    if (QString err; !serverOk(&err))
        return; // (refresh() opens it once the address is checked)
    QUrl url(dialBase() + "/api/v1/stream");
    QUrlQuery q;
    q.addQueryItem("since", QString::number(m_lastEventId));
    url.setQuery(q);
    QNetworkRequest req = serverRequest(url);
    req.setRawHeader("Accept", "text/event-stream");
    req.setTransferTimeout(m_streamStallMs);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    const int gen = ++m_streamGeneration;
    m_streamBuf.clear();
    m_streamLive = false; // (its replay comes first)
    m_bulkDeletes.clear(); // (an event missed meanwhile isn't sent again)
    const QString sentToken = m_device.token; // (which token the stream carries: a 401's answer to an older one is stale)
    m_stream = m_net.get(req);
    connect(m_stream, &QNetworkReply::readyRead, this, &Backend::onStreamData);
    connect(m_stream, &QNetworkReply::finished, this, [this, gen, sentToken] {
        if (gen != m_streamGeneration || !m_stream)
            return;
        QNetworkReply *r = m_stream;
        m_stream = nullptr;
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // (silent for too long, or no answer to the attempt; one that was live and closed is asked
        //  for again first: the server closes it to re-scope a device)
        const bool gateway = status == 502 || status == 504;
        if (stalled(r) || gateway || (status == 0 && !m_streamLive))
            setConnected(false);
        // (a paired device's live stream also closes when an Owner re-scopes it: /whoami says
        //  its scope now, and the surface follows. Asked when a stream that was live ended —
        //  not on every attempt of one that doesn't come up: a 503 is retried, not doubled)
        if (m_streamLive && m_device.valid() && !securityMode().isEmpty())
            whoamiSoon();
        m_streamLive = false;
        // (a refusal's body was never consumed as events — onStreamData skips non-2xx — so it is
        //  read here, once)
        if (status == 426) { // too old for this server: its words, and the versions say which side to update
            holdStream(QJsonDocument::fromJson(r->readAll()).object().value("error").toString());
            tooOld();
            return;
        }
        if (status == 401 || status == 403) { // the server checks devices and refuses this one
            const QString why = QJsonDocument::fromJson(r->readAll()).object().value("error").toString();
            // (any 401 here is the device check refusing this app: the gate and a fresh /whoami,
            //  never a reconnect loop — a revoked device would otherwise retry every 1.5 s for
            //  good. An unparseable body is still a refusal.)
            if (status == 401 && (why == "pair_required" || why == "device_revoked")) {
                QTimer::singleShot(0, this, [this, sentToken] { handlePairRequired(sentToken); });
                return;
            }
            if (!why.isEmpty()) {
                holdStream(why); // (the server's words, once: not every 1.5 s)
            } else {
                // (a refusal without the server's words — a proxy's page, not the device check:
                //  the token is not dead, and stays. /whoami says what the server needs, and the
                //  stream is asked for again in half a minute, not every 1.5 s)
                whoamiSoon();
                QTimer::singleShot(30000, this, [this, gen] {
                    if (gen == m_streamGeneration && !m_stream && !m_streamStarting)
                        m_reconnect.start();
                });
            }
            return;
        }
        m_reconnect.start(); // resumes from m_lastEventId, so nothing is missed
    });
}

// After the stream came back (a timeout, a sleep, the server restarted): what the replay can't
// say. A delete or a closed question from before this server stored them, and the projects
// (the open one, deleted meanwhile, gives way to another).
void Backend::resync() {
    m_inboxStale = ++m_changes;
    m_inboxKnown = false; // (a question asked while the stream was away isn't in it, and isn't closed)
    loadThreads({});
    loadInbox();
    loadFeed(m_feedProject); // (a feed event missed while the stream was away isn't replayed)
    loadWork();
    workAllMoved();
    loadResources(); // (what changed while the stream was away: the events are ephemeral)
    loadChatUsage();
    refreshTodos();
    loadUploadLimits(); // (the server may have been updated meanwhile)
    loadModels(); // (and its models with it; their events aren't replayed)
    loadProjects([this] {
        const bool open = std::any_of(m_projects.cbegin(), m_projects.cend(), [this](const QVariant &p) { return p.toMap().value("id") == m_projectId; });
        if (!m_projectId.isEmpty() && !open) { // deleted while away (an older server's project_deleted isn't replayed)
            m_projectId.clear(); // refresh opens another, as project_deleted does
            refresh();
        } else if (open) {
            loadProject(); // (an updated server may hold it in a newer shape: no event says so)
        }
    });
}

// The open chat's list again, after the stream was away: what its steps stand still for isn't replayed.
void Backend::refreshTodos() {
    if (m_threadId.isEmpty())
        return;
    call("GET", "/threads/" + m_threadId, {}, [this, id = m_threadId, rev = m_todosRev](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || id != m_threadId || rev != m_todosRev)
            return;
        m_todos = data.toMap().value("todos").toList();
        m_todosOf.insert(id, m_todos);
        helpersTouched();
        emit todosChanged();
    });
}

QNetworkReply *Backend::openScreen(const QString &threadId, QString *err, bool *wait, const QString &kind) {
    *wait = false;
    if (!serverOk(err))
        return nullptr;
    const QString path = "/threads/" + QString::fromLatin1(QUrl::toPercentEncoding(threadId)) + "/resources/"
                         + (kind == "browser" ? QStringLiteral("browser") : QStringLiteral("android")) + "/screen";
    switch (gate(path)) {
    case Gate::Wait:
        *wait = true;
        return nullptr;
    case Gate::Refused:
        *err = refusedText();
        return nullptr;
    case Gate::Go:
        break;
    }
    QNetworkRequest req = serverRequest(QUrl(dialBase() + "/api/v1" + path)); // (with Switchboard-Client-Api: required here)
    req.setTransferTimeout(15000); // a keep-alive comes every 5 s: 15 s of nothing is a dead connection
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    return m_net.get(req);
}

void Backend::postBrowser(const QString &threadId, const QString &route, const QByteArray &body, std::function<void(int, const QByteArray &)> done) {
    QString err;
    const QString path = "/threads/" + QString::fromLatin1(QUrl::toPercentEncoding(threadId)) + "/resources/browser/" + route;
    if (!serverOk(&err) || gate(path) != Gate::Go) { // (not reached: tried again by the caller)
        QTimer::singleShot(0, this, [done] { done(0, {}); });
        return;
    }
    QNetworkRequest req = serverRequest(QUrl(dialBase() + "/api/v1" + path)); // (with Switchboard-Client-Api: required here)
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    // a take is answered once the launcher beside the browser has control (the server waits up to 15 s)
    req.setTransferTimeout(route == QLatin1String("control") ? 20000 : 10000);
    QNetworkReply *r = m_net.post(req, body);
    connect(r, &QNetworkReply::finished, this, [r, done] {
        r->deleteLater();
        done(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), r->readAll());
    });
}

void Backend::closeStream() {
    ++m_streamGeneration;
    if (m_stream) {
        QNetworkReply *r = m_stream;
        m_stream = nullptr;
        r->abort();
        r->deleteLater();
    }
}

void Backend::takeEvents(QByteArray &buf, const std::function<void(const QByteArray &, const QByteArray &)> &each) {
    for (;;) {
        const int end = buf.indexOf("\n\n");
        if (end < 0)
            break;
        const QByteArray block = buf.left(end);
        buf.remove(0, end + 2);
        QByteArray eventName, data;
        for (const QByteArray &line : block.split('\n')) {
            if (line.startsWith("event:"))
                eventName = line.mid(6).trimmed();
            else if (line.startsWith("data:"))
                data += line.mid(5).trimmed();
        }
        each(eventName, data);
    }
}

void Backend::onStreamData() {
    if (!m_stream)
        return;
    // (the status is known once the headers arrive: a refusal's body is not events — consuming it
    //  here would leave the finished handler nothing to read the reason from)
    const int status = m_stream->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status >= 300)
        return;
    m_streamBuf += m_stream->readAll();
    takeEvents(m_streamBuf, [this](const QByteArray &eventName, const QByteArray &data) {
        if (eventName == "ready") {
            setConnected(true);
            m_streamLive = true;
            m_pendingTimer.start(); // (after a reconnect too: what changed meanwhile)
            if (m_streamReadyOnce) {
                resync();
                refreshCommand(); // (its progress isn't replayed)
            }
            m_streamReadyOnce = true;
            refreshApprovals();
            // (Operator's stream with it: a held stream let go, or a reconnect, changes neither
            // `connected` nor /whoami, which are what else opens it)
            syncOperator();
            return;
        }
        if (!data.isEmpty())
            handleEvent(QJsonDocument::fromJson(data).toVariant().toMap());
    });
}

void Backend::handleEvent(const QVariantMap &ev) {
    ++m_changes; // (what's loaded may be stale now: a load asked from here on goes)
    const qint64 id = ev.value("id").toLongLong();
    if (id > 0)
        m_lastEventId = std::max(m_lastEventId, id);
    if (id > 0 && m_streamLive) // (the server's clock, for a running command's time; a replayed event is old)
        serverClock(ev.value("ts").toLongLong());
    const QString type = ev.value("type").toString();
    const QString tid = ev.value("thread_id").toString();
    const QVariantMap p = ev.value("payload").toMap();
    emit eventReceived(ev);
    if (handleResourceEvent(type, p)) // (the store's: not the transcript's, and every 10 s while one runs)
        return;

    if (type.startsWith(QLatin1String("review_")) || (type == "user_message" && (p.contains("review") || p.contains("reply_to"))))
        emit reviewEvent(tid, type);
    if (type == "machines") {
        loadMachines();
        return;
    }
    if (type == "provider" || type == "models") { // a provider renamed or its tier changed; a model's capability test began or ended
        loadModels();
        return;
    }
    if (type == "advisor") { // another app changed the server's default advisor
        emit advisorChanged(p.value("model").toString());
        return;
    }
    if (type == "mcp_servers") { // (global, like machines)
        loadMcpServers();
        return;
    }
    if (type == "feed") { // an item posted, or changed by the user here or in another app
        applyFeedEvent(p);
        return;
    }
    if (type == "work") {
        workAllMoved(p.value("project").toString());
        if (p.value("project").toString() == m_projectId)
            readWorkSoon();
        return;
    }
    if (type == "project_mcp") {
        emit projectMcpChanged(ev.value("project_id").toString());
        return;
    }
    if (type == "auth_confirmation") {
        const QString cid = p.value("id").toString(), st = p.value("status").toString();
        if (!cid.isEmpty() && st != "pending")
            endApproval(cid, st, {});
        refreshApprovals();
        workAllMoved();
        return;
    }
    if (type == "mcp_auth" || type == "inbox_resolved") {
        if (type == "inbox_resolved")
            inboxSettled(p.value("id").toString());
        loadInbox();
        readWorkSoon();
        workAllMoved();
        loadMcpServers();
        return;
    }
    if (type == "backup" || type == "backup_config") {
        loadBackup();
        // any Owner device can change backups: every app hears where they go now
        const QString change = p.value("change").toString(), where = p.value("where").toString();
        if (change == "destination")
            emit toast(tr("Backups now go to %1").arg(where));
        else if (change == "on")
            emit toast(tr("Backups are on: %1").arg(where));
        else if (change == "off")
            emit toast(tr("Backups were turned off"));
        return;
    }
    if (type == "archived_holds") {
        emit archivedHolds(p.value("items").toList(), p.value("checking").toInt());
        return;
    }
    if (type == "archive_deleted") { // what a bulk delete couldn't delete after all
        QVariantList left = p.value("skipped").toList();
        const QString pid = ev.value("project_id").toString();
        if (const auto mine = m_bulkDeletes.find(pid); mine != m_bulkDeletes.end()) {
            if (mine->running == 0) {
                mine->ended.append(QVariant(p));
                return;
            }
            --mine->running;
            mine->kept = keptOnce(mine->kept, left);
            if (!left.isEmpty()) // (its toast takes the answer's place)
                left = mine->kept;
            forgetBulkDelete(pid);
        }
        if (left.size() == 1)
            emit toast(tr("An archived chat wasn't deleted: %1").arg(left.first().toMap().value("reason").toString()));
        else if (left.size() > 1)
            emit toast(tr("%1 archived chats weren't deleted: %2").arg(left.size()).arg(whyKept(left)));
        return;
    }
    if (type == "automation") // (also in an agent's chat, whose transcript shows it)
        applyAutomation(p);
    if (type == "thread_deleted") {
        const QString id = p.value("id").toString();
        for (BulkDelete &d : m_bulkDeletes) // (one kept, then taken by the next)
            d.kept.removeIf([&](const QVariant &k) { return k.toMap().value("id") == id; });
        if (forgetThread(id))
            emit threadsChanged();
        emit archiveMoved();
        loadInbox(); // its questions went with it
        if (!m_pendingTimer.isActive()) // a coordinator's pending spawns went too (the server sends no pending_spawn for them)
            m_pendingTimer.start();
        return;
    }
    if (type == "project_deleted") {
        const QString id = p.value("id").toString();
        for (auto it = m_threads.begin(); it != m_threads.end();) {
            if (it.value().toMap().value("project_id").toString() == id) {
                m_history.remove(it.key()); // (and its copy)
                m_historyOrder.removeOne(it.key());
                it = m_threads.erase(it);
            } else {
                ++it;
            }
        }
        if (!m_threads.contains(m_threadId)) {
            m_threadId.clear();
            clearCommands();
            setHistoryLoading(false);
            emit threadSelected();
        }
        emit threadsChanged();
        if (id == m_projectId)
            m_projectId.clear(); // refresh opens another
        ++m_projectMoves;
        refresh();
        for (int k = m_feed.size() - 1; k >= 0; --k) {
            if (m_feed[k].toMap().value("project_id").toString() == id)
                m_feed.removeAt(k);
        }
        emit feedChanged();
        return;
    }
    // (an error row on a chat that waits for its model: a server that says the wait's end, after
    // 6 hours, with nothing but that row. Its record says whether it still waits)
    if (type == "error" && p.value("kind") != "model_unreachable" && m_threads.value(tid).toMap().contains("model_wait"))
        askModelWait(tid);
    if (type == "thread") {
        if (id > 0)
            m_threadEventAt.insert(p.value("id").toString(), id); // (loadThreads: newer than a list on its way)
        QVariantMap t = p;
        const QVariantMap local = m_threads.value(t.value("id").toString()).toMap();
        t.insert("unread", local.value("unread", false));
        t.insert("pending", local.value("pending", 0)); // kept by the client from message events
        if (local.contains("placement"))
            t.insert("placement", local.value("placement")); // why it runs where it does
        if (local.contains("start"))
            t.insert("start", local.value("start")); // where its start is
        if (local.value("updated").toLongLong() > t.value("updated").toLongLong()) {
            t.insert("status", local.value("status")); // a status event newer than this snapshot
            t.insert("updated", local.value("updated"));
        }
        if (t.value("status") == "error" && local.contains("model_wait")) {
            // (not on events: as the record said, until it's read again. Archiving it or marking it
            // done ends the wait with no status of its own, and the record says so only after the
            // server's next sweep: waitsForModel)
            t.insert("model_wait", local.value("model_wait"));
            askModelWait(t.value("id").toString());
        }
        m_threads.insert(t.value("id").toString(), t);
        if (local.value("archived").toBool() != t.value("archived").toBool())
            emit archiveMoved();
        scheduleTree();
        if (t.value("id") == m_threadId)
            emit threadChanged();
    } else if (type == "status" && m_threads.contains(tid)) {
        QVariantMap t = m_threads.value(tid).toMap();
        t.insert("status", p.value("status"));
        t.insert("updated", ev.value("ts"));
        if (p.value("status") != "starting")
            t.remove("start"); // (its steps end with the start)
        else if (tid == m_threadId && !t.contains("start")) // (a start that began while the stream was away: its step, unless one comes)
            QTimer::singleShot(1500, this, [this] { if (!m_threads.value(m_threadId).toMap().contains("start")) refreshStart(); });
        if (p.value("status") == "running")
            t.insert("pending", 0); // its queued messages are being worked on
        else if (p.contains("pending"))
            t.insert("pending", p.value("pending").toInt()); // the server's count: ours misses a turn that ends before it runs
        // waiting for its model (CHAT-018; switchboard-core: docs/site/reference/client-contract.md,
        // "Waiting for the model"): any status but error ends the wait
        if (const QVariantMap wait = p.value("model_wait").toMap(); p.value("status") == "error" && !wait.isEmpty()) {
            t.insert("model_wait", wait); // (newer servers say it on the event: nothing to read)
            m_modelWaitAsk.remove(tid);
            m_modelWaitAsking.remove(tid);
        } else if (p.value("status") == "error") {
            // (none on it: it doesn't wait, or no longer (6 hours, archived), or the server is one
            // that says it on the record only. The record says which; until then, as it was)
            askModelWait(tid);
        } else {
            t.remove("model_wait");
            m_modelWaitAsk.remove(tid);
            m_modelWaitAsking.remove(tid); // (an answer on its way is for the error it left)
        }
        m_threads.insert(tid, t);
        scheduleTree();
        if (tid == m_threadId) {
            emit threadChanged();
            if (p.value("status") != "running" && p.value("status") != "starting")
                m_chat.endStreaming();
        }
    } else if (type == "placed" && m_threads.contains(tid)) { // the chat header says why it starts there
        QVariantMap t = m_threads.value(tid).toMap();
        t.insert("placement", QVariantMap{{"machine", p.value("machine")}, {"reason", p.value("reason")}, {"warning", p.value("warning").toString()}});
        m_threads.insert(tid, t);
        if (tid == m_threadId)
            emit threadChanged();
    } else if (type == "start_phase" && m_threads.contains(tid)) { // a start's step (image, download…)
        QVariantMap t = m_threads.value(tid).toMap();
        if (p.value("phase").toString().isEmpty())
            t.remove("start");
        else
            t.insert("start", startWithOffset(p));
        m_threads.insert(tid, t);
        scheduleTree();
        if (tid == m_threadId)
            emit threadChanged();
    } else if (type == "interjected" && m_threads.contains(tid)) { // a busy agent took its waiting messages mid-turn
        QVariantMap t = m_threads.value(tid).toMap();
        if (t.value("pending").toInt() > 0) {
            t.insert("pending", std::max(0, t.value("pending").toInt() - int(p.value("mail_ids").toList().size())));
            m_threads.insert(tid, t);
            scheduleTree();
            if (tid == m_threadId)
                emit threadChanged();
        }
    } else if ((type == "user_message" || (type == "agent_message" && p.value("to") == tid)) && m_threads.contains(tid)) {
        QVariantMap t = m_threads.value(tid).toMap();
        // starts_turn false: an agent's held mid-turn news, or a message to a coordinator the user
        // stopped, waits for a turn something else starts: not queued (nor in the server's count).
        // switchboard-core: docs/site/reference/client-contract.md
        if (t.value("status") != "running" && t.value("status") != "starting" && p.value("starts_turn", true).toBool()) { // waits for the agent
            t.insert("pending", t.value("pending").toInt() + 1);
            m_threads.insert(tid, t);
            scheduleTree();
        }
    } else if (type == "project") {
        ++m_projectMoves;
        bool known = false, listChanged = false; // the sidebar re-renders only for a real change
        for (auto &v : m_projects)
            if (v.toMap().value("id") == p.value("id")) {
                known = true;
                if (v.toMap().value("name") != p.value("name")) {
                    v = p;
                    listChanged = true;
                }
            }
        if (!known) {
            m_projects.append(p);
            listChanged = true;
        }
        if (listChanged) {
            m_projectsLoaded = true; // (a project is known: the list is no longer an unanswered "not yet")
            emit projectsChanged();
            scheduleTree();
        }
        if (p.value("id") == m_projectId) {
            const QVariant secrets = m_project.value("secrets"), problems = m_project.value("repo_problems");
            const bool logins = m_project.contains("registry_logins"), mirrors = m_project.contains("repo_mirrors");
            const QVariant mirrorMap = m_project.value("repo_mirrors");
            const QVariant loginList = m_project.value("registry_logins");
            m_project = p;
            m_project.insert("secrets", secrets);
            m_project.insert("repo_problems", problems); // (until loadProject brings the new ones)
            if (mirrors)
                m_project.insert("repo_mirrors", mirrorMap);
            if (logins)
                m_project.insert("registry_logins", loginList);
            emit projectChanged();
            if (!m_mainError.isEmpty())
                findMain(false); // e.g. a default model was just chosen
            loadProject();
        }
    } else if (type == "pending_spawn") { // the sidebar's pending rows
        if (!m_pendingTimer.isActive())
            m_pendingTimer.start();
    } else if (type == "timer") { // the open chat's timers (the header's chip)
        if (tid == m_threadId && !m_timersTimer.isActive())
            m_timersTimer.start();
    } else if (type == "pulls" || type == "pr_status") { // the project's pull requests (the panel, the header's count)
        if (!workAllSupported())
            workAllMoved(ev.value("project_id").toString());
        if (ev.value("project_id") == m_projectId && !m_pullsTimer.isActive())
            m_pullsTimer.start();
    } else if (ev.value("project_id") != m_projectId && (type == "build_log" || type == "build" || type == "artifact" || type == "artifacts_deleted")) {
        // another project's build or artifacts: nothing on screen to update
    } else if (type == "build_log") {
        m_buildLog += p.value("text").toString() + "\n";
        if (m_buildLog.size() > 40000)
            m_buildLog = m_buildLog.right(30000);
        if (!m_buildLogTimer.isActive())
            m_buildLogTimer.start();
    } else if (type == "build") {
        loadProject();
    } else if (type == "question" || type == "answer" || type == "approval" || type == "approval_resolved" || type == "automation_notice" || type == "resource_notice") {
        if (type == "answer" || type == "approval_resolved")
            inboxSettled(p.value("id").toString());
        else if (type == "question")
            m_unlisted.insert(p.value("id").toString(), ++m_changes);
        loadInbox();
        if (type == "resource_notice")
            workAllMoved();
    } else if (type == "artifact") {
        dropArtifactCache(p.value("id").toString()); // (its newest version isn't known until the list answers)
        loadArtifacts();
        if (m_artifact.value("id") == p.value("id") && p.value("by") != "user" && !m_artifactHeld)
            openArtifact(p.value("id").toString());
    } else if (type == "artifacts_deleted") {
        // (whoever deleted them: the user's own delete, here or on another device, has no
        // thread and no row in a transcript, so the open chat's cards are marked from here)
        artifactsAreGone(p.value("ids").toStringList());
        loadArtifacts();
        if (p.value("ids").toList().contains(m_artifact.value("id")))
            closeArtifact();
    } else if (type == "memory_write" || type == "memory_tidied") {
        emit memoryChanged();
    } else if ((type == "skill_saved" || type == "skill_deleted") && ev.value("project_id") == m_projectId) {
        emit skillsChanged();
    } else if (type == "handoff") {
        loadThreads();
    } else if (type == "connection") {
        loadConnections();
    } else if (type == "chat_stats" && tid == m_threadId) {
        m_stats = p;
        emit statsChanged();
    } else if (type == "todo_update" && !tid.isEmpty()) {
        m_todosOf.insert(tid, p.value("items").toList());
        helpersTouched();
        if (tid == m_threadId) {
            ++m_todosRev;
            m_todos = p.value("items").toList();
            emit todosChanged();
        }
    } else if (type == "subagent_started") {
        m_todosOf.insert(p.value("child").toString(), {}); // new: nothing to load
        if (p.value("role") == "memory") // (the memory view shows a tidy at work)
            emit memoryChanged();
    }
    if (m_chatUsageWatched && (type == "chat_stats" || type == "run_finished") && isUnder(tid, m_threadId))
        loadChatUsage();
    if (!tid.isEmpty() && type == "tool_progress") {
        const QString kind = p.value("kind").toString(), title = p.value("title").toString();
        const QPair<QString, QString> st{ChatModel::stage(kind, title), ChatModel::subject(kind, title)};
        if (m_stageOf.value(tid) != st) {
            m_stageOf.insert(tid, st);
            helpersTouched();
        }
    } else if (!tid.isEmpty() && type == "reasoning_delta" && m_stageOf.value(tid).first != ChatModel::tr("Thinking")) {
        m_stageOf.insert(tid, {ChatModel::tr("Thinking"), {}});
        helpersTouched();
    } else if (!tid.isEmpty() && m_stageOf.contains(tid)
               && (type == "assistant_delta" || type == "run_started" || type == "run_finished" || type == "status")) {
        m_stageOf.remove(tid); // writing its answer, or between runs: no step to show
        helpersTouched();
    }

    if (tid.isEmpty())
        return;
    if (!(tid == m_threadId && m_historyLoading))
        cacheLive(tid, ev); // (while its history loads, the buffered events join after it)
    if (tid == m_threadId) {
        commandEvent(type, p);
        if (type == "tool_progress")
            setActivity(ChatModel::stage(p.value("kind").toString(), p.value("title").toString()));
        else if (type == "reasoning_delta")
            setActivity(ChatModel::tr("Thinking"));
        else if (type == "assistant_delta" || type == "run_finished")
            setActivity({});
        else if (type == "status" && p.value("status") != "running")
            setActivity({});
        if (m_historyLoading)
            m_historyBuffer.append(ev);
        else
            m_chat.apply(ev);
    } else if (m_threads.contains(tid) && (type == "assistant_text" || type == "question" || type == "subagent_finished")) {
        QVariantMap t = m_threads.value(tid).toMap();
        if (!t.value("unread").toBool()) {
            t.insert("unread", true);
            m_threads.insert(tid, t);
            scheduleTree();
        }
    }
}

// POST /server/update's body: a release server moves to a pre-release only when asked to on
// purpose (switchboard-core: docs/site/reference/client-contract.md), and the app asks for one
// only when its pin is one. Servers from before the field ignore it.
QVariantMap Backend::serverUpdateBody(const QString &pin, const QByteArray &binarySha256, const QByteArray &sig) {
    QVariantMap body{{"version", pin}, {"binary_sha256", QString::fromLatin1(binarySha256)}};
    if (!sig.isEmpty())
        body["sig_sha256"] = QString::fromLatin1(QCryptographicHash::hash(sig, QCryptographicHash::Sha256).toHex());
    if (SemVer::isPrerelease(pin))
        body["prerelease"] = true;
    return body;
}
