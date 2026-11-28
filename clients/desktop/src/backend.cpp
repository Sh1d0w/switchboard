#include "backend.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QJSEngine>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrlQuery>
#include <algorithm>

Backend::Backend(const QString &baseUrl, const QString &tokenFile, QObject *parent)
    : QObject(parent), m_base(baseUrl), m_tokenFile(tokenFile) {
    m_reconnect.setSingleShot(true);
    m_reconnect.setInterval(1500);
    connect(&m_reconnect, &QTimer::timeout, this, [this] {
        if (!m_connected)
            refresh(); // also re-reads the token in case switchboardd was set up meanwhile
        if (!m_projectId.isEmpty())
            openStream();
    });
    // Bursts of status events rebuild the sidebar once.
    m_treeTimer.setSingleShot(true);
    m_treeTimer.setInterval(0);
    connect(&m_treeTimer, &QTimer::timeout, this, &Backend::rebuildTree);
    // Build output arrives line by line; publish it a few times a second.
    m_buildLogTimer.setSingleShot(true);
    m_buildLogTimer.setInterval(150);
    connect(&m_buildLogTimer, &QTimer::timeout, this, &Backend::buildLogChanged);
}

bool Backend::readToken() {
    QFile f(m_tokenFile);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    m_token = QString::fromUtf8(f.readAll()).trimmed();
    return !m_token.isEmpty();
}

QByteArray Backend::token() {
    if (m_token.isEmpty())
        readToken();
    return m_token.toUtf8();
}

void Backend::setError(const QString &e) {
    if (e == m_error)
        return;
    m_error = e;
    emit errorChanged();
}

void Backend::setConnected(bool c) {
    if (c == m_connected)
        return;
    m_connected = c;
    emit connectedChanged();
    if (c)
        setError({});
}

// ---------- REST ----------

void Backend::call(const QString &method, const QString &path, const QVariant &body, Callback cb) {
    if (m_token.isEmpty() && !readToken()) {
        setConnected(false);
        setError(tr("Switchboard isn't set up yet: start switchboardd (no token at %1).").arg(m_tokenFile));
        if (cb)
            cb(m_error, {});
        m_reconnect.start();
        return;
    }
    QNetworkRequest req(QUrl(m_base + "/api/v1" + path));
    req.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setTransferTimeout(path.startsWith("/models/test") ? 600000 : 60000);
    QByteArray data;
    if (body.isValid() && !body.isNull())
        data = QJsonDocument::fromVariant(body).toJson(QJsonDocument::Compact);
    QNetworkReply *reply = m_net.sendCustomRequest(req, method.toUtf8(), data);
    connect(reply, &QNetworkReply::finished, this, [this, reply, cb] {
        reply->deleteLater();
        const QVariant json = QJsonDocument::fromJson(reply->readAll()).toVariant();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString err;
        if (reply->error() == QNetworkReply::ConnectionRefusedError || reply->error() == QNetworkReply::HostNotFoundError) {
            setConnected(false);
            setError(tr("Can't reach Switchboard at %1. Is switchboardd running?").arg(m_base));
            m_reconnect.start();
            err = m_error;
        } else if (status >= 300) {
            err = json.toMap().value("error").toString();
            if (err.isEmpty())
                err = reply->errorString();
            if (status == 401)
                m_token.clear(); // the daemon may have a new token; re-read next time
        } else if (reply->error() != QNetworkReply::NoError) {
            err = reply->errorString();
        } else {
            setConnected(true);
        }
        if (cb)
            cb(err, json);
    });
}

void Backend::request(const QString &method, const QString &path, const QVariant &body, const QJSValue &callback) {
    QJSValue fn = callback;
    call(method, path, body, [this, fn](const QString &err, const QVariant &data) mutable {
        if (!fn.isCallable() || !m_engine)
            return;
        fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err), m_engine->toScriptValue(data)});
    });
}

// ---------- loading ----------

void Backend::refresh() {
    call("GET", "/projects", {}, [this](const QString &err, const QVariant &data) {
        if (!err.isEmpty())
            return;
        m_projects = data.toList();
        emit projectsChanged();
        if (m_projectId.isEmpty() && !m_projects.isEmpty())
            selectProject(m_projects.last().toMap().value("id").toString());
    });
    loadModels();
    loadInbox();
    loadConnections();
}

void Backend::loadModels() {
    call("GET", "/models", {}, [this](const QString &err, const QVariant &data) {
        if (err.isEmpty()) {
            m_models = data.toList();
            emit modelsChanged();
        }
    });
    call("GET", "/providers", {}, [this](const QString &err, const QVariant &data) {
        if (err.isEmpty()) {
            m_providers = data.toList();
            emit modelsChanged();
        }
    });
}

void Backend::loadInbox() {
    call("GET", "/inbox", {}, [this](const QString &err, const QVariant &data) {
        if (err.isEmpty()) {
            m_inbox = data.toList();
            emit inboxChanged();
        }
    });
}

void Backend::loadArtifacts() {
    if (m_projectId.isEmpty())
        return;
    const QString pid = m_projectId;
    call("GET", "/projects/" + pid + "/artifacts", {}, [this, pid](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || pid != m_projectId)
            return;
        m_artifacts = data.toList();
        emit artifactsChanged();
        for (const auto &a : std::as_const(m_artifacts)) { // keep the open artifact's "latest" current
            const QVariantMap m = a.toMap();
            if (m.value("id") == m_artifact.value("id") && m.value("version").toInt() > m_artifact.value("latest").toInt()) {
                m_artifact.insert("latest", m.value("version"));
                emit artifactChanged();
            }
        }
    });
}

void Backend::loadProject() {
    const QString pid = m_projectId;
    call("GET", "/projects/" + pid, {}, [this, pid](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || pid != m_projectId)
            return;
        const QVariantMap r = data.toMap();
        m_project = r.value("project").toMap();
        m_project.insert("secrets", r.value("secrets"));
        m_buildLog = m_project.value("build_log").toString();
        emit projectChanged();
        emit buildLogChanged();
    });
}

void Backend::loadThreads() {
    const QString pid = m_projectId;
    call("GET", "/projects/" + pid + "/threads", {}, [this, pid](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || pid != m_projectId)
            return;
        QVariantMap byId;
        for (const auto &t : data.toList()) {
            QVariantMap m = t.toMap();
            m.insert("unread", m_threads.value(m.value("id").toString()).toMap().value("unread", false));
            byId.insert(m.value("id").toString(), m);
        }
        m_threads = byId;
        rebuildTree();
        if (m_mainId.isEmpty() || m_threadId.isEmpty()) {
            openMain(); // finds (or creates) the project's chat and opens it
            return;
        }
        emit threadChanged();
    });
}

void Backend::scheduleTree() {
    if (!m_treeTimer.isActive())
        m_treeTimer.start();
}

// The sidebar shows the project's main chat and the helpers below it (older stray chats
// from before "one chat per project" stay out of the way).
void Backend::rebuildTree() {
    QHash<QString, QList<QVariantMap>> kids;
    for (const auto &v : std::as_const(m_threads)) {
        const QVariantMap t = v.toMap();
        const QString parent = t.value("parent_id").toString();
        if (!parent.isEmpty())
            kids[parent].append(t);
    }
    QVariantList out;
    std::function<void(const QVariantMap &, int)> walk = [&](const QVariantMap &t, int depth) {
        QVariantMap row = t;
        row.insert("depth", depth);
        out.append(row);
        auto &children = kids[t.value("id").toString()];
        std::sort(children.begin(), children.end(), [](const QVariantMap &a, const QVariantMap &b) {
            return a.value("created").toLongLong() < b.value("created").toLongLong();
        });
        for (const auto &c : children)
            walk(c, depth + 1);
    };
    if (m_threads.contains(m_mainId))
        walk(m_threads.value(m_mainId).toMap(), 0);
    m_threadModel.update(out);
    emit threadsChanged();
}

// ---------- selection ----------

void Backend::selectProject(const QString &id) {
    if (id == m_projectId)
        return;
    closeStream();
    m_projectId = id;
    m_project.clear();
    for (const auto &p : std::as_const(m_projects))
        if (p.toMap().value("id") == id)
            m_project = p.toMap();
    m_threads.clear();
    m_threadId.clear();
    m_mainId.clear();
    m_mainError.clear();
    emit mainErrorChanged();
    m_todos.clear();
    m_artifacts.clear();
    m_artifact.clear();
    m_buildLog.clear();
    m_chat.clear();
    rebuildTree();
    emit projectChanged();
    emit threadSelected();
    emit threadChanged();
    emit todosChanged();
    emit artifactsChanged();
    emit artifactChanged();
    if (id.isEmpty())
        return;
    // Stream from "now", then load the current state; overlap is de-duplicated by id.
    call("GET", "/projects/" + id + "/last_event", {}, [this, id](const QString &err, const QVariant &data) {
        if (id != m_projectId)
            return;
        if (!err.isEmpty()) { // retry rather than leave the project empty
            QTimer::singleShot(2000, this, [this, id] {
                if (m_projectId == id) {
                    m_projectId.clear();
                    selectProject(id);
                }
            });
            return;
        }
        m_lastEventId = data.toMap().value("id").toLongLong();
        openStream();
        loadProject();
        loadThreads();
        loadArtifacts();
    });
}

void Backend::selectThread(const QString &id) {
    if (id == m_threadId)
        return;
    m_threadId = id;
    m_chat.clear();
    m_todos.clear();
    setActivity({});
    if (m_threads.contains(id) && m_threads.value(id).toMap().value("unread").toBool()) {
        QVariantMap t = m_threads.value(id).toMap();
        t.insert("unread", false);
        m_threads.insert(id, t);
        scheduleTree();
    }
    emit threadSelected();
    emit threadChanged();
    emit todosChanged();
    call("GET", "/threads/" + id, {}, [this, id](const QString &err, const QVariant &data) {
        if (err.isEmpty() && id == m_threadId) {
            m_todos = data.toMap().value("todos").toList();
            emit todosChanged();
        }
    });
    m_historyLoading = true;
    m_historyBuffer.clear();
    loadThreadHistory(id, 0, {}, ++m_historyGeneration);
}

// History is paged (the server returns up to 5000 events per call). Live events for
// the chat are buffered meanwhile and applied after the load; ids de-duplicate.
void Backend::loadThreadHistory(const QString &id, qint64 since, QVariantList acc, int gen) {
    call("GET", "/threads/" + id + "/events?since=" + QString::number(since), {},
         [this, id, acc, gen](const QString &err, const QVariant &data) mutable {
             if (id != m_threadId || gen != m_historyGeneration)
                 return;
             const QVariantList page = err.isEmpty() ? data.toList() : QVariantList{};
             acc += page;
             if (page.size() >= 5000) {
                 loadThreadHistory(id, page.last().toMap().value("id").toLongLong(), acc, gen);
                 return;
             }
             m_chat.load(acc);
             m_historyLoading = false;
             for (const auto &ev : std::as_const(m_historyBuffer))
                 m_chat.apply(ev.toMap());
             m_historyBuffer.clear();
             if (!QStringList{"running", "starting"}.contains(thread().value("status").toString()))
                 m_chat.endStreaming();
         });
}

// ---------- actions ----------

void Backend::sendMessage(const QString &text, bool push, bool pr) {
    if (m_threadId.isEmpty() || text.trimmed().isEmpty())
        return;
    const QVariantMap body{{"text", text}, {"grant", QVariantMap{{"push", push}, {"pr", pr}}}};
    call("POST", "/threads/" + m_threadId + "/messages", body, [this, text](const QString &err, const QVariant &) {
        if (!err.isEmpty())
            emit messageFailed(text, err);
    });
}

void Backend::openMain() {
    if (m_projectId.isEmpty())
        return;
    const QString pid = m_projectId;
    call("POST", "/projects/" + pid + "/main", {}, [this, pid](const QString &err, const QVariant &data) {
        if (pid != m_projectId)
            return;
        if (m_mainError != err) {
            m_mainError = err;
            emit mainErrorChanged();
        }
        if (!err.isEmpty())
            return;
        const QVariantMap t = data.toMap();
        m_mainId = t.value("id").toString();
        if (!m_threads.contains(m_mainId))
            m_threads.insert(m_mainId, t);
        rebuildTree();
        selectThread(m_mainId);
    });
}

void Backend::loadConnections() {
    call("GET", "/connections", {}, [this](const QString &err, const QVariant &data) {
        if (err.isEmpty()) {
            m_connections = data.toList();
            emit connectionsChanged();
        }
    });
}

void Backend::connectGitHub() {
    call("POST", "/connections/github", {}, [this](const QString &err, const QVariant &data) {
        if (!err.isEmpty()) {
            emit toast(err);
            return;
        }
        // Our own setup page on the daemon, which hands over to github.com.
        QDesktopServices::openUrl(QUrl(data.toMap().value("url").toString()));
        emit toast(tr("Finish in your browser: create the app, then pick repositories."));
    });
}

void Backend::stop(bool tree) {
    if (m_threadId.isEmpty())
        return;
    call("POST", "/threads/" + m_threadId + "/stop" + (tree ? "?tree=1" : ""), {}, [this](const QString &err, const QVariant &) {
        if (!err.isEmpty())
            emit toast(err);
    });
}

void Backend::setModel(const QString &modelId) {
    if (m_threadId.isEmpty())
        return;
    call("PATCH", "/threads/" + m_threadId, QVariantMap{{"model_id", modelId}}, [this](const QString &err, const QVariant &data) {
        if (!err.isEmpty()) {
            emit toast(err);
            return;
        }
        const QVariantMap t = data.toMap();
        QVariantMap cur = m_threads.value(t.value("id").toString()).toMap();
        cur.insert("model_id", t.value("model_id"));
        m_threads.insert(t.value("id").toString(), cur);
        scheduleTree();
        emit threadChanged();
    });
}

void Backend::answer(const QString &inboxId, const QString &text) {
    call("POST", "/inbox/" + inboxId + "/answer", QVariantMap{{"text", text}}, [this](const QString &err, const QVariant &) {
        if (!err.isEmpty())
            emit toast(err);
        loadInbox();
    });
}

void Backend::openArtifact(const QString &id, int version) {
    const QString path = "/artifacts/" + id + (version > 0 ? "?version=" + QString::number(version) : QString());
    call("GET", path, {}, [this](const QString &err, const QVariant &data) {
        if (!err.isEmpty()) {
            emit toast(err);
            return;
        }
        const QVariantMap prev = m_artifact;
        m_artifact = data.toMap();
        // "latest" never goes backwards: list refreshes and opens can arrive in any order.
        int latest = m_artifact.value("version").toInt();
        if (prev.value("id") == m_artifact.value("id"))
            latest = std::max(latest, prev.value("latest").toInt());
        for (const auto &a : std::as_const(m_artifacts))
            if (a.toMap().value("id") == m_artifact.value("id"))
                latest = std::max(latest, a.toMap().value("version").toInt());
        m_artifact.insert("latest", latest);
        emit artifactChanged();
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
             m_artifact.insert("latest", m_artifact.value("version"));
             emit artifactChanged();
             emit artifactSaved(m_artifact.value("version").toInt());
             loadArtifacts();
         });
}

// Blob URLs carry no token: QML's network access goes through GuardedNetworkAccessManager,
// which adds it as a header and only talks to the daemon.
QString Backend::blobUrl(const QString &sha) const { return m_base + "/api/v1/blobs/" + sha; }

// Downloads a blob once into the cache (token in a header, never in a URL).
void Backend::cacheBlob(const QString &sha, const QString &name, std::function<void(const QString &path)> done) {
    static const QRegularExpression unsafe("[^A-Za-z0-9._-]");
    static const QRegularExpression hex("^[0-9a-f]{64}$");
    if (!hex.match(sha).hasMatch())
        return;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/attachments";
    QDir().mkpath(dir);
    const QString path = dir + "/" + sha.left(12) + "-" + QString(name).replace(unsafe, "_").right(80);
    if (QFile::exists(path)) {
        done(path);
        return;
    }
    QNetworkRequest req(QUrl(blobUrl(sha)));
    req.setRawHeader("Authorization", "Bearer " + token());
    QNetworkReply *reply = m_net.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, path, done] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit toast(tr("Couldn't download the file: %1").arg(reply->errorString()));
            return;
        }
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(reply->readAll()) < 0 || !f.commit()) {
            emit toast(tr("Couldn't save the file to %1").arg(path));
            return;
        }
        done(path);
    });
}

// Opens a non-media attachment with the desktop's default app, from the local cache.
void Backend::openBlob(const QString &sha, const QString &name) {
    cacheBlob(sha, name, [](const QString &path) { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); });
}

void Backend::fetchBlob(const QString &sha, const QString &name, const QJSValue &callback) {
    QJSValue fn = callback;
    cacheBlob(sha, name, [fn](const QString &path) mutable {
        if (fn.isCallable())
            fn.call({QUrl::fromLocalFile(path).toString()});
    });
}

// Links in agent-written text: only web and mail links leave the app.
bool Backend::openLink(const QString &url) {
    const QUrl u(url);
    if (!QStringList{"http", "https", "mailto"}.contains(u.scheme().toLower())) {
        emit toast(tr("Not opening %1 links from agent content").arg(u.scheme()));
        return false;
    }
    return QDesktopServices::openUrl(u);
}

QVariantMap Backend::modelInfo(const QString &modelId) const {
    for (const auto &m : m_models)
        if (m.toMap().value("id") == modelId)
            return m.toMap();
    return {};
}

QString Backend::modelLabel(const QString &modelId) const {
    const QVariantMap m = modelInfo(modelId);
    if (m.isEmpty())
        return modelId.section('/', -1);
    QString provider;
    for (const auto &p : m_providers)
        if (p.toMap().value("id") == m.value("provider_id"))
            provider = p.toMap().value("name").toString();
    return provider.isEmpty() ? m.value("name").toString() : provider + QStringLiteral(" · ") + m.value("name").toString();
}

// ---------- live events (SSE) ----------

void Backend::openStream() {
    closeStream();
    if (m_projectId.isEmpty() || (m_token.isEmpty() && !readToken()))
        return;
    QUrl url(m_base + "/api/v1/stream");
    QUrlQuery q;
    q.addQueryItem("project", m_projectId);
    q.addQueryItem("since", QString::number(m_lastEventId));
    url.setQuery(q);
    QNetworkRequest req(url);
    req.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    req.setRawHeader("Accept", "text/event-stream");
    // The server pings every 20 s, so a silent 45 s means the connection is dead.
    req.setTransferTimeout(45000);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    const int gen = ++m_streamGeneration;
    m_streamBuf.clear();
    m_stream = m_net.get(req);
    connect(m_stream, &QNetworkReply::readyRead, this, &Backend::onStreamData);
    connect(m_stream, &QNetworkReply::finished, this, [this, gen] {
        if (gen != m_streamGeneration || !m_stream)
            return;
        QNetworkReply *r = m_stream;
        m_stream = nullptr;
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 401) {
            m_token.clear();
        } else if (status == 404) {
            emit toast(tr("This project no longer exists."));
            m_projectId.clear();
            refresh();
            return;
        } else if (r->error() == QNetworkReply::ConnectionRefusedError) {
            setConnected(false);
        }
        m_reconnect.start(); // resumes from m_lastEventId, so nothing is missed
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

void Backend::onStreamData() {
    if (!m_stream)
        return;
    m_streamBuf += m_stream->readAll();
    for (;;) {
        const int end = m_streamBuf.indexOf("\n\n");
        if (end < 0)
            break;
        const QByteArray block = m_streamBuf.left(end);
        m_streamBuf.remove(0, end + 2);
        QByteArray eventName, data;
        for (const QByteArray &line : block.split('\n')) {
            if (line.startsWith("event:"))
                eventName = line.mid(6).trimmed();
            else if (line.startsWith("data:"))
                data += line.mid(5).trimmed();
        }
        if (eventName == "ready") {
            setConnected(true);
            continue;
        }
        if (!data.isEmpty())
            handleEvent(QJsonDocument::fromJson(data).toVariant().toMap());
    }
}

void Backend::handleEvent(const QVariantMap &ev) {
    const qint64 id = ev.value("id").toLongLong();
    if (id > 0)
        m_lastEventId = std::max(m_lastEventId, id);
    const QString type = ev.value("type").toString();
    const QString tid = ev.value("thread_id").toString();
    const QVariantMap p = ev.value("payload").toMap();

    if (type == "thread") {
        QVariantMap t = p;
        t.insert("unread", m_threads.value(t.value("id").toString()).toMap().value("unread", false));
        m_threads.insert(t.value("id").toString(), t);
        scheduleTree();
        if (t.value("id") == m_threadId)
            emit threadChanged();
    } else if (type == "status" && m_threads.contains(tid)) {
        QVariantMap t = m_threads.value(tid).toMap();
        t.insert("status", p.value("status"));
        t.insert("updated", ev.value("ts"));
        m_threads.insert(tid, t);
        scheduleTree();
        if (tid == m_threadId) {
            emit threadChanged();
            if (p.value("status") != "running" && p.value("status") != "starting")
                m_chat.endStreaming();
        }
    } else if (type == "project") {
        const QVariant secrets = m_project.value("secrets");
        m_project = p;
        m_project.insert("secrets", secrets);
        bool listChanged = false; // the sidebar re-renders only for a real change
        for (auto &v : m_projects)
            if (v.toMap().value("id") == p.value("id") && v.toMap().value("name") != p.value("name")) {
                v = p;
                listChanged = true;
            }
        emit projectChanged();
        if (listChanged)
            emit projectsChanged();
        if (!m_mainError.isEmpty())
            openMain(); // e.g. a default model was just chosen
        loadProject();
    } else if (type == "build_log") {
        m_buildLog += p.value("text").toString() + "\n";
        if (m_buildLog.size() > 40000)
            m_buildLog = m_buildLog.right(30000);
        if (!m_buildLogTimer.isActive())
            m_buildLogTimer.start();
    } else if (type == "build") {
        loadProject();
    } else if (type == "question" || type == "answer" || type == "approval" || type == "approval_resolved") {
        loadInbox();
    } else if (type == "artifact") {
        loadArtifacts();
        if (m_artifact.value("id") == p.value("id") && p.value("by") != "user")
            openArtifact(p.value("id").toString());
    } else if (type == "handoff") {
        loadThreads();
    } else if (type == "connection") {
        loadConnections();
    } else if (type == "todo_update" && tid == m_threadId) {
        m_todos = p.value("items").toList();
        emit todosChanged();
    }

    if (tid.isEmpty())
        return;
    if (tid == m_threadId) {
        if (type == "tool_progress")
            setActivity(p.value("title").toString().replace("switchboard_", "").section('\n', 0, 0).left(80));
        else if (type == "reasoning_delta")
            setActivity(tr("Thinking"));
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
