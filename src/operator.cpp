// Operator: the assistant built into the server (switchboard-core: docs/site/reference/operator.md).
// Its own routes, its own stream (its own event sequence) and its own transcript; nothing of it
// is in /threads, /stream or a project's events. Shown only while /whoami says "operator": true.
#include "backend.h"
#include "markdown.h"

#include <QJSEngine>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSettings>
#include <QUrlQuery>
#include <algorithm>

// the conversation made for files that no message was sent to yet
static const QString kDraftKey = QStringLiteral("operator/draft");

static QString pathId(const QString &id) { return QString::fromLatin1(QUrl::toPercentEncoding(id)); }

// What Operator's transcript takes from its stream and its history: the contract's event types
// alone, each with the contract's payload fields alone ("Events"). The transcript is drawn by
// the chat's row delegates, which know many more rows (a pull request's card opens its address
// in the browser, a file's opens the file, an approval answers for the open chat): none of them
// may be made by Operator's stream, whatever it carries. Operator's own rows (a proposal, the
// health check, a feed post, news of a chat) show their fields as plain text, so they pass whole.
QVariantMap Backend::operatorTranscriptEvent(const QVariantMap &ev) {
    static const QHash<QString, QStringList> fields = {
        {"user_message", {"text", "chat", "attachments"}},
        {"attachment_preview", {"sha", "preview"}},
        {"run_started", {}},
        {"assistant_delta", {"message_id", "text"}},
        {"assistant_text", {"message_id", "text"}},
        {"reasoning_delta", {"message_id", "text"}},
        {"reasoning", {"message_id", "text"}},
        {"tool_progress", {"id", "title"}},
        {"tool_call", {"id", "title", "status", "input", "output"}},
        {"run_finished", {"reason", "note"}},
        {"error", {"message"}},
    };
    static const QSet<QString> own = {"op_proposal", "op_health", "op_feed_post", "op_news"};
    const QString type = ev.value("type").toString();
    if (own.contains(type))
        return ev;
    const auto it = fields.constFind(type);
    if (it == fields.constEnd())
        return {};
    const QVariantMap from = ev.value("payload").toMap();
    QVariantMap payload;
    for (const QString &k : *it)
        if (from.contains(k))
            payload.insert(k, from.value(k));
    if (payload.contains("attachments")) { // (the user's files, with the fields their cards use alone)
        static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{64}$"));
        QVariantList files;
        for (const QVariant &v : payload.value("attachments").toList()) {
            const QVariantMap f = v.toMap();
            if (!hex.match(f.value("sha").toString()).hasMatch())
                continue;
            QVariantMap file;
            for (const char *k : {"sha", "name", "mime", "size", "w", "h", "preview"})
                if (f.contains(k))
                    file.insert(k, f.value(k));
            files.append(file);
        }
        payload.remove("attachments");
        if (!files.isEmpty())
            payload.insert("attachments", files);
    }
    // (a step is Operator's own, whatever kind the event names: its title is the server's line
    // as it is (ChatModel's titledKind), never a chat's command, file or switchboard_ tool)
    if (type == "tool_progress" || type == "tool_call")
        payload.insert("kind", "operator");
    QVariantMap out = ev;
    out.insert("payload", payload);
    return out;
}

QVariantList Backend::operatorConversations() const {
    QVariantList list;
    list.reserve(m_opConvs.size());
    for (const QVariant &c : m_opConvs)
        if (m_opDraft.isEmpty() || c.toMap().value("id") != m_opDraft)
            list.append(c);
    std::stable_sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        const qint64 ua = a.toMap().value("updated").toLongLong(), ub = b.toMap().value("updated").toLongLong();
        return ua != ub ? ua > ub : a.toMap().value("created").toLongLong() > b.toMap().value("created").toLongLong();
    });
    return list;
}

int Backend::operatorWaiting() const {
    int n = 0;
    for (const QVariant &c : m_opConvs)
        n += std::max(0, c.toMap().value("waiting").toInt());
    return n;
}

// ---------- the stream ----------

// Open while the server has Operator and the app is connected (the badge stays current), else
// closed. The first time: GET /operator (settings, conversations), then the stream from the
// start (there is no route that names its newest event), whose replay brings everything since
// on top; after that a reconnect resumes from the last event seen.
void Backend::syncOperator() {
    if (!operatorSupported()) {
        closeOperatorStream();
        m_opReconnect.stop();
        dropOperator();
        return;
    }
    if (!operatorAllowed()) {
        closeOperatorStream();
        m_opReconnect.stop();
        return; // (connecting again, and the chats' stream live again, call this again)
    }
    if (m_opStream || m_opStarting)
        return;
    if (m_opLastId > 0)
        return openOperatorStream();
    m_opStarting = true;
    call("GET", "/operator", {}, [this](const QString &err, const QVariant &data) {
        m_opStarting = false;
        if (!operatorAllowed())
            return; // (gone, or disconnected meanwhile: asked again when it is back)
        if (!err.isEmpty()) {
            operatorRetry();
            return;
        }
        applyOperatorSnapshot(data.toMap());
        if (!m_opStream)
            openOperatorStream();
    });
}

bool Backend::operatorAllowed() const {
    // (not while the claim or pair gate stands in for the app: its stream would only be refused,
    //  again and again)
    return operatorSupported() && m_connected && m_baseChecked && !blocked() && !m_streamHeld && m_securityGate.isEmpty();
}

// Again in a moment: 1.5 s after a stream that was live dropped (the contract's), longer each
// time while it doesn't come up at all (a server that refuses it isn't asked every 1.5 s
// for as long as the app runs), at most every 30 s.
void Backend::operatorRetry() {
    m_opReconnect.setInterval(std::min(30000, m_opRetryMs << std::min(m_opFailures, 5)));
    ++m_opFailures;
    m_opReconnect.start();
}

void Backend::openOperatorStream() {
    closeOperatorStream();
    if (QString err; !serverOk(&err))
        return;
    QUrl url(dialBase() + "/api/v1/operator/stream");
    QUrlQuery q;
    q.addQueryItem("since", QString::number(m_opLastId));
    url.setQuery(q);
    QNetworkRequest req = serverRequest(url);
    req.setRawHeader("Accept", "text/event-stream");
    req.setTransferTimeout(45000); // (a ping every 20 s: a silent 45 s is a dead connection)
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    const int gen = ++m_opStreamGen;
    m_opStreamBuf.clear();
    m_opLive = false; // (its replay comes first)
    m_opFromStart = m_opLastId == 0;
    m_opStream = m_net.get(req);
    connect(m_opStream, &QNetworkReply::readyRead, this, &Backend::onOperatorStreamData);
    connect(m_opStream, &QNetworkReply::finished, this, [this, gen] {
        if (gen != m_opStreamGen || !m_opStream)
            return;
        onOperatorStreamData(); // (what came with its end)
        QNetworkReply *r = m_opStream;
        m_opStream = nullptr;
        r->deleteLater();
        operatorRetry(); // resumes from m_opLastId
    });
}

void Backend::closeOperatorStream() {
    ++m_opStreamGen;
    if (m_opStream) {
        QNetworkReply *r = m_opStream;
        m_opStream = nullptr;
        r->abort();
        r->deleteLater();
    }
}

void Backend::onOperatorStreamData() {
    if (!m_opStream)
        return;
    m_opStreamBuf += m_opStream->readAll();
    takeEvents(m_opStreamBuf, [this](const QByteArray &name, const QByteArray &data) {
        if (name == "ready") { // the replay is over: what it changed is told once
            m_opLive = true;
            m_opFailures = 0; // (it came up: a drop from here is asked again after 1.5 s)
            if (m_opSettingsStale) { // (the replay from the start had older settings: as they are now)
                m_opSettingsStale = false;
                loadOperatorSettings();
            }
            if (m_opListDirty)
                operatorListChanged();
            if (m_opSettingsDirty)
                emit operatorSettingsChanged();
            m_opListDirty = m_opSettingsDirty = false;
            return;
        }
        if (!data.isEmpty())
            handleOperatorEvent(QJsonDocument::fromJson(data).toVariant().toMap());
    });
}

void Backend::dropOperator() {
    if (!m_opDraft.isEmpty() || m_opDraftWanted) { // (its record stays: deleted when that server is back)
        const QString id = m_opDraft;
        m_opDraft.clear();
        m_opDraftWanted = false;
        emit operatorFilesDropped(id);
    }
    const bool had = !m_opConvs.isEmpty() || !m_opSettings.isEmpty() || !m_opConvId.isEmpty() || m_opChat.rowCount() > 0;
    ++m_opGen;
    m_opConvs.clear();
    m_opSettings.clear();
    m_opConvId.clear();
    m_opScope.clear();
    m_opAbout.clear();
    m_opBuffer.clear();
    m_opHistoryLoading = false;
    m_opLastId = 0;
    m_opFailures = 0;
    m_opListDirty = m_opSettingsDirty = m_opSettingsStale = false;
    m_opAbout.clear();
    const bool undone = !m_opUndone.isEmpty();
    m_opUndone.clear();
    m_opChat.clear();
    if (undone)
        emit operatorUndoneChanged();
    if (!had)
        return;
    emit operatorSettingsChanged();
    emit operatorConversationsChanged();
    emit operatorConversationChanged();
}

void Backend::applyOperatorSnapshot(const QVariantMap &data) {
    m_opSettings = data.value("settings").toMap();
    for (const QVariant &c : data.value("conversations").toList())
        putOperatorConversation(c.toMap());
    // one an earlier run made for files and never sent to
    if (const QString id = QSettings().value(kDraftKey).toString(); !id.isEmpty() && id != m_opDraft && m_opConvs.contains(id)) {
        QSettings().remove(kDraftKey);
        if (m_opConvs.value(id).toMap().value("title").toString().isEmpty())
            forgetOperatorConversation(id);
    }
    emit operatorSettingsChanged();
    operatorListChanged();
}

void Backend::putOperatorConversation(const QVariantMap &conv) {
    const QString id = conv.value("id").toString();
    if (id.isEmpty())
        return;
    // Never back to an older state: the first stream replays every stored event on top of the
    // snapshot (and an answer may cross an event), so a conversation's earlier states come
    // after its newest one. Its `updated` says which is which.
    const auto held = m_opConvs.constFind(id);
    if (held != m_opConvs.constEnd() && conv.value("updated").toLongLong() < held->toMap().value("updated").toLongLong())
        return;
    m_opConvs.insert(id, conv);
}

void Backend::operatorListChanged() {
    emit operatorConversationsChanged();
    emit operatorConversationChanged(); // (the open one's running and waiting may have moved)
}

void Backend::handleOperatorEvent(const QVariantMap &ev) {
    const qint64 id = ev.value("id").toLongLong();
    if (id > 0) {
        if (id <= m_opLastId)
            return; // (seen already)
        m_opLastId = id;
    }
    const QString type = ev.value("type").toString();
    const QVariantMap p = ev.value("payload").toMap();
    const QString conv = ev.value("thread_id").toString();
    if (type == "op_conversation") {
        putOperatorConversation(p);
    } else if (type == "op_conversation_deleted") {
        const QString gone = p.value("id").toString();
        const bool held = m_opConvs.contains(m_opConvId);
        if (gone == m_opDraft)
            setOperatorDraft({});
        if (gone == "*") {
            // Every conversation there was then. In the replay "then" is in the past: the ones
            // made since (the snapshot's, the open one) stay.
            const qint64 at = ev.value("ts").toLongLong();
            QStringList erased;
            for (auto it = m_opConvs.begin(); it != m_opConvs.end();) {
                if (!m_opLive && at > 0 && it->toMap().value("created").toLongLong() > at) {
                    ++it;
                    continue;
                }
                erased.append(it.key());
                it = m_opConvs.erase(it);
            }
            if (erased.contains(m_opDraft))
                setOperatorDraft({});
            for (const QString &id : std::as_const(erased))
                emit operatorFilesDropped(id);
        } else {
            m_opConvs.remove(gone);
            emit operatorFilesDropped(gone);
        }
        if (!m_opConvId.isEmpty() && (gone == m_opConvId || (gone == "*" && (m_opLive || held) && !m_opConvs.contains(m_opConvId)))) {
            // the open one is gone (deleted elsewhere too): a new one in its scope
            ++m_opGen;
            m_opConvId.clear();
            m_opHistoryLoading = false;
            m_opBuffer.clear();
            m_opChat.clear();
        }
    } else if (type == "op_settings") {
        // The replay from the start comes after the snapshot, and its settings are every
        // earlier state (today's use as it was then): not taken, read again once it is over.
        if (!m_opLive && m_opFromStart) {
            m_opSettingsStale = true;
            return;
        }
        m_opSettings = p;
        if (m_opLive)
            emit operatorSettingsChanged();
        else
            m_opSettingsDirty = true;
        return;
    } else {
        // the open conversation's transcript (its rows; other conversations' are read when opened)
        if (!conv.isEmpty() && conv == m_opConvId) {
            const QVariantMap row = operatorTranscriptEvent(ev);
            if (row.isEmpty())
                return; // (not a row of Operator's)
            if (m_opHistoryLoading)
                m_opBuffer.append(row);
            else
                m_opChat.apply(row);
        }
        return;
    }
    if (m_opLive)
        operatorListChanged();
    else
        m_opListDirty = true;
}

// ---------- settings ----------

void Backend::loadOperatorSettings() {
    if (!operatorSupported())
        return;
    call("GET", "/operator", {}, [this](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || !operatorSupported())
            return;
        // (the settings alone: the conversations are the stream's, which may be newer)
        m_opSettings = data.toMap().value("settings").toMap();
        emit operatorSettingsChanged();
    });
}

void Backend::setOperatorSettings(const QVariantMap &fields) {
    if (!operatorSupported())
        return;
    call("PUT", "/operator/settings", fields, [this](const QString &err, const QVariant &data) {
        if (!err.isEmpty()) {
            emit toast(tr("Operator's settings weren't saved: %1").arg(err));
            emit operatorSettingsChanged(); // (the form shows what is still set)
            return;
        }
        m_opSettings = data.toMap();
        emit operatorSettingsChanged();
    });
}

// ---------- conversations ----------

void Backend::openOperatorConversation(const QString &id) {
    if (!operatorSupported() || id.isEmpty())
        return;
    leaveOperatorDraft(id);
    const int gen = ++m_opGen;
    m_opConvId = id;
    m_opScope = m_opConvs.value(id).toMap().value("scope").toString();
    m_opBuffer.clear();
    m_opHistoryLoading = true;
    m_opChat.clear();
    emit operatorConversationChanged();
    loadOperatorHistory(id, gen, {});
}

// The whole conversation, a page at a time from its newest (they are short); the live events
// that came meanwhile go on after it.
void Backend::loadOperatorHistory(const QString &id, int gen, const QVariantList &later) {
    static constexpr int kPage = 500, kMost = 5000;
    QString path = "/operator/conversations/" + pathId(id) + "/events?last=" + QString::number(kPage);
    if (!later.isEmpty())
        path += "&before=" + QString::number(later.first().toMap().value("id").toLongLong());
    callStatus("GET", path, {}, [this, id, gen, later](int status, const QString &err, const QVariant &data) {
        if (gen != m_opGen)
            return; // (another conversation opened meanwhile)
        if (status == 404) { // deleted meanwhile
            m_opConvs.remove(id);
            ++m_opGen;
            m_opConvId.clear();
            m_opHistoryLoading = false;
            m_opBuffer.clear();
            m_opChat.clear();
            operatorListChanged();
            return;
        }
        if (!err.isEmpty()) {
            emit toast(tr("Operator's conversation didn't load: %1").arg(err));
            m_opHistoryLoading = false;
            for (const QVariant &e : std::as_const(m_opBuffer))
                m_opChat.apply(e.toMap());
            m_opBuffer.clear();
            emit operatorConversationChanged();
            return;
        }
        const QVariantList page = data.toList();
        const QVariantList all = page + later;
        // (a page that brings nothing older ends it: never the same page asked for again)
        const bool older = !page.isEmpty() && (later.isEmpty() || page.first().toMap().value("id").toLongLong() < later.first().toMap().value("id").toLongLong());
        if (page.size() >= kPage && all.size() < kMost && older)
            return loadOperatorHistory(id, gen, all);
        QVariantList rows;
        rows.reserve(all.size());
        for (const QVariant &e : all)
            if (const QVariantMap row = operatorTranscriptEvent(e.toMap()); !row.isEmpty())
                rows.append(row);
        m_opChat.load(rows);
        for (const QVariant &e : std::as_const(m_opBuffer))
            m_opChat.apply(e.toMap()); // (ones the history has already are skipped by their id)
        m_opBuffer.clear();
        if (!m_opConvs.value(id).toMap().value("running").toBool())
            m_opChat.endStreaming();
        m_opHistoryLoading = false;
        emit operatorConversationChanged();
    });
}

void Backend::newOperatorConversation(const QString &scope) {
    if (!operatorSupported())
        return;
    leaveOperatorDraft({});
    ++m_opGen;
    m_opConvId.clear();
    m_opScope = operatorGlobal() ? QString() : scope;
    m_opBuffer.clear();
    m_opHistoryLoading = false;
    m_opChat.clear();
    emit operatorConversationChanged();
}

void Backend::operatorSend(const QString &text, const QVariantList &attachments) {
    const QString t = text.trimmed();
    if ((t.isEmpty() && attachments.isEmpty()) || !operatorSupported())
        return;
    if (!m_opConvId.isEmpty())
        return sendOperatorMessage(m_opConvId, t, attachments);
    if (m_opCreating) { // (a first message, or a first file, is making it already)
        emit operatorSendFailed(t, tr("The conversation is still being made"), attachments, {});
        return;
    }
    const int gen = m_opGen;
    createOperatorConversation([this, t, attachments, gen](const QString &err, const QString &id) {
        if (!err.isEmpty()) {
            if (m_opDraftWanted) // (files were added meanwhile)
                emit operatorConversationNotMade(err);
            m_opDraftWanted = false;
            emit operatorSendFailed(t, err, attachments, {});
            return;
        }
        if (gen == m_opGen && m_opConvId.isEmpty()) // (still the new one on the page: it is this one now)
            takeOperatorConversation(id);
        operatorListChanged();
        sendOperatorMessage(id, t, attachments);
    });
}

// A new conversation in the scope picked for it; done(error, id).
void Backend::createOperatorConversation(std::function<void(const QString &, const QString &)> done) {
    m_opCreating = true;
    emit operatorSendingChanged();
    call("POST", "/operator/conversations", QVariantMap{{"scope", m_opScope}}, [this, done](const QString &err, const QVariant &data) {
        const QVariantMap conv = data.toMap();
        if (err.isEmpty())
            putOperatorConversation(conv);
        done(err, conv.value("id").toString());
        m_opCreating = false; // (a message is on its way: still sending)
        emit operatorSendingChanged();
        if (m_opDraftWanted && m_opConvId.isEmpty()) // (files of another new one waited for this)
            startOperatorDraft();
    });
}

void Backend::takeOperatorConversation(const QString &id) {
    ++m_opGen;
    m_opDraftWanted = false;
    emit operatorConversationMade(id);
    m_opConvId = id;
    m_opScope = m_opConvs.value(id).toMap().value("scope").toString();
}

void Backend::startOperatorDraft() {
    if (!operatorFiles() || !m_opConvId.isEmpty())
        return;
    m_opDraftWanted = true;
    if (m_opCreating)
        return;
    createOperatorConversation([this](const QString &err, const QString &id) {
        if (!err.isEmpty()) {
            if (m_opDraftWanted)
                emit operatorConversationNotMade(err);
            m_opDraftWanted = false;
        } else if (m_opDraftWanted && m_opConvId.isEmpty()) {
            setOperatorDraft(id);
            takeOperatorConversation(id);
            operatorListChanged();
        } else {
            forgetOperatorConversation(id);
            operatorListChanged();
        }
    });
}

void Backend::discardOperatorDraft() {
    if (m_opDraftWanted || (!m_opDraft.isEmpty() && m_opDraft == m_opConvId))
        newOperatorConversation(m_opScope);
}

// The page goes to another conversation (or a new one, ""): one made for files alone goes.
void Backend::leaveOperatorDraft(const QString &to) {
    if (m_opConvId.isEmpty())
        emit operatorFilesDropped({});
    m_opDraftWanted = false;
    if (m_opDraft.isEmpty() || m_opDraft == to)
        return;
    const QString id = m_opDraft;
    setOperatorDraft({});
    emit operatorFilesDropped(id);
    forgetOperatorConversation(id);
}

void Backend::setOperatorDraft(const QString &id) {
    m_opDraft = id;
    if (id.isEmpty())
        QSettings().remove(kDraftKey);
    else
        QSettings().setValue(kDraftKey, id);
}

void Backend::forgetOperatorConversation(const QString &id) {
    m_opConvs.remove(id);
    call("DELETE", "/operator/conversations/" + pathId(id), {});
}

void Backend::sendOperatorMessage(const QString &id, const QString &text, const QVariantList &attachments) {
    ++m_opSending;
    emit operatorSendingChanged();
    const bool draft = id == m_opDraft;
    if (draft) {
        setOperatorDraft({});
        operatorListChanged();
    }
    QVariantMap body{{"text", text}};
    if (!attachments.isEmpty()) {
        QVariantList files;
        for (const QVariant &a : attachments)
            files.append(QVariantMap{{"sha", a.toMap().value("sha")}, {"name", a.toMap().value("name")}});
        body.insert("attachments", files);
    }
    callStatus("POST", "/operator/conversations/" + pathId(id) + "/messages", body,
         [this, id, text, attachments, draft](int status, const QString &err, const QVariant &) {
             --m_opSending;
             emit operatorSendingChanged();
             if (err.isEmpty())
                 return;
             // (refused: still nothing sent to it; no answer: it may have arrived)
             if (draft && status > 0 && id == m_opConvId && m_opDraft.isEmpty() && m_opConvs.value(id).toMap().value("title").toString().isEmpty()) {
                 setOperatorDraft(id);
                 operatorListChanged();
             }
             emit operatorSendFailed(text, err, attachments, id); // (a reached daily cap says so: 429's words)
         });
}

void Backend::operatorStop() {
    if (m_opConvId.isEmpty())
        return;
    call("POST", "/operator/conversations/" + pathId(m_opConvId) + "/stop", {}, [this](const QString &err, const QVariant &) {
        if (!err.isEmpty())
            emit toast(tr("Operator wasn't stopped: %1").arg(err));
    });
}

void Backend::deleteOperatorConversation(const QString &id) {
    if (id.isEmpty())
        return;
    call("DELETE", "/operator/conversations/" + pathId(id), {}, [this, id](const QString &err, const QVariant &) {
        if (!err.isEmpty()) {
            emit toast(tr("The conversation wasn't deleted: %1").arg(err));
            return;
        }
        m_opConvs.remove(id); // (its event says the same)
        emit operatorFilesDropped(id);
        if (id == m_opConvId)
            newOperatorConversation(m_opScope);
        operatorListChanged();
    });
}

void Backend::unfollowOperatorChat(const QString &chat) {
    if (m_opConvId.isEmpty() || chat.isEmpty())
        return;
    call("DELETE", "/operator/conversations/" + pathId(m_opConvId) + "/following/" + pathId(chat), {}, [this](const QString &err, const QVariant &data) {
        if (!err.isEmpty()) {
            emit toast(tr("Operator still follows it: %1").arg(err));
            return;
        }
        putOperatorConversation(data.toMap());
        operatorListChanged();
    });
}

void Backend::clearOperatorConversations(const QJSValue &done) {
    QJSValue fn = done;
    call("DELETE", "/operator/conversations", {}, [this, fn](const QString &err, const QVariant &) mutable {
        if (err.isEmpty()) {
            m_opConvs.clear();
            if (!m_opConvId.isEmpty())
                newOperatorConversation(m_opScope);
            operatorListChanged();
        } else {
            emit toast(tr("The conversations weren't deleted: %1").arg(err));
        }
        if (fn.isCallable())
            fn.call({err.isEmpty() ? QJSValue(QJSValue::NullValue) : QJSValue(err)});
    });
}

void Backend::askOperatorAbout(const QString &threadId) {
    if (!operatorSupported() || !m_threads.contains(threadId))
        return;
    const QVariantMap t = m_threads.value(threadId).toMap();
    const QString project = t.value("project_id").toString();
    if (operatorGlobal()) { // its one conversation, with the chat named in the message (never sent from here)
        QString name;
        for (const QVariant &p : std::as_const(m_projects))
            if (p.toMap().value("id") == project)
                name = p.toMap().value("name").toString();
        const QString title = t.value("title").toString().simplified();
        const bool readOnly = m_opConvs.value(m_opConvId).toMap().value("read_only").toBool();
        if (m_opConvId.isEmpty() || readOnly) {
            QString open;
            for (const QVariant &c : operatorConversations()) // (the newest first)
                if (!c.toMap().value("read_only").toBool()) {
                    open = c.toMap().value("id").toString();
                    break;
                }
            if (!open.isEmpty())
                openOperatorConversation(open);
            else if (readOnly)
                newOperatorConversation({});
        }
        emit operatorRequested();
        emit operatorDraft(threadId == mainOf(project) || title.isEmpty() ? tr("About %1's coordinator: ").arg(name) : tr("About “%1” in %2: ").arg(title, name));
        return;
    }
    call("POST", "/operator/conversations", QVariantMap{{"scope", project}, {"chat", threadId}},
         [this, threadId](const QString &err, const QVariant &data) {
             if (!err.isEmpty()) {
                 emit toast(tr("Operator couldn't start a conversation: %1").arg(err));
                 return;
             }
             const QVariantMap conv = data.toMap();
             const QString id = conv.value("id").toString();
             putOperatorConversation(conv);
             m_opAbout.insert(id, threadId);
             operatorListChanged();
             openOperatorConversation(id);
             emit operatorRequested();
         });
}

// ---------- proposals and posts ----------

// A proposal as the server answered it: its card changes in place (the event says the same).
void Backend::applyProposal(const QVariantMap &proposal) {
    if (proposal.value("conversation_id").toString() != m_opConvId || m_opConvId.isEmpty())
        return;
    m_opChat.apply(QVariantMap{{"type", "op_proposal"}, {"thread_id", m_opConvId}, {"payload", proposal}});
}

void Backend::answerProposal(const QString &id, const QString &answer, const QString &title, const QJSValue &done) {
    QJSValue fn = done;
    auto finish = [fn]() mutable {
        if (fn.isCallable())
            fn.call();
    };
    if (id.isEmpty() || (answer != "approve" && answer != "deny"))
        return finish();
    auto answered = [this, finish](int status, const QString &err, const QVariant &data) mutable {
        if (err.isEmpty()) {
            applyProposal(data.toMap());
        } else if (status == 409) { // answered meanwhile (elsewhere, or expired): as it is now
            emit toast(err);
            call("GET", "/operator/proposals", {}, [this](const QString &e, const QVariant &list) {
                if (e.isEmpty())
                    for (const QVariant &p : list.toList())
                        applyProposal(p.toMap());
            });
        } else if (err != QLatin1String("cancelled")) { // (the confirmation given up: the card waits on)
            emit toast(tr("Not answered: %1").arg(err));
        }
        finish();
    };
    const QString path = "/operator/proposals/" + pathId(id) + "/answer";
    callKeyed("POST", path, QVariantMap{{"answer", answer}}, "confirm_required",
              [this, answered, path, title](int status, const QString &err, const QVariant &data, const QByteArray &sent) mutable {
                  if (status == 409 && err == "confirm_required")
                      return holdConfirmed(m_base, dialBase(), "POST", path, tr("Operator: %1").arg(title), sent, "application/json", answered);
                  answered(status, err, data);
              });
}

void Backend::undoOperatorPost(const QString &itemId) {
    if (itemId.isEmpty() || m_opUndone.contains(itemId))
        return;
    call("PATCH", "/feed/" + pathId(itemId), QVariantMap{{"dismissed", true}}, [this, itemId](const QString &err, const QVariant &data) {
        if (!err.isEmpty()) {
            emit toast(tr("Not undone: %1").arg(err));
            return;
        }
        m_opUndone.insert(itemId);
        emit operatorUndoneChanged();
        applyFeedEvent(QVariantMap{{"item", data}}); // (it leaves the Dashboard's feed)
    });
}

// ---------- links ----------

bool Backend::openInAppLink(const QString &url) {
    if (url.startsWith(QLatin1String("chat:"), Qt::CaseInsensitive) || url.startsWith(QLatin1String("color:"), Qt::CaseInsensitive))
        return openLink(url);
    emit toast(tr("Operator's links stay in the app"));
    return false;
}

bool Backend::openDeepLink(const QString &href) {
    const QVariantMap d = Markdown::deepLink(href);
    if (d.isEmpty()) {
        emit toast(tr("Not a link Operator can open: %1").arg(href.left(120)));
        return false;
    }
    const QString kind = d.value("kind").toString(), id = d.value("id").toString();
    const auto has = [&id](const QVariantList &list) {
        return std::any_of(list.cbegin(), list.cend(), [&id](const QVariant &v) { return v.toMap().value("id").toString() == id; });
    };
    if (kind == "settings") {
        // Settings' tabs by their keys (Settings.qml)
        static const QHash<QString, int> tabs = {{"models", 0}, {"connections", 1}, {"usage", 2}, {"server", 3}, {"machines", 4},
                                                 {"chat", 5}, {"backups", 6}, {"web-search", 7}, {"export", 8},
                                                 {"notifications", 9}, {"resources", 10}, {"operator", 11}};
        if (d.value("tab") == "operator" && !operatorSupported()) {
            emit toast(tr("This server has no Operator"));
            return false;
        }
        openSettings(tabs.value(d.value("tab").toString()));
        return true;
    }
    if (kind == "project") {
        if (!has(m_projects)) {
            emit toast(tr("That project is gone"));
            return false;
        }
        openProjectSettings(id, d.value("section").toString());
        return true;
    }
    if (kind == "machine") {
        if (!has(m_machines)) {
            emit toast(tr("That machine is gone"));
            return false;
        }
        openMachine(id, {});
        return true;
    }
    if (kind == "automation") {
        if (!has(m_automations)) {
            emit toast(tr("That automation is gone"));
            return false;
        }
        openAutomation(id);
        return true;
    }
    if (!m_threads.contains(id)) { // chat, draft
        emit toast(tr("That chat is gone"));
        return false;
    }
    if (kind == "draft") {
        emit draftRequested(id, d.value("text").toString()); // (the window opens the chat and puts the text in)
        return true;
    }
    selectThread(id);
    return true;
}
