#include "chatmodel.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

// The runner's "ready" event (a chat's container started): how long the start took, and its
// steps: "Ready in 4.0 s: repositories 1.2 s, checkout 0.6 s, start script 1.1 s, agent 0.9 s".
// Switchboard's part (server_ms, with prepare_ms) is missing when the server restarted between
// the start and the ready. Times: "0.4 s" (at least 0.1 s), "13 s" from 10 s, "3 min 5 s" from
// a minute. (Tenths round half up in whole numbers, as on Android.)
static QString readyLine(const QVariantMap &p) {
    const auto secs = [](qint64 ms) {
        if (ms >= 60000) {
            const qint64 s = qRound64(ms / 1000.0);
            return s % 60 ? QCoreApplication::translate("ChatModel", "%1 min %2 s").arg(s / 60).arg(s % 60)
                          : QCoreApplication::translate("ChatModel", "%1 min").arg(s / 60);
        }
        return ms >= 10000 ? QCoreApplication::translate("ChatModel", "%1 s").arg(qRound(ms / 1000.0))
                           : QCoreApplication::translate("ChatModel", "%1 s").arg(QString("%1.%2").arg((std::max<qint64>(ms, 100) + 50) / 1000).arg((std::max<qint64>(ms, 100) + 50) / 100 % 10));
    };
    const qint64 total = p.value("server_ms").toLongLong() + p.value("runner_ms").toLongLong();
    const bool repos = p.value("repos").toInt() > 0;
    QStringList parts;
    if (repos && p.contains("prepare_ms"))
        parts << QCoreApplication::translate("ChatModel", "repositories %1").arg(secs(p.value("prepare_ms").toLongLong()));
    if (repos && p.contains("workspace_ms"))
        parts << QCoreApplication::translate("ChatModel", "checkout %1").arg(secs(p.value("workspace_ms").toLongLong()));
    if (p.contains("hook_ms"))
        parts << QCoreApplication::translate("ChatModel", "start script %1").arg(secs(p.value("hook_ms").toLongLong()));
    if (p.contains("agent_ms"))
        parts << QCoreApplication::translate("ChatModel", "agent %1").arg(secs(p.value("agent_ms").toLongLong()));
    const QString head = QCoreApplication::translate("ChatModel", "Ready in %1").arg(secs(total));
    return parts.isEmpty() ? head : head + ": " + parts.join(", ");
}

ChatModel::ChatModel(QObject *parent) : QAbstractListModel(parent) {
    // Streaming text arrives token by token; signal it at most ~30 times a second so
    // the markdown view re-lays out per frame, not per token.
    m_flush.setInterval(33);
    m_flush.setSingleShot(true);
    connect(&m_flush, &QTimer::timeout, this, &ChatModel::flushPending);
}

void ChatModel::flushPending() {
    m_flush.stop();
    for (int row : std::as_const(m_pendingRows))
        if (row < m_items.size())
            emit dataChanged(index(row), index(row), {TextRole, StreamingRole});
    m_pendingRows.clear();
}

void ChatModel::endStreaming() {
    flushPending();
    for (int i = 0; i < m_items.size(); ++i)
        if (m_items[i].streaming) {
            m_items[i].streaming = false;
            emit dataChanged(index(i), index(i), {StreamingRole});
        }
    // (nothing stored says so: a provisional fold goes back to undecided, which history has too;
    // the turn settles on its stored end)
    undoProvisional(true);
    closeWork(true);
}

// A work row's log, to read: const, so a loop over it shares the list rather than copying it.
static const QVariantList logOf(const ChatModel::Item &w) { return w.meta.value("log").toList(); }

QString ChatModel::workId(const Item &w) {
    // (its first step with an id, or line: the same live and from history)
    for (const QVariant &v : logOf(w)) {
        const QVariantMap e = v.toMap();
        if (!e.value("id").toString().isEmpty())
            return "step:" + e.value("id").toString();
        if (e.contains("note"))
            return "note:" + QString::number(e.value("origin").toLongLong()) + ':' + e.value("key").toString();
    }
    return {};
}

void ChatModel::setWorkOpen(int row, bool open) {
    if (row < 0 || row >= m_items.size() || m_items[row].kind != "work")
        return;
    const QString id = workId(m_items[row]);
    if (!id.isEmpty()) {
        if (open && m_open.size() > 500)
            m_open.clear();
        open ? (void)m_open.insert(id) : (void)m_open.remove(id);
    }
    m_items[row].meta["open"] = open;
    emit dataChanged(index(row), index(row), {MetaRole});
}

void ChatModel::setAdviceOpen(int row, bool open) {
    if (row < 0 || row >= m_items.size() || m_items[row].kind != "advice")
        return;
    const qint64 origin = m_items[row].origin; // the advice event's id: the same after a rebuild
    if (origin > 0)
        open ? (void)m_adviceOpen.insert(QString::number(origin)) : (void)m_adviceOpen.remove(QString::number(origin));
    m_items[row].meta["open"] = open;
    emit dataChanged(index(row), index(row), {MetaRole});
}

bool ChatModel::streamingTail() const {
    // (streaming too: once the chat stopped, endStreaming, a text that never got stored isn't
    // waited for: what comes next goes after it, and the text moves after it when it comes)
    return m_tidy && !m_items.isEmpty() && m_items.last().kind == "assistant" && m_items.last().pending && m_items.last().streaming;
}

void ChatModel::insertAt(int row, Item item, bool live) {
    if (live)
        beginInsertRows({}, row, row);
    m_items.insert(row, std::move(item));
    if (m_text >= row)
        ++m_text;
    QSet<int> pending;
    for (int r : std::as_const(m_pendingRows))
        pending.insert(r >= row ? r + 1 : r);
    m_pendingRows = pending;
    reindexFrom(row); // (rows before it keep their places)
    if (live) {
        endInsertRows();
        emit countChanged();
        updateTail();
    }
}

QHash<int, QByteArray> ChatModel::roleNames() const {
    return {{KindRole, "kind"},     {TextRole, "text"},           {TitleRole, "title"},
            {StatusRole, "status"}, {DetailRole, "detail"},       {StreamingRole, "streaming"},
            {TimeRole, "ts"},       {MetaRole, "meta"},           {FreshRole, "fresh"}};
}

QVariant ChatModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_items.size())
        return {};
    const Item &it = m_items.at(index.row());
    switch (role) {
    case KindRole: return it.kind;
    case TextRole: return it.text;
    case TitleRole: return it.title;
    case StatusRole: return it.status;
    case DetailRole: return it.detail;
    case StreamingRole: return it.streaming;
    case TimeRole: return it.ts;
    case MetaRole: return it.meta;
    // Only just-arrived rows animate in; a delegate recreated on scroll-back must not.
    case FreshRole: return it.arrived > 0 && QDateTime::currentMSecsSinceEpoch() - it.arrived < 1500;
    }
    return {};
}

void ChatModel::clear() {
    m_pendingRows.clear();
    m_flush.stop();
    beginResetModel();
    m_items.clear();
    m_index.clear();
    m_maxId = 0;
    m_summaries.clear();
    m_text = -1;
    m_said.clear();
    m_prov = -1;
    m_lastNote = -1;
    m_held.clear();
    m_previews.clear();
    endResetModel();
    emit countChanged();
    updateTail();
}

void ChatModel::load(const QVariantList &events) {
    m_pendingRows.clear();
    m_flush.stop();
    beginResetModel();
    m_items.clear();
    m_index.clear();
    m_maxId = 0;
    m_summaries.clear();
    m_text = -1;
    m_said.clear();
    m_prov = -1;
    m_lastNote = -1;
    m_held.clear();
    m_previews.clear(); // (the replay brings its events again)
    for (const auto &e : events)
        applyInto(e.toMap(), false);
    // Anything still marked streaming in stored history was interrupted. A work row or an advice
    // card the user opened stays open.
    for (auto &it : m_items) {
        it.streaming = false;
        if (it.kind == "work" && !m_open.isEmpty() && m_open.contains(workId(it)))
            it.meta["open"] = true;
        if (it.kind == "advice" && m_adviceOpen.contains(QString::number(it.origin)))
            it.meta["open"] = true;
    }
    endResetModel();
    emit countChanged();
    updateTail();
}

bool ChatModel::apply(const QVariantMap &event) { return applyInto(event, true); }

void ChatModel::setQueued(const QVariantList &events) {
    m_queued.clear();
    for (const auto &v : events)
        m_queued.insert(v.toLongLong());
    for (int r = 0; r < m_items.size(); ++r) {
        Item &it = m_items[r];
        const bool q = it.kind == "user" && m_queued.contains(it.origin);
        if (q == it.meta.value("queued").toBool())
            continue;
        if (q)
            it.meta.insert("queued", true);
        else
            it.meta.remove("queued");
        update(r, true);
    }
    syncDeferred(true);
}

bool ChatModel::stillQueued(const QVariantList &events) const {
    for (const auto &v : events)
        if (m_queued.contains(v.toLongLong()))
            return true;
    return false;
}

// A Send now that waits for the agent's command: its line offers Interrupt anyway while any of
// its messages still waits (meta "waiting")
void ChatModel::syncDeferred(bool live) {
    for (int r = 0; r < m_items.size(); ++r) {
        Item &it = m_items[r];
        if (it.kind != "system" || it.meta.value("icon") != "deferred")
            continue;
        const bool waiting = stillQueued(it.meta.value("events").toList());
        if (waiting == it.meta.value("waiting").toBool())
            continue;
        it.meta.insert("waiting", waiting);
        update(r, live);
    }
}

// A document's preview (switchboard-core: docs/site/reference/client-contract.md, "Document
// previews"): the file as its event had it, with the newest preview an attachment_preview gave.
QVariantMap ChatModel::withPreview(QVariantMap file) const {
    const auto it = m_previews.constFind(file.value("sha").toString());
    if (it != m_previews.constEnd())
        file.insert("preview", *it);
    return file;
}

// attachment_preview: every card of that file in this chat (the user's attachments, an agent's
// files, a helper's files in the main chat) gets the new preview, and so does one made later.
bool ChatModel::applyPreview(const QString &sha, const QVariantMap &preview, bool live) {
    if (sha.isEmpty() || preview.isEmpty())
        return false;
    m_previews.insert(sha, preview);
    bool changed = false;
    auto put = [&](QVariantList &files) {
        bool any = false;
        for (auto &v : files) {
            QVariantMap f = v.toMap();
            if (f.value("sha").toString() != sha || f.value("preview").toMap() == preview)
                continue;
            f.insert("preview", preview);
            v = f;
            any = true;
        }
        return any;
    };
    for (int r = 0; r < m_items.size(); ++r) {
        Item &it = m_items[r];
        bool hit = false;
        if (it.kind == "user" && it.meta.contains("attachments")) {
            QVariantList files = it.meta.value("attachments").toList();
            if ((hit = put(files)))
                it.meta.insert("attachments", files);
        } else if (it.kind == "helperMedia") {
            QVariantList files = it.meta.value("items").toList();
            if ((hit = put(files)))
                it.meta.insert("items", files);
        } else if (it.kind == "media" && it.meta.value("sha").toString() == sha && it.meta.value("preview").toMap() != preview) {
            it.meta.insert("preview", preview);
            hit = true;
        }
        if (hit) {
            update(r, live);
            changed = true;
        }
    }
    return changed;
}

int ChatModel::rowOf(qint64 origin) const {
    for (int i = m_items.size() - 1; origin > 0 && i >= 0; --i)
        if (m_items.at(i).origin == origin)
            return i;
    return -1;
}

void ChatModel::removeRow(int row, bool live) {
    if (live)
        beginRemoveRows({}, row, row);
    { // its keys go (the ones still its own), the rows after it move up (rows before it keep their places)
        const Item &gone = m_items.at(row);
        if (!gone.key.isEmpty() && m_index.value(gone.kind + ':' + gone.key, -1) == row)
            m_index.remove(gone.kind + ':' + gone.key);
        for (const QString &a : gone.aliases)
            if (m_index.value(a, -1) == row)
                m_index.remove(a);
    }
    m_items.removeAt(row);
    m_text = m_text == row ? -1 : m_text > row ? m_text - 1 : m_text;
    reindexFrom(row);
    QSet<int> pending;
    for (int r : std::as_const(m_pendingRows))
        if (r != row)
            pending.insert(r > row ? r - 1 : r);
    m_pendingRows = pending;
    if (!live)
        return;
    endRemoveRows();
    emit countChanged();
    updateTail();
}

// The user's /clear: the transcript before it is no longer shown (the server keeps it as the
// record; the history the app holds stops at the clear too, so scrolling up brings none of it).
void ChatModel::dropAll(bool live) {
    m_pendingRows.clear();
    m_flush.stop();
    m_summaries.clear();
    m_text = -1;
    m_said.clear();
    m_prov = -1;
    m_lastNote = -1;
    m_held.clear();
    if (m_items.isEmpty())
        return;
    if (live)
        beginRemoveRows({}, 0, m_items.size() - 1);
    m_items.clear();
    m_index.clear();
    if (live) {
        endRemoveRows();
        emit countChanged();
        updateTail();
    }
}

void ChatModel::indexRow(int i) {
    if (!m_items[i].key.isEmpty())
        m_index.insert(m_items[i].kind + ':' + m_items[i].key, i);
    for (const QString &a : std::as_const(m_items[i].aliases))
        m_index.insert(a, i);
}

void ChatModel::reindexFrom(int row) {
    for (int i = qMax(0, row); i < m_items.size(); ++i)
        indexRow(i);
}

void ChatModel::reindex() {
    m_index.clear();
    for (int i = 0; i < m_items.size(); ++i) {
        if (!m_items[i].key.isEmpty())
            m_index.insert(m_items[i].kind + ':' + m_items[i].key, i);
        for (const QString &a : std::as_const(m_items[i].aliases))
            m_index.insert(a, i);
    }
}

void ChatModel::updateTail() {
    const bool v = !m_items.isEmpty() && m_items.last().kind == "work" && m_items.last().status != "done";
    if (v != m_tailWorking) {
        m_tailWorking = v;
        emit tailWorkingChanged();
    }
}

int ChatModel::find(const QString &kind, const QString &key) const {
    return key.isEmpty() ? -1 : m_index.value(kind + ':' + key, -1);
}

// Known difference: a tool whose call adds a row of its own (spawn_agent's helper card, say)
// shows its step before that row live, but after it when replayed (progress isn't stored).
void ChatModel::append(Item item, bool live) {
    if (item.kind != "work" && m_prov >= 0)
        undoProvisional(live); // (a stored row before the call: history keeps the text before it)
    if (live && streamingTail()) {
        // Stored while the agent's text streams: history has it before that text (whose final
        // version is stored when it ends), so it goes there, and decides nothing about it.
        // (Only a stored event can come now: the runner ends the text before a step of its own.)
        const int at = m_items.size() - 1;
        item.arrived = QDateTime::currentMSecsSinceEpoch();
        item.origin = m_origin;
        if (item.kind == "work") {
            item.status = "done"; // (the text ends its run)
            m_textJoins = true;
        } else {
            m_textJoins = false;
        }
        insertAt(at, std::move(item), live);
        return;
    }
    const bool openWork = !m_items.isEmpty() && m_items.last().kind == "work" && m_items.last().status != "done";
    if (item.kind != "work") {
        m_text = -1;     // a row other than a step follows the text: it stays a message
        closeWork(live); // anything else after a run of steps ends it (a tool still running
                         // finishes in the summary; the footer shows the activity meanwhile)
    }
    const int row = m_items.size();
    item.arrived = live ? QDateTime::currentMSecsSinceEpoch() : 0;
    item.origin = m_origin;
    if (live)
        beginInsertRows({}, row, row);
    if (!item.key.isEmpty())
        m_index.insert(item.kind + ':' + item.key, row);
    m_items.append(std::move(item));
    if (live) {
        endInsertRows();
        emit countChanged();
        updateTail(); // (a replay sets it once, at the end)
    }
    if (m_tidy && m_items.last().kind == "assistant") { // narration, or a message: what follows decides
        m_text = row;
        m_textJoins = openWork;
    }
}

void ChatModel::markArtifactsDeleted(const QStringList &ids) {
    for (const QString &id : ids) {
        const int row = find("artifact", id);
        if (row >= 0 && m_items.at(row).status != "deleted") {
            m_items[row].status = "deleted";
            update(row, true);
        }
    }
}

void ChatModel::update(int row, bool live) {
    if (live)
        emit dataChanged(index(row), index(row));
}

// A pull or merge request's cards: whose request (the helper's chat), repository and number.
// A compaction's summary, compared without its layout (the gateway's capture and the
// agent's message can differ in spacing).
static QString summaryKey(const QString &s) { return s.simplified(); }

// Does an answer read like a compaction summary (headed sections such as Objective,
// Important Details, Work State)? The chat folds one even when the gateway's event and the
// agent's text don't match.
static bool looksLikeSummary(const QString &text) {
    static const QStringList heads = {"objective", "goal", "important details", "work state", "instructions", "discoveries", "accomplished", "relevant files"};
    int found = 0;
    bool first = true;
    for (const QString &raw : text.split('\n')) {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        if (!line.startsWith('#')) {
            if (first)
                return false; // it must open with a heading
            continue;
        }
        QString h = line;
        while (h.startsWith('#'))
            h.remove(0, 1);
        h = h.trimmed().toLower();
        if (h.endsWith(':'))
            h.chop(1);
        const bool known = heads.contains(h);
        if (first && !known)
            return false;
        first = false;
        found += known;
    }
    return found >= 2;
}

// "Context compacted" and a line of stats under it: the size it was at and the summary's.
static QString compactionStats(qint64 from, qint64 limit, const QString &summary) {
    QStringList parts;
    const QLocale loc;
    if (from > 0)
        parts << (limit > 0 ? QObject::tr("%1 of %2 tokens").arg(loc.toString(from), loc.toString(limit)) : QObject::tr("%1 tokens").arg(loc.toString(from)));
    const int words = summary.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts).size();
    if (words > 0)
        parts << (words == 1 ? QObject::tr("summary of 1 word") : QObject::tr("summary of %1 words").arg(loc.toString(words)));
    return parts.join(" · ");
}

static QString prKey(const QString &owner, const QString &repo, int number) {
    return owner + '|' + repo + '#' + QString::number(number);
}
// what a pr_status event says about the request, copied onto its cards
static const char *const kPrStatus[] = {"state", "draft", "checks", "conflict", "reviews", "changes_requested", "checked", "title", "url"};

// a reasoning effort level as the transcript names it ("Effort set to high")
static QString effortName(const QString &level) {
    if (level == QLatin1String("xhigh"))
        return ChatModel::tr("extra high");
    return level; // minimal, low, medium, high, max
}

static QString oneLine(const QString &s, int n) {
    QString t = s.simplified();
    return t.size() > n ? t.left(n) + QStringLiteral("…") : t;
}

// ---- timers: when, in words ----

QString ChatModel::timeSpan(qint64 ms) {
    if (ms < 60 * 1000) // (and a due time just past: the server fires it within 20 s)
        return tr("under a minute");
    const qint64 min = (ms + 30 * 1000) / (60 * 1000); // to the nearest minute: "in 30m" as set, not 29m
    if (min < 60)
        return tr("%1m").arg(min);
    return min % 60 == 0 ? tr("%1h").arg(min / 60) : tr("%1h %2m").arg(min / 60).arg(min % 60);
}

QString ChatModel::runTime(qint64 ms) {
    const qint64 sec = std::max<qint64>(0, ms / 1000);
    if (sec < 60)
        return tr("%1s").arg(sec);
    if (sec < 3600)
        return tr("%1m %2s").arg(sec / 60).arg(sec % 60);
    return tr("%1h %2m").arg(sec / 3600).arg(sec / 60 % 60);
}

QString ChatModel::timerNext(const QVariantMap &timer, qint64 now) {
    return tr("in %1").arg(timeSpan(timer.value("due").toLongLong() - now));
}

QString ChatModel::timerRepeat(const QVariantMap &timer) {
    const qint64 every = timer.value("every_s").toLongLong();
    if (every <= 0)
        return {};
    return tr("then every %1 · fired %2 of %3").arg(timeSpan(every * 1000)).arg(timer.value("fires").toInt()).arg(timer.value("max_fires").toInt());
}

// ---- the agent's steps, folded into one row per run (tidy mode) ----

// "Memory tidied: 3 lines removed, 1 added, 1 note added, 1 question for you", worked out by
// the server from the memory's history (not from what the tidy says it did)
static QString tidyLine(const QVariantMap &p) {
    auto n = [&](const char *k) { return p.value(k).toInt(); };
    QStringList parts;
    if (n("removed") > 0)
        parts << (n("removed") == 1 ? ChatModel::tr("1 line removed") : ChatModel::tr("%1 lines removed").arg(n("removed")));
    if (n("added") > 0)
        parts << ChatModel::tr("%1 added").arg(n("added"));
    if (n("notes_added") > 0)
        parts << (n("notes_added") == 1 ? ChatModel::tr("1 note added") : ChatModel::tr("%1 notes added").arg(n("notes_added")));
    if (n("notes_changed") > 0)
        parts << (n("notes_changed") == 1 ? ChatModel::tr("1 note changed") : ChatModel::tr("%1 notes changed").arg(n("notes_changed")));
    if (n("notes_removed") > 0)
        parts << (n("notes_removed") == 1 ? ChatModel::tr("1 note deleted") : ChatModel::tr("%1 notes deleted").arg(n("notes_removed")));
    if (parts.isEmpty() && n("changes") > 0) // edits that kept the line count
        parts << (n("changes") == 1 ? ChatModel::tr("1 change") : ChatModel::tr("%1 changes").arg(n("changes")));
    if (p.value("rules_changed").toBool())
        parts << ChatModel::tr("rules changed");
    if (n("questions") > 0)
        parts << (n("questions") == 1 ? ChatModel::tr("1 question for you") : ChatModel::tr("%1 questions for you").arg(n("questions")));
    if (parts.isEmpty())
        return ChatModel::tr("Memory tidied: nothing needed changing");
    return ChatModel::tr("Memory tidied: %1").arg(parts.join(QStringLiteral(", ")));
}

static QString baseName(const QString &path) {
    const QString p = path.trimmed();
    return p.section('/', -1).isEmpty() ? p : p.section('/', -1);
}

// Initial titles are just the tool's name; they say nothing worth showing.
static bool bareToolName(const QString &t) {
    static const QSet<QString> names = {"bash", "read", "write", "edit", "multiedit", "patch", "grep", "glob", "list",
                                        "ls", "webfetch", "fetch", "websearch", "task", "todowrite", "todoread"};
    return names.contains(t.trimmed().toLower());
}

// Kinds that say what a tool does. Titles (agent-controlled) only name the tool when the
// kind doesn't, so a command can't pass itself off as a Switchboard step by its wording.
static bool concreteKind(const QString &kind) {
    static const QSet<QString> kinds = {"read", "edit", "delete", "move", "search", "execute", "fetch"};
    return kinds.contains(kind);
}
// (Operator's steps, kind "operator": their title is a line the server wrote, with a chat's
// title in it ("Read transcript · Fix the todo list"), never a tool's name to read into)
static bool titledKind(const QString &kind) { return concreteKind(kind) || kind == QLatin1String("operator"); }
static bool switchboardTool(const QString &kind, const QString &t) { return !titledKind(kind) && t.startsWith(QLatin1String("switchboard_")); }
static bool todoTool(const QString &kind, const QString &t) { return !titledKind(kind) && t.contains(QLatin1String("todo"), Qt::CaseInsensitive); }

namespace {
QHash<QString, QString> &mcpNames() {
    static QHash<QString, QString> names;
    return names;
}
// a field of a tool call's input (JSON, possibly clipped: then found in the text)
QString inputField(const QString &input, const QString &key) {
    const QJsonObject o = QJsonDocument::fromJson(input.toUtf8()).object();
    if (o.contains(key))
        return o.value(key).toString().simplified();
    const QRegularExpression re(QStringLiteral("\"%1\"\\s*:\\s*\"([A-Za-z0-9_.-]{1,128})\"").arg(key));
    return re.match(input).captured(1);
}
}

void ChatModel::setMcpNames(const QVariantList &servers) {
    QHash<QString, QString> names;
    for (const QVariant &v : servers) {
        const QVariantMap m = v.toMap();
        names.insert(m.value("slug").toString(), m.value("name").toString().simplified().left(40));
    }
    mcpNames() = names;
}

QString ChatModel::mcpName(const QString &slug) { return mcpNames().value(slug); }

// What a working chat is doing, in a few words: Switchboard's tools by name (one ending in
// "_" is a prefix; the first match wins), then the agent's own tools by kind. The header's
// status pill is sized for the widest of these (stageWords), so a word that isn't in these
// tables would be cut off there: add new ones here, never in stage() itself.
namespace {
struct Stage {
    const char *match;
    const char *word;
};
const Stage toolStages[] = {
    {"spawn_agent", QT_TRANSLATE_NOOP("ChatModel", "Starting an agent")},
    {"wait_for_messages", QT_TRANSLATE_NOOP("ChatModel", "Waiting for agents")},
    {"send_message", QT_TRANSLATE_NOOP("ChatModel", "Messaging an agent")},
    {"read_mail", QT_TRANSLATE_NOOP("ChatModel", "Reading a message")},
    {"team_status", QT_TRANSLATE_NOOP("ChatModel", "Checking on agents")},
    {"drop_pending", QT_TRANSLATE_NOOP("ChatModel", "Dropping a pending agent")},
    {"report", QT_TRANSLATE_NOOP("ChatModel", "Reporting back")},
    {"ask_user", QT_TRANSLATE_NOOP("ChatModel", "Asking you")},
    {"attach", QT_TRANSLATE_NOOP("ChatModel", "Attaching a file")},
    {"web_search", QT_TRANSLATE_NOOP("ChatModel", "Searching the web")},
    {"mcp_tools", QT_TRANSLATE_NOOP("ChatModel", "Checking connected tools")},
    {"mcp_call", QT_TRANSLATE_NOOP("ChatModel", "Using a connected tool")}, // (or "Using <the server's name>")
    {"push_branch", QT_TRANSLATE_NOOP("ChatModel", "Pushing the branch")},
    {"open_pull_request", QT_TRANSLATE_NOOP("ChatModel", "Opening a pull request")},
    {"memory_", QT_TRANSLATE_NOOP("ChatModel", "Using project memory")},
    {"artifact_delete", QT_TRANSLATE_NOOP("ChatModel", "Deleting artifacts")},
    {"artifact_search", QT_TRANSLATE_NOOP("ChatModel", "Looking through artifacts")},
    {"artifact_list", QT_TRANSLATE_NOOP("ChatModel", "Looking through artifacts")},
    {"artifact_read", QT_TRANSLATE_NOOP("ChatModel", "Looking through artifacts")},
    {"artifact_", QT_TRANSLATE_NOOP("ChatModel", "Writing an artifact")},
};
const Stage kindStages[] = {
    {"read", QT_TRANSLATE_NOOP("ChatModel", "Reading")},
    {"edit", QT_TRANSLATE_NOOP("ChatModel", "Editing")},
    {"delete", QT_TRANSLATE_NOOP("ChatModel", "Deleting")},
    {"move", QT_TRANSLATE_NOOP("ChatModel", "Moving files")},
    {"search", QT_TRANSLATE_NOOP("ChatModel", "Searching the code")},
    {"execute", QT_TRANSLATE_NOOP("ChatModel", "Running")},
    {"fetch", QT_TRANSLATE_NOOP("ChatModel", "Browsing the web")},
    {"think", QT_TRANSLATE_NOOP("ChatModel", "Thinking")},
};
const char *const planStage = QT_TRANSLATE_NOOP("ChatModel", "Updating the plan");
const char *const otherStage = QT_TRANSLATE_NOOP("ChatModel", "Working");
} // namespace

QString ChatModel::stage(const QString &kind, const QString &title, const QString &input) {
    const QString t = title.trimmed();
    if (switchboardTool(kind, t)) {
        QString tool = t.mid(12);
        for (int i = 0; i < tool.size(); ++i)
            if (!(tool[i].isLower() || tool[i] == '_')) {
                tool.truncate(i);
                break;
            }
        for (const Stage &s : toolStages) {
            const QLatin1String match(s.match);
            if (match.endsWith(QLatin1Char('_')) ? !tool.startsWith(match) : tool != match)
                continue;
            if (tool == QLatin1String("mcp_call")) {
                const QString name = mcpName(inputField(input, QStringLiteral("server")));
                if (!name.isEmpty())
                    return tr("Using %1").arg(name);
            }
            return tr(s.word);
        }
        return tr(otherStage);
    }
    if (todoTool(kind, t))
        return tr(planStage);
    for (const Stage &s : kindStages)
        if (kind == QLatin1String(s.match))
            return tr(s.word);
    return tr(otherStage);
}

// Every word stage() may say (but a connected tool server's own name), each once.
QStringList ChatModel::stageWords() {
    QStringList out{tr(otherStage), tr(planStage)};
    for (const Stage &s : toolStages)
        out << tr(s.word);
    for (const Stage &s : kindStages)
        out << tr(s.word);
    out.removeDuplicates();
    return out;
}

// The query of a web search, from the call's input (JSON, clipped when long).
static QString searchQuery(const QString &input) {
    const QJsonObject o = QJsonDocument::fromJson(input.toUtf8()).object();
    QString q = o.value("query").toString();
    if (q.isEmpty()) { // clipped JSON: find the query in the text, and decode its escapes
        static const QRegularExpression re(QStringLiteral(R"re("query"\s*:\s*"((?:[^"\\]|\\.)*))re"));
        QString raw = re.match(input).captured(1);
        if (raw.endsWith('\\') && !raw.endsWith(QLatin1String("\\\\")))
            raw.chop(1); // (cut inside an escape)
        const QJsonArray a = QJsonDocument::fromJson(QStringLiteral("[\"%1\"]").arg(raw).toUtf8()).array();
        q = a.isEmpty() ? raw : a.first().toString();
    }
    q = q.simplified();
    const QString site = o.value("site").toString().simplified();
    if (!q.isEmpty() && !site.isEmpty())
        q += QStringLiteral(" · ") + site;
    return q;
}

QString ChatModel::subject(const QString &kind, const QString &title, const QString &input) {
    const QString t = title.trimmed();
    if (switchboardTool(kind, t) && t.startsWith(QLatin1String("switchboard_web_search"))) {
        const QString q = searchQuery(input);
        return q.size() > 90 ? q.left(90) + QStringLiteral("…") : q;
    }
    if (switchboardTool(kind, t) && t.startsWith(QLatin1String("switchboard_mcp_call")))
        return inputField(input, QStringLiteral("tool")); // the tool's name
    if (t.isEmpty() || bareToolName(t) || switchboardTool(kind, t) || todoTool(kind, t))
        return {};
    QString s = (kind == "read" || kind == "edit" || kind == "delete") && !t.contains(' ') ? baseName(t) : t.section('\n', 0, 0).simplified();
    return s.size() > 90 ? s.left(90) + QStringLiteral("…") : s;
}

static QString category(const QString &kind) {
    if (kind == "read" || kind == "search" || kind == "execute" || kind == "fetch" || kind == "edit")
        return kind;
    if (kind == "delete" || kind == "move")
        return "edit";
    return "other";
}

// Widens a work row's time span to include ts (0 = unknown).
static void stamp(ChatModel::Item &w, qint64 ts) {
    if (ts <= 0)
        return;
    if (w.meta.value("start").toLongLong() <= 0 || ts < w.meta.value("start").toLongLong())
        w.meta["start"] = ts;
    if (ts > w.meta.value("end").toLongLong())
        w.meta["end"] = ts;
}

QList<QPair<QString, QString>> ChatModel::currentHelpers() const {
    QList<QPair<QString, QString>> out;
    for (int i = m_items.size() - 1; i >= 0 && m_items[i].kind != "user"; --i)
        if (m_items[i].kind == "helper")
            out.prepend({m_items[i].key, m_items[i].status});
    return out;
}

// A work row's log: its steps ({id, cat, stage, subject, tool, ts}; tool: a Switchboard tool's
// name; a message between agents {cat, stage, ts}) and the agent's narration ({note, key, n,
// ts, origin}: n numbers it, the rest makes it a message again) in order.
static void addLog(ChatModel::Item &w, const QVariantMap &entry) {
    QVariant &v = w.meta["log"];
    if (v.typeId() != QMetaType::QVariantList)
        v = QVariantList{};
    static_cast<QVariantList *>(v.data())->append(entry); // (in place: no copy of the log, unless the view holds one)
}

int ChatModel::openWorkRow(qint64 ts, bool live) {
    if (live && streamingTail()) { // a stored step while the text streams: in the run before it
        const int t = m_items.size() - 1;
        if (m_textJoins && t > 0 && m_items[t - 1].kind == "work")
            return t - 1;
    } else if (!m_items.isEmpty() && m_items.last().kind == "work" && m_items.last().status != "done") {
        return m_items.size() - 1;
    }
    Item w;
    w.kind = "work";
    w.ts = ts;
    w.meta = {{"start", ts}, {"end", ts}, {"steps", 0}}; // (ts may be 0: stamp() fills it in)
    const bool before = live && streamingTail();
    append(std::move(w), live);
    return before ? m_items.size() - 2 : m_items.size() - 1;
}

// The run ended (the turn finished or a new one began): its row becomes a summary.
void ChatModel::closeWork(bool live) {
    if (m_items.isEmpty() || m_items.last().kind != "work" || m_items.last().status == "done")
        return;
    m_items.last().status = "done";
    update(m_items.size() - 1, live);
    if (live)
        updateTail();
}

// ---- the agent's narration, demoted into its work row (tidy mode) ----

bool ChatModel::narration(const QString &text) {
    const QString s = text.trimmed();
    if (s.isEmpty() || s.size() > 280 || s.endsWith(QLatin1Char('?')))
        return false;
    // a line that opens a list, a heading, a quote, a table or a code block; a table's rule
    // (switchboard-core: docs/site/reference/client-contract.md, "Narration", gives this same pattern)
    static const QRegularExpression structured(QStringLiteral(
        R"((?:^|\n)[ \t]*(?:[-*+][ \t]|\d{1,3}[.)][ \t]|#{1,6}(?:[ \t\n]|$)|>|\||```|~~~)|:?-{3,}:?[ \t]*\||\|[ \t]*:?-{3,})"));
    return !structured.match(s).hasMatch();
}

// The Switchboard tools that never make a row of their own: they only read, wait or message.
// Any other Switchboard tool may (a card, an approval, a line), live before its row and
// replayed after it, so it decides nothing about the text before it.
bool ChatModel::mayMakeRow(const QString &kind, const QString &title) {
    const QString t = title.trimmed();
    if (!switchboardTool(kind, t))
        return false;
    QString tool = t.mid(12);
    for (int i = 0; i < tool.size(); ++i)
        if (!(tool[i].isLower() || tool[i] == '_')) {
            tool.truncate(i);
            break;
        }
    static const QSet<QString> quiet = {"wait_for", "wait_for_messages", "send_message", "read_mail", "team_status", "list_agents", "web_search",
                                        "mcp_tools", "memory_read", "memory_search", "memory_list", "artifact_list", "artifact_read",
                                        "artifact_search", "project_bootstrap", "project_pull_requests", "list_pull_requests",
                                        "read_issue", "automation_list", "skill", "drop_pending"};
    return !quiet.contains(tool);
}

// the newest line of narration, as the folded row shows it: one line, without markup's marks
static QString captionOf(const QString &note) {
    QString c = note;
    c.remove(QLatin1Char('`'));
    c.remove(QStringLiteral("**"));
    c.remove(QStringLiteral("__"));
    return oneLine(c, 300);
}

static void recaption(ChatModel::Item &w) {
    int notes = 0;
    QString last;
    for (const QVariant &v : logOf(w)) {
        const QVariantMap e = v.toMap();
        if (e.contains("note")) {
            ++notes;
            last = e.value("note").toString();
        }
    }
    if (notes == 0) { // (as a row that never had any)
        w.meta.remove("notes");
        w.meta.remove("caption");
        return;
    }
    w.meta["notes"] = notes;
    w.meta["caption"] = captionOf(last);
}

static const char *const kWorkCounts[] = {"steps", "read", "search", "execute", "fetch", "edit", "other", "message"};

// A work row's counts from its log (after a split), and its caption.
static void recount(ChatModel::Item &w) {
    for (const char *k : kWorkCounts)
        w.meta.remove(k);
    int steps = 0;
    for (const QVariant &v : logOf(w)) {
        const QString cat = v.toMap().value("cat").toString();
        if (cat.isEmpty())
            continue;
        w.meta[cat] = w.meta.value(cat).toInt() + 1;
        ++steps;
    }
    w.meta["steps"] = steps;
    recaption(w);
}

// What follows the agent's newest text decides its place: the agent's own stored call after
// it (fold) makes it the narration of the work row; anything else keeps it a message. A text
// still streaming is never folded (it isn't stored yet: nothing has followed it in history).
void ChatModel::decideText(bool fold, bool live) {
    const int row = m_text;
    if (row >= 0 && row < m_items.size() && m_items[row].pending)
        return;
    m_text = -1;
    if (fold && row >= 0 && row < m_items.size() && m_items[row].kind == "assistant" && narration(m_items[row].text))
        m_lastNote = foldText(row, live);
}

// A provisional fold (a call's progress) that no stored call confirmed: the text a message
// again, undecided, as history has it (joining the run it joined).
void ChatModel::undoProvisional(bool live) {
    if (m_prov < 0)
        return;
    const int n = m_prov;
    m_prov = -1;
    bool joined = false;
    const int row = unfoldNote(n, live, &joined);
    if (row >= 0) {
        m_text = row;
        m_textJoins = joined;
    }
}

// The agent's text that the runner never stored, though it has moved on (a step, thinking,
// another text: it stores its text before any of them), won't come: it stays a message. Live
// only (history has no unstored text); tidy only (the debug view decides nothing).
void ChatModel::dropDeadText(const QString &except, bool live) {
    for (auto it = m_held.begin(); it != m_held.end();) // (white space alone: the runner stores none)
        it = it.key() == except ? std::next(it) : m_held.erase(it);
    if (!live || !m_tidy)
        return;
    for (int r = m_items.size() - 1; r >= 0; --r) { // (newest first; it may be behind rows stored after a Stop)
        Item &t = m_items[r];
        if (!t.pending || t.kind != "assistant" || t.key == except)
            continue;
        t.pending = false;
        t.streaming = false;
        update(r, live);
        if (m_text == r)
            m_text = -1; // (a message)
    }
}

// The turn ended (or a new one began), by a stored event. Its last text is its answer, and
// stays: unless it's a short line right after the chat's own question or report ("Asked — the
// question is above…", "Task complete — reported."), which shows as a dim line under that card
// (meta "said_after"; not into a work row: the ask's step comes before its card live and after
// it from history). A text not stored yet is stored after this event: it is left to the next
// one. Then the turn's last line of narration, when nothing the agent said follows it (no
// stored message, not its own question or report), is its answer: a message again.
// Returns whether a row changed.
bool ChatModel::settleTurn(bool live) {
    bool changed = m_prov >= 0;
    undoProvisional(live);
    const int row = m_text;
    const bool unstored = row >= 0 && row < m_items.size() && m_items[row].pending;
    if (!unstored) {
        m_text = -1;
        const bool brief = m_tidy && row > 0 && row < m_items.size() && m_items[row].kind == "assistant" && narration(m_items[row].text);
        int card = brief && !m_said.isEmpty() ? m_index.value(m_said, -1) : -1;
        // only right after the card: between them at most the ask's own step and thinking, in
        // whichever order the ask's step came (the report's call makes no row: applyWork)
        for (int r = card + 1; card >= 0 && r < row; ++r) {
            bool onlyAsk = m_items[r].kind == "work";
            for (const QVariant &v : logOf(m_items[r]))
                onlyAsk = onlyAsk && v.toMap().value("tool").toString().startsWith(QLatin1String("switchboard_ask_user"));
            if (!onlyAsk)
                card = -1;
        }
        if (card >= 0 && card < row) {
            m_items[card].meta.insert("said_after", m_items[row].text);
            update(card, live);
            removeRow(row, live);
            changed = true;
        }
    }
    if (m_lastNote >= 0) { // (the chat's own question or report after it is its outcome too)
        const int at = findNote(m_lastNote);
        const int said = m_said.isEmpty() ? -1 : m_index.value(m_said, -1);
        bool answered = false;
        for (int r = at + 1; at >= 0 && r < m_items.size() && !answered; ++r)
            answered = (m_items[r].kind == "assistant" && !m_items[r].pending) || r == said;
        if (at >= 0 && !answered)
            changed |= unfoldNote(m_lastNote, live) >= 0;
    }
    m_said.clear();
    m_lastNote = -1;
    m_held.clear();
    return changed;
}

// Adds the counts, time span, keys and log of a work row (src) to another (dst).
static void mergeWork(ChatModel::Item &dst, const ChatModel::Item &src) {
    for (const char *k : kWorkCounts)
        if (src.meta.value(k).toInt() > 0)
            dst.meta[k] = dst.meta.value(k).toInt() + src.meta.value(k).toInt();
    stamp(dst, src.meta.value("start").toLongLong());
    stamp(dst, src.meta.value("end").toLongLong());
    for (const char *k : {"stage", "subject", "thinking"})
        if (src.meta.contains(k))
            dst.meta[k] = src.meta.value(k);
    if (src.meta.contains("log")) {
        QVariantList log = dst.meta.take("log").toList();
        log += src.meta.value("log").toList();
        dst.meta.insert("log", log);
    }
    if (src.meta.value("open").toBool())
        dst.meta["open"] = true;
    dst.aliases += src.aliases;
}

// An opened work row whose first step or line changed (workId) stays open under its new key.
void ChatModel::rekey(const Item &w, const QString &was) {
    if (!w.meta.value("open").toBool())
        return;
    const QString now = workId(w);
    if (now == was)
        return;
    m_open.remove(was);
    if (!now.isEmpty())
        m_open.insert(now);
}

// The text at row becomes narration: in the turn's work row before it (opened again), in the
// row of thinking or calls that came after it, or in a work row it turns into. Its line keeps
// what makes it a message again (unfoldNote: "joined", and that run's end then); its message
// id no longer finds it (a later text with the same id is a new row).
int ChatModel::foldText(int row, bool live) {
    const Item t = m_items.at(row);
    const int n = ++m_notes;
    const bool joins = m_textJoins && row > 0 && m_items[row - 1].kind == "work";
    const bool next = row + 1 < m_items.size() && m_items[row + 1].kind == "work";
    QVariantMap note{{"note", t.text}, {"key", t.key}, {"n", n}, {"ts", t.ts}, {"origin", t.origin}};
    if (joins) {
        note.insert("joined", true);
        note.insert("joinedEnd", m_items[row - 1].meta.value("end"));
    }
    m_pendingRows.remove(row);
    if (joins) {
        Item &w = m_items[row - 1];
        const QString was = workId(w);
        addLog(w, note);
        w.status.clear(); // the run goes on
        if (next) { // (thinking, or a call that decided nothing, came after the text)
            mergeWork(w, m_items[row + 1]);
            recaption(w);
        } else { // (the newest line: no need to read the whole log)
            w.meta["notes"] = w.meta.value("notes").toInt() + 1;
            w.meta["caption"] = captionOf(t.text);
        }
        rekey(w, was);
        if (next)
            removeRow(row + 1, live);
        removeRow(row, live);
        if (next)
            indexRow(row - 1); // (the keys it took from the row after the text)
        update(row - 1, live);
    } else if (next) {
        Item &w = m_items[row + 1];
        const QString was = workId(w);
        QVariantList log = w.meta.take("log").toList();
        log.prepend(note);
        w.meta.insert("log", log);
        if (w.meta.value("notes").toInt() == 0)
            w.meta["caption"] = captionOf(t.text);
        w.meta["notes"] = w.meta.value("notes").toInt() + 1;
        rekey(w, was);
        removeRow(row, live);
        update(row, live);
    } else { // the row itself becomes the work row, the text its first line
        Item &w = m_items[row];
        if (!w.key.isEmpty() && m_index.value("assistant:" + w.key, -1) == row)
            m_index.remove("assistant:" + w.key);
        w.kind = "work";
        w.key.clear();
        w.text.clear();
        w.title.clear();
        w.detail.clear();
        w.status.clear();
        w.streaming = false;
        w.pending = false;
        w.meta = {{"start", 0}, {"end", 0}, {"steps", 0}, {"log", QVariantList{note}}};
        recaption(w);
        update(row, live);
    }
    if (live)
        updateTail();
    return n;
}

int ChatModel::findNote(int n, int *at) const {
    for (int r = m_items.size() - 1; n >= 0 && r >= 0; --r) {
        if (m_items[r].kind != "work")
            continue;
        const QVariantList log = m_items[r].meta.value("log").toList();
        for (int i = 0; i < log.size(); ++i)
            if (log[i].toMap().value("n").toInt() == n) {
                if (at)
                    *at = i;
                return r;
            }
    }
    return -1;
}

// A note a message again, where it was: its work row splits into the run before it (a done
// row: its steps, or the thinking it joined), the message, and the steps after it (the rest of
// the run). An opened row stays open in its parts. Returns the message's row; joined: it had
// joined the run before it.
int ChatModel::unfoldNote(int n, bool live, bool *joined) {
    int at = -1;
    const int r = findNote(n, &at);
    if (r < 0)
        return -1;
    const Item w = m_items.at(r);
    const QVariantList log = w.meta.value("log").toList();
    const QVariantMap note = log.at(at).toMap();
    const QVariantList before = log.mid(0, at), after = log.mid(at + 1);
    const bool open = w.meta.value("open").toBool();
    if (joined)
        *joined = note.value("joined").toBool();
    auto ids = [](const QVariantList &part) {
        QSet<QString> out;
        for (const QVariant &v : part)
            if (!v.toMap().value("id").toString().isEmpty())
                out.insert("tool:" + v.toMap().value("id").toString());
        return out;
    };
    auto span = [](const QVariantList &part, bool last) {
        qint64 t = 0;
        for (const QVariant &v : part) {
            const qint64 s = v.toMap().value("ts").toLongLong();
            if (s > 0 && (t == 0 || (last ? s > t : s < t)))
                t = s;
        }
        return t;
    };
    const QSet<QString> beforeIds = ids(before);
    if (open)
        m_open.remove(workId(w));
    QList<Item> parts;
    if (!before.isEmpty() || note.value("joined").toBool()) {
        Item a;
        a.kind = "work";
        a.status = "done";
        a.ts = w.ts;
        a.origin = w.origin;
        const qint64 end = note.value("joinedEnd").toLongLong() > 0 ? note.value("joinedEnd").toLongLong() : span(before, true);
        a.meta = {{"start", w.meta.value("start")}, {"end", end > 0 ? end : w.meta.value("start").toLongLong()}, {"log", before}};
        for (const QString &al : w.aliases)
            if (beforeIds.contains(al))
                a.aliases << al;
        recount(a);
        if (open && !before.isEmpty()) {
            a.meta["open"] = true;
            rekey(a, QString());
        }
        parts << a;
    }
    Item t;
    t.kind = "assistant";
    t.key = note.value("key").toString();
    t.text = note.value("note").toString();
    t.ts = note.value("ts").toLongLong();
    t.origin = note.value("origin").toLongLong();
    parts << t;
    const bool rest = !after.isEmpty() || w.meta.value("thinking").toBool();
    if (rest) {
        Item b = w;
        b.aliases.clear();
        for (const QString &al : w.aliases)
            if (!beforeIds.contains(al))
                b.aliases << al;
        const qint64 start = span(after, false);
        b.meta["start"] = start > 0 ? start : w.meta.value("end").toLongLong();
        b.meta["log"] = after;
        b.meta.remove("open");
        recount(b);
        if (open && !after.isEmpty()) {
            b.meta["open"] = true;
            rekey(b, QString());
        }
        parts << b;
    }
    removeRow(r, live);
    for (int i = 0; i < parts.size(); ++i)
        insertAt(r + i, parts[i], live);
    if (live)
        updateTail();
    return r + (parts.size() > 1 && parts.first().kind == "work" ? 1 : 0);
}

bool ChatModel::applyWork(const QString &type, const QVariantMap &p, qint64 ts, bool live) {
    if (type == "agent_message") { // a message between agents: counted, and the newest step while it's last
        const int row = openWorkRow(ts, live);
        Item &w = m_items[row];
        w.meta["message"] = w.meta.value("message").toInt() + 1;
        w.meta["steps"] = w.meta.value("steps").toInt() + 1;
        const QString said = p.value("kind").toString() == "report" ? tr("Hearing back from an agent") : tr("Messaging between agents");
        addLog(w, {{"stage", said}, {"cat", "message"}, {"ts", ts}});
        if (w.status != "done") {
            w.meta["stage"] = said;
            w.meta["subject"] = QString();
            w.meta["thinking"] = false;
        }
        stamp(w, ts);
        update(row, live);
        return true;
    }
    if (type == "tool_progress" || type == "tool_call") {
        const QString id = p.value("id").toString(), kind = p.value("kind").toString(), title = p.value("title").toString();
        int row = find("tool", id);
        // the chat's report is a card of its own, not a step: its call makes and joins no row
        // (live it comes before the card, from history after it)
        if (row < 0 && switchboardTool(kind, title) && title.startsWith(QLatin1String("switchboard_report")))
            return false;
        if (row < 0) {
            row = openWorkRow(ts, live);
            Item &w = m_items[row];
            if (!id.isEmpty()) {
                w.aliases << "tool:" + id;
                m_index.insert("tool:" + id, row);
            }
            // (sending a message or a report is counted by its agent_message, once)
            const bool messaging = switchboardTool(kind, title) &&
                (title.startsWith(QLatin1String("switchboard_send_message")) || title.startsWith(QLatin1String("switchboard_report")));
            if (!messaging) {
                const QString cat = category(kind);
                w.meta[cat] = w.meta.value(cat).toInt() + 1;
                w.meta["steps"] = w.meta.value("steps").toInt() + 1;
                addLog(w, {{"id", id}, {"cat", cat}, {"stage", stage(kind, title, p.value("input").toString())},
                           {"subject", subject(kind, title, p.value("input").toString())},
                           {"tool", switchboardTool(kind, title) ? title.trimmed() : QString()}, {"ts", ts}});
            }
        } else if (!id.isEmpty() && m_items[row].meta.contains("log")) { // the step says more of itself (a command's title replaces "bash")
            Item &w = m_items[row];
            const QString was = type == "tool_call" ? workId(w) : QString();
            QVariantList log = w.meta.take("log").toList();
            for (qsizetype i = log.size() - 1; i >= 0; --i) {
                QVariantMap step = log.at(i).toMap();
                if (step.value("id").toString() != id)
                    continue;
                step["stage"] = stage(kind, title, p.value("input").toString());
                step["subject"] = subject(kind, title, p.value("input").toString());
                if (type == "tool_call") { // stored now: in the log where history has it, after what was stored meanwhile
                    log.removeAt(i);
                    log.append(step);
                } else {
                    log[i] = step;
                }
                break;
            }
            w.meta.insert("log", log);
            if (type == "tool_call")
                rekey(w, was);
        }
        Item &w = m_items[row];
        if (row == m_items.size() - 1 && w.status != "done") { // the row shows the newest step
            w.meta["stage"] = stage(kind, title, p.value("input").toString());
            w.meta["subject"] = subject(kind, title, p.value("input").toString());
            w.meta["thinking"] = false;
        }
        stamp(w, ts);
        update(row, live);
        return true;
    }
    // reasoning: only that it is thinking is shown, never the text
    const QString alias = "reasoning:" + p.value("message_id").toString();
    int row = m_index.value(alias, -1);
    if (type == "reasoning" && row >= 0 && row < m_items.size() && m_items[row].kind == "work"
        && (row != m_items.size() - 1 || m_items[row].status == "done")) {
        // The stored record of thinking this row showed live, come after what followed it: a
        // server that stores a step's reasoning at the step's end (Operator) sends it after the
        // text that streamed meanwhile. It is that row's still, never a new one after the answer.
        if (m_items[row].meta.value("thinking").toBool()) {
            m_items[row].meta["thinking"] = false;
            update(row, live);
        }
        return true;
    }
    if (row < 0 || row != m_items.size() - 1 || m_items[row].status == "done") {
        row = openWorkRow(ts, live);
        Item &w = m_items[row];
        if (!w.aliases.contains(alias))
            w.aliases << alias;
        m_index.insert(alias, row);
    }
    Item &w = m_items[row];
    const bool thinking = type == "reasoning_delta";
    if (!thinking || w.meta.value("start").toLongLong() <= 0)
        stamp(w, ts);
    if (w.meta.value("thinking").toBool() == thinking && thinking)
        return true; // still thinking: nothing new to show
    w.meta["thinking"] = thinking;
    if (thinking) {
        w.meta["stage"] = tr("Thinking");
        w.meta["subject"] = QString();
    }
    update(row, live);
    return true;
}

// Pictures and videos shown as media in the chat (the same sets as Ui.qml's isImage and
// isVideo): only these group. A document or file chip is a row of its own and breaks a run.
// The mime is matched however it is cased, as Android's Blobs match it.
static bool tileableMedia(const QString &mime) {
    const QString m = mime.split(';').first().trimmed().toLower();
    static const QStringList kinds = {"image/png", "image/jpeg", "image/gif", "image/webp", "image/bmp",
                                      "video/mp4", "video/webm", "video/quicktime", "video/x-matroska"};
    return kinds.contains(m);
}

// A media event as one of a group's tiles: the fields the tile and the viewer read.
static QVariantMap mediaFile(const QVariantMap &p) {
    QVariantMap file{{"sha", p.value("sha").toString()}, {"name", p.value("name").toString()},
                    {"mime", p.value("mime").toString()}, {"size", p.value("size")},
                    {"caption", p.value("caption").toString()}, {"w", p.value("w")}, {"h", p.value("h")}};
    for (const char *k : {"path", "poster"}) // (a video: its poster; where the agent has the file)
        if (p.contains(k))
            file.insert(k, p.value(k));
    return file;
}

bool ChatModel::applyInto(const QVariantMap &e, bool live) {
    const qint64 id = e.value("id").toLongLong();
    if (id > 0) {
        if (id <= m_maxId)
            return false; // already shown
        m_maxId = id;
    }
    m_origin = qMax<qint64>(id, 0);
    const QString type = e.value("type").toString();
    const QVariantMap p = e.value("payload").toMap();
    qint64 ts = e.value("ts").toLongLong();
    if (ts <= 0 && live) // streamed progress carries no time of its own
        ts = QDateTime::currentMSecsSinceEpoch();
    auto text = [&](const char *k) { return p.value(k).toString(); };

    // The runner closes its text before a step, thinking or another text: a text of the agent's
    // still not stored then never will be (blank: the runner stores none).
    // (not for the stored record of thinking shown already, which Operator's server sends after
    // the text that followed it: that text is alive, and still undecided)
    const bool lateThought = type == "reasoning" && m_index.contains("reasoning:" + text("message_id"));
    if (lateThought)
        ;
    else if (type == "tool_progress" || type == "tool_call" || type == "reasoning_delta" || type == "reasoning")
        dropDeadText(QString(), live);
    else if (type == "assistant_delta" || type == "assistant_text")
        dropDeadText(text("message_id"), live);

    if (m_tidy && (type == "tool_progress" || type == "tool_call" || type == "reasoning_delta" || type == "reasoning")) {
        // The agent's own stored call after its text makes that text its narration. Live, a new
        // call's progress folds it already, for now: its stored call confirms it, a stored row
        // or the turn's end coming first undoes it (append, settleTurn). Thinking decides nothing;
        // nor does a call that may make a row of its own (that row, or the next call, does).
        const bool plain = type.startsWith(QLatin1String("tool_")) && !mayMakeRow(text("kind"), text("title"));
        if (plain && type == "tool_call") {
            if (m_prov >= 0) { // confirmed
                m_lastNote = m_prov;
                m_prov = -1;
            } else if (m_text >= 0) {
                decideText(true, live);
            }
        } else if (plain && m_text >= 0 && m_prov < 0 && find("tool", text("id")) < 0) {
            const int row = m_text;
            if (m_items[row].kind == "assistant" && !m_items[row].pending && narration(m_items[row].text)) {
                m_text = -1;
                m_prov = foldText(row, live);
            }
        }
        // a live run is timed by this computer's clock alone, so the server's can't skew it
        return applyWork(type, p, live ? QDateTime::currentMSecsSinceEpoch() : ts, live);
    }
    // the chat's own report: a card in both views (what it told its coordinator), which keeps
    // the text before it a message (it often carries the substance)
    const bool ownReport = type == "agent_message" && text("kind") == "report" && !text("from").isEmpty()
        && text("from") == e.value("thread_id").toString();
    if (m_tidy && type == "agent_message" && text("kind") != "task" && !ownReport) {
        // other agents' back-and-forth is a step of the run, not a card (the debug view shows
        // each); it isn't the agent's own step, so it decides nothing about the text before it
        // (the server stamps it, between the agent's events). A helper's task stays a card in its
        // own chat: what it was asked
        return applyWork(type, p, live ? QDateTime::currentMSecsSinceEpoch() : ts, live);
    }
    // the bubbles still queued: a newer server lists them on a turn's start and every status
    // (an app that missed an interjected is set right); an older one, a turn that took mail
    // took them all
    if (live && (type == "run_started" || type == "status") && p.contains("queued"))
        setQueued(p.value("queued").toList());
    else if (live && type == "run_started" && !p.value("mail_ids").toList().isEmpty())
        setQueued({});
    if (type == "run_started" || type == "run_finished" || (type == "status" && text("status") != "running" && text("status") != "starting")) {
        const int rows = m_items.size();
        const bool settled = settleTurn(live); // (the turn's last text is its answer)
        if (type != "status") { // (the runner stores a text before its turn ends: one still unstored died with it)
            if (m_text >= 0 && m_text < m_items.size() && m_items[m_text].pending)
                m_text = -1; // (a message, decided)
            for (Item &it : m_items)
                it.pending = false;
        }
        const bool open = m_tailWorking;
        closeWork(live);
        // Operator's turns end with a reason (switchboard-core: docs/site/reference/operator.md):
        // one that isn't the turn's own end says so in a line (a chat's run_finished has none)
        if (type == "run_finished" && !text("reason").isEmpty()) {
            const QString reason = text("reason"), why = oneLine(text("note"), 300);
            QString line = reason == "stopped" ? tr("Stopped")
                         : reason == "cap"     ? (why.isEmpty() ? tr("Stopped at a limit") : why) // (the server says which)
                         : reason == "restart" ? tr("Stopped: the server restarted")
                         : reason == "error"   ? tr("Stopped by an error") : QString();
            if (!line.isEmpty()) {
                if (!why.isEmpty() && reason != "cap")
                    line += QStringLiteral(" · ") + why;
                Item note;
                note.kind = "system";
                note.ts = ts;
                note.title = line;
                note.meta = {{"icon", reason == "stopped" ? "stop" : "warning"}, {"wrap", true}};
                append(std::move(note), live);
            }
        }
        return open || settled || m_items.size() != rows;
    }

    if (type == "assistant_delta" || type == "reasoning_delta") {
        const QString kind = type == "assistant_delta" ? "assistant" : "reasoning";
        const QString key = text("message_id");
        const int row = find(kind, key);
        if (row >= 0) {
            m_items[row].text += text("text");
            m_items[row].streaming = true;
            if (live) {
                m_pendingRows.insert(row);
                if (!m_flush.isActive())
                    m_flush.start();
            }
        } else if (kind == "assistant" && (m_held.value(key) + text("text")).trimmed().isEmpty()) {
            // white space alone makes no row (the runner stores no blank text): it is held until
            // the text says something, and dropped when the runner moves on
            m_held[key] += text("text");
            return false;
        } else {
            Item it{kind, key, m_held.take(key) + text("text")};
            it.streaming = true;
            it.pending = kind == "assistant"; // (until its stored version comes)
            it.ts = ts;
            append(std::move(it), live);
        }
        return true;
    }
    if (type == "assistant_text" || type == "reasoning") {
        const QString kind = type == "assistant_text" ? "assistant" : "reasoning";
        const QString key = text("message_id");
        if (kind == "assistant")
            m_held.remove(key);
        const int row = find(kind, key);
        if (kind == "assistant" && (m_summaries.contains(summaryKey(text("text"))) || looksLikeSummary(text("text")))) { // a compaction's summary
            if (row >= 0)
                removeRow(row, live);
            if (m_summaries.contains(summaryKey(text("text"))))
                return true; // its compaction row is there already
            for (int r = m_items.size() - 1; r >= 0 && r >= m_items.size() - 6; --r)
                if (m_items[r].kind == "compaction") { // the gateway's, with another capture of it
                    if (m_items[r].detail.isEmpty()) {
                        m_items[r].detail = text("text").trimmed();
                        update(r, live);
                    }
                    return true;
                }
            Item it{"compaction", "sum:" + key, compactionStats(0, 0, text("text"))}; // (the gateway's event may follow)
            it.title = tr("Context compacted");
            it.detail = text("text").trimmed();
            it.ts = ts;
            append(std::move(it), live);
            return true;
        }
        if (row >= 0 && m_tidy && kind == "assistant" && m_items[row].pending && row < m_items.size() - 1) {
            // Stored now, after rows stored while it waited (the chat was stopped mid-line, then
            // something came): history has it after them, undecided
            Item t = m_items.at(row);
            removeRow(row, live);
            t.text = text("text");
            t.streaming = false;
            t.pending = false;
            t.ts = ts;
            append(std::move(t), live); // (its event: origin)
        } else if (row >= 0) {
            m_pendingRows.remove(row);
            m_items[row].text = text("text");
            m_items[row].streaming = false;
            m_items[row].pending = false;
            if (m_origin > 0) // (its stored event, as history has it)
                m_items[row].origin = m_origin;
            update(row, live);
        } else {
            Item it{kind, key, text("text")};
            it.ts = ts;
            append(std::move(it), live);
        }
        return true;
    }
    if (type == "tool_progress" || type == "tool_call") {
        const QString key = text("id");
        const int row = find("tool", key);
        Item it{"tool", key, {}, text("title"), type == "tool_call" ? text("status") : "running", text("output")};
        it.ts = ts;
        it.meta = {{"toolKind", text("kind")}, {"input", text("input")}};
        if (row >= 0) {
            Item &cur = m_items[row];
            if (!it.title.isEmpty())
                cur.title = it.title;
            cur.status = it.status;
            if (!it.detail.isEmpty())
                cur.detail = it.detail;
            cur.meta = it.meta;
            update(row, live);
        } else {
            append(std::move(it), live);
        }
        return true;
    }
    if (type == "interjected") { // (live only) the busy agent got your messages with a tool result:
        // your newest bubbles not marked yet say so, in both views (other agents' messages have
        // rows of their own); no row of its own, so a run of steps stays one line. The server
        // names their events (events); an older one only counts them (kinds).
        if (p.contains("events")) {
            bool marked = false;
            for (const auto &v : p.value("events").toList()) {
                const qint64 ev = v.toLongLong();
                m_queued.remove(ev);
                const int r = rowOf(ev);
                if (r < 0 || m_items[r].kind != "user")
                    continue;
                m_items[r].meta.remove("queued");
                m_items[r].meta.insert("delivered", true);
                update(r, live);
                marked = true;
            }
            syncDeferred(live);
            return marked;
        }
        int mine = 0;
        for (const auto &k : p.value("kinds").toList())
            mine += k.toString() == "user";
        bool marked = false;
        for (int r = m_items.size() - 1; r >= 0 && mine > 0; --r) {
            if (m_items[r].kind != "user" || m_items[r].meta.value("delivered").toBool())
                continue;
            m_items[r].meta.insert("delivered", true);
            m_items[r].meta.remove("queued");
            update(r, live);
            --mine;
            marked = true;
        }
        return marked;
    }
    Item it;
    it.ts = ts;
    if (type == "user_message") {
        it.kind = "user";
        it.text = text("text");
        if (p.contains("attachments")) { // [{sha, name, mime, size, preview}], shown with the bubble
            QVariantList files = p.value("attachments").toList();
            for (auto &f : files)
                f = withPreview(f.toMap());
            it.meta = QVariantMap{{"attachments", files}};
        }
        for (const char *k : {"review", "reply_to"}) // a code review, or a reply on one of its comments (ReviewCard)
            if (p.contains(k))
                it.meta.insert(k, p.value(k));
        if (live && p.value("queued").toBool()) // sent while the agent works: it waits for the current step
            m_queued.insert(id);
        if (m_queued.contains(id))
            it.meta.insert("queued", true);
        if (!text("skill").isEmpty()) // "/name …": the server added the skill's instructions
            it.meta.insert("skill", text("skill"));
        if (!p.value("mentions").toList().isEmpty()) // [{model_id, text, label, provider_id, provider}]: its @model tokens
            it.meta.insert("mentions", p.value("mentions"));
        if (text("via") == QLatin1String("operator")) // Operator proposed it and the user approved its card: a note under the bubble
            it.meta.insert("via", QStringLiteral("operator"));
        if (!text("chat").isEmpty()) // (Operator) the chat it was asked about: a link above the bubble
            it.meta.insert("chat", text("chat"));
    } else if (type == "review_reply") { // the agent answered a review comment (ReviewCard)
        it.kind = "reviewreply";
        it.key = text("reply");
        it.text = text("text");
        it.meta = p;
    } else if (type == "agent_message") {
        it.kind = "agent";
        it.text = text("text");
        it.title = text("from") + QStringLiteral(" → ") + text("to");
        it.status = text("kind");
        it.meta = p;
        if (ownReport) { // (a short line right after it, as the turn ends, goes under the card)
            it.key = "report" + QString::number(id > 0 ? id : m_items.size());
            m_said = "agent:" + it.key;
        }
    } else if (type == "subagent_started") { // a live card: the helper's state and progress
        it.kind = "helper";
        it.key = text("child");
        it.title = text("title").isEmpty() ? text("role") : text("title");
        it.detail = oneLine(text("task"), 400);
        it.meta = {{"thread", text("child")}, {"role", text("role")}, {"model", text("model")}, {"price", text("price")}};
        const QVariantMap grant = p.value("grant").toMap(); // the user's permission, passed on
        if (grant.value("push").toBool() || grant.value("pr").toBool())
            it.meta.insert("grant", grant.value("pr").toBool() ? (grant.value("push").toBool() ? "push, PR" : "PR") : "push");
    } else if (type == "subagent_finished") {
        const int row = find("helper", text("child"));
        if (row >= 0) {
            m_items[row].status = "reported";
            update(row, live);
            return true;
        }
        it.kind = "system";
        it.title = tr("Agent reported back: %1").arg(text("title").isEmpty() ? text("role") : text("title"));
        it.meta = {{"thread", text("child")}, {"icon", "done"}};
    } else if (type == "chat_done") { // on the helper's card in its parent; a line in its own chat
        const int row = find("helper", text("chat"));
        if (row >= 0) {
            m_items[row].status = "done";
            update(row, live);
            return true;
        }
        it.kind = "system";
        it.title = text("by") == "user" ? tr("Marked done by you: the container and its files were freed")
                                        : tr("Marked done: the container and its files were freed");
        it.meta = {{"icon", "done"}};
    } else if (type == "consult") { // a consult agent this chat asked (@model): one live card, its state on it
        const QString child = text("child");
        const int row = find("consult", child);
        QVariantMap meta = row >= 0 ? m_items[row].meta : QVariantMap{{"thread", child}};
        for (const char *k : {"model", "label", "stage", "verdict", "handover", "why", "outcome", "edited", "ran", "left"}) // (left < 0: its end not confirmed yet; a later event confirms it)
            if (p.contains(k))
                meta.insert(k, p.value(k));
        const QString state = text("state"); // handover, working, reported, ended (outcome: finished, failed, cancelled)
        if (row >= 0) {
            m_items[row].meta = meta;
            if (!text("title").isEmpty())
                m_items[row].title = text("title");
            m_items[row].status = state;
            update(row, live);
            return true;
        }
        it.kind = "consult";
        it.key = child;
        it.title = text("title");
        it.status = state;
        it.meta = meta;
    } else if (type == "consult_ack") { // the chat acted on its consult's report
        const int row = find("consult", text("child"));
        if (row < 0)
            return false;
        m_items[row].meta.insert("ack", text("outcome"));
        m_items[row].meta.insert("ackNote", text("note"));
        update(row, live);
        return true;
    } else if (type == "consult_changes") { // (its card has them, from the "ended" event)
        return false;
    } else if (type == "consult_freed") { // in the consult's own chat: it ended, everything of it freed
        it.kind = "system";
        const QString why = text("why");
        const bool unconfirmed = p.value("left").toInt() < 0; // (its host's runner didn't confirm it: Switchboard keeps trying)
        if (p.value("confirmed").toBool()) {
            it.title = tr("Confirmed: the consult's runner, processes and files were freed.");
        } else if (unconfirmed) {
            it.title = why.isEmpty() || text("outcome") == "finished"
                ? tr("Consult ended. Switchboard couldn't confirm yet that its runner and processes stopped, and keeps trying. This chat is read-only now.")
                : tr("Consult ended (%1). Switchboard couldn't confirm yet that its runner and processes stopped, and keeps trying. This chat is read-only now.").arg(why);
        } else {
            it.title = text("outcome") == "finished" ? tr("Consult ended after its report: its runner, processes and files were freed. This chat is read-only now.")
                     : why.isEmpty() ? tr("Consult ended: its runner, processes and files were freed. This chat is read-only now.")
                                     : tr("Consult ended (%1): its runner, processes and files were freed. This chat is read-only now.").arg(why);
        }
        it.meta = {{"icon", unconfirmed ? "warning" : "done"}, {"named", true}}; // (the reason can hold a model's id)
    } else if (type == "relayed") { // (older servers: the coordinator hears what the user tells a helper; not news to the user)
        return false;
    } else if (type == "memory_write") {
        it.kind = "system";
        it.title = tr("Saved to memory: %1").arg(text("path"));
        it.detail = text("reason");
        it.meta = {{"icon", "memory"}};
    } else if (type == "memory_tidied") { // the memory tidy's result: links to its chat, can be undone
        it.kind = "memoryTidy";
        it.key = text("after");
        it.title = tidyLine(p);
        it.detail = text("diff"); // what changed, as git shows it (the tidy's own report is meta.summary)
        it.status = p.value("commits").toList().isEmpty() ? "empty" : "done";
        it.meta = p;
    } else if (type == "memory_reverted") { // its line shows it was undone
        const QVariant first = p.value("commits").toList().value(0);
        for (int r = m_items.size() - 1; r >= 0; --r)
            if (m_items[r].kind == "memoryTidy" && m_items[r].meta.value("commits").toList().value(0) == first) {
                m_items[r].status = "reverted";
                update(r, live);
                return true;
            }
        it.kind = "system";
        it.title = tr("Memory changes reverted");
        it.meta = {{"icon", "memory"}};
    } else if (type == "skill_saved") {
        it.kind = "system";
        it.title = text("action") == "created" ? tr("Skill added: /%1").arg(text("name")) : tr("Skill updated: /%1").arg(text("name"));
        it.detail = text("description");
        it.meta = {{"icon", "skill"}};
    } else if (type == "skill_deleted") {
        it.kind = "system";
        it.title = tr("Skill deleted: /%1").arg(text("name"));
        it.meta = {{"icon", "skill"}};
    } else if (type == "timer") { // the agent asked to be woken later (the header's chip lists the live ones)
        const QString action = text("action");
        const QVariantMap tm = p.value("timer").toMap();
        // the agent's own words, quoted, as plain text (the line is never markdown)
        const QString note = QStringLiteral("«") + oneLine(tm.value("note").toString(), 300) + QStringLiteral("»");
        it.kind = "system";
        it.meta = {{"icon", "timer"}};
        if (action == "set") { // when it fires, as set: from the event's time, the same live and from history
            it.title = tr("Timer set: %1").arg(timerNext(tm, ts));
            if (tm.value("every_s").toLongLong() > 0)
                it.title += tr(", then every %1").arg(timeSpan(tm.value("every_s").toLongLong() * 1000));
            it.detail = note;
        } else if (action == "fired") {
            it.title = tr("Timer fired");
            it.detail = note;
        } else if (action == "cancelled") {
            const QString by = text("by");
            it.title = by == "user" ? tr("You cancelled a timer") : by == "stop" ? tr("Timer cancelled: chat stopped") : tr("Timer cancelled");
        } else { // ended (its last fire, or its chat finished): nothing to say
            return false;
        }
    } else if (type == "artifact") {
        it.kind = "artifact";
        it.key = text("id");
        it.title = text("title");
        it.status = text("action");
        it.meta = p;
        const int row = find("artifact", it.key);
        if (row >= 0) { // one card per artifact; it shows the latest version
            m_items[row].title = it.title;
            m_items[row].status = it.status;
            m_items[row].meta = p;
            update(row, live);
            return true;
        }
    } else if (type == "artifacts_deleted") { // an agent deleted artifacts (the user asked it to)
        const QVariantList ids = p.value("ids").toList();
        QStringList titles;
        for (const auto &t : p.value("titles").toList())
            titles << t.toString();
        it.kind = "system";
        it.title = ids.size() == 1 ? tr("Deleted an artifact") : tr("Deleted %1 artifacts").arg(ids.size());
        if (!text("reason").isEmpty())
            it.title += QStringLiteral(": ") + oneLine(text("reason"), 120);
        it.detail = oneLine(titles.join(QStringLiteral(", ")), 160);
        it.meta = {{"icon", "delete"}, {"ids", ids}};
        for (const auto &id : ids) { // their cards stay, marked deleted
            const int row = find("artifact", id.toString());
            if (row >= 0) {
                m_items[row].status = "deleted";
                update(row, live);
            }
        }
    } else if (type == "media" && !text("from").isEmpty()) {
        // a helper's file, shown in the main chat too: one row per run of files from the same
        // helper, attributed to it (adjacent rows only: a streamed step between two files splits
        // them live, which a reload may merge)
        QVariantMap file{{"sha", text("sha")}, {"name", text("name")}, {"mime", text("mime")},
                         {"size", p.value("size")}, {"caption", text("caption")},
                         {"w", p.value("w")}, {"h", p.value("h")}}; // (an image's size: its room before it loads)
        for (const char *k : {"preview", "path", "poster"}) // (a document: its pages, and where the agent has it; a video: its poster)
            if (p.contains(k))
                file.insert(k, p.value(k));
        file.insert("from", text("from"));
        file = withPreview(file);
        // (the newest stored row: a text still unstored comes after it, append)
        const int newest = m_items.size() - (live && streamingTail() ? 2 : 1);
        if (newest >= 0 && m_items[newest].kind == "helperMedia" && m_items[newest].meta.value("from") == text("from")) {
            const int row = newest;
            QVariantList files = m_items[row].meta.value("items").toList();
            files.append(file);
            m_items[row].meta.insert("items", files);
            update(row, live);
            return true;
        }
        it.kind = "helperMedia";
        it.title = text("title").isEmpty() ? text("role") : text("title");
        it.meta = {{"from", text("from")}, {"role", text("role")}, {"title", text("title")}, {"items", QVariantList{file}}};
    } else if (type == "advice") { // the agent consulted the advisor: what it asked, what it was told
        it.kind = "advice";
        it.title = text("question");
        it.text = text("advice");
        it.meta = p;
    } else if (type == "media") {
        // A run of the agent's pictures and videos (two or more, nothing between) is one
        // grouped block of tiles (meta "items", the events' fields each); a document or file
        // chip is a row of its own and breaks a run. (The same merge the helper's files do:
        // the newest stored row, a streamed text coming after it.)
        const int newest = m_items.size() - (live && streamingTail() ? 2 : 1);
        if (tileableMedia(p.value("mime").toString()) && newest >= 0) {
            Item &prev = m_items[newest];
            if (prev.kind == "mediaGroup") {
                QVariantList files = prev.meta.value("items").toList();
                files.append(mediaFile(p));
                prev.meta.insert("items", files);
                update(newest, live);
                return true;
            }
            if (prev.kind == "media" && tileableMedia(prev.meta.value("mime").toString())) {
                prev.kind = "mediaGroup";
                prev.title.clear();
                prev.text.clear();
                prev.meta = {{"items", QVariantList{mediaFile(prev.meta), mediaFile(p)}}};
                update(newest, live);
                return true;
            }
        }
        it.kind = "media";
        it.title = text("name");
        it.text = text("caption");
        it.meta = withPreview(p);
    } else if (type == "attachment_preview") { // a document's preview was made (or failed): its cards show it
        return applyPreview(text("sha"), p.value("preview").toMap(), live);
    } else if (type == "question") {
        it.kind = "question";
        it.key = text("id");
        it.text = text("text");
        it.status = "pending";
        it.meta = p;
        // the agent's own question (ask_user; a memory tidy's question about a rule, ask.rule,
        // says to carry on): a short line right after it, as the turn ends, goes under the card
        if (p.value("ask").toMap().value("rule").toString().isEmpty())
            m_said = "question:" + it.key;
    } else if (type == "question_closed") { // closed without an answer: its card says by whom and why
        const int row = find("question", text("id"));
        if (row < 0 || m_items[row].status != "pending")
            return false;
        m_items[row].status = "closed";
        m_items[row].meta.insert("closed", QVariantMap{{"by", text("by")}, {"reason", text("reason")}});
        update(row, live);
        return true;
    } else if (type == "answer") { // the question's card shows it
        const int row = find("question", text("id"));
        if (row >= 0) {
            m_items[row].status = "answered";
            m_items[row].meta.insert("answer", text("text"));
            if (text("via") == QLatin1String("operator"))
                m_items[row].meta.insert("via", QStringLiteral("operator"));
            update(row, live);
            return true;
        }
        it.kind = "system";
        it.title = (text("via") == QLatin1String("operator") ? tr("Answered via Operator: %1") : tr("You answered: %1")).arg(oneLine(text("text"), 120));
        it.meta = {{"icon", "answer"}};
    } else if (type == "error" && text("kind") == "model_unreachable") {
        // the chat waits for its model and carries on by itself: not a failure to act on (CHAT-018)
        it.kind = "system";
        it.title = oneLine(text("message"), 600);
        it.meta = {{"icon", "unplug"}, {"wrap", true}};
    } else if (type == "error") {
        it.kind = "error";
        it.text = text("message");
        if (text("kind").startsWith("plan_")) // the ChatGPT plan stopped the chat
            it.meta = {{"plan", text("kind")}, {"usage_url", text("usage_url")}};
    } else if (type == "mcp_call") { // a connected tool's call: in the debug view, and always when an automation ran it unasked
        const bool unasked = text("policy") == "automation";
        if (m_tidy && !unasked)
            return false;
        it.kind = "system";
        QString line = tr("%1 · %2 · %3 ms").arg(text("server_name").simplified().left(40), text("tool").left(128)).arg(p.value("ms").toLongLong());
        const QString outcome = text("outcome");
        if (outcome != "ok")
            line += " · " + (outcome == "tool_error" ? tr("the tool reported an error") : outcome == "refused" ? tr("refused")
                             : outcome == "declined" ? tr("declined") : outcome == "stale" ? tr("not run: the tool changed")
                             : outcome == "unknown" ? tr("no answer in time") : tr("failed"));
        if (unasked)
            line += " · " + tr("ran without asking: this automation may");
        it.title = line;
        it.meta = {{"icon", "plug"}};
    } else if (type == "egress_blocked") {
        it.kind = "error";
        // (the chat's Android device asked: marked so; switchboard-core: client-contract.md, "Android devices")
        // (the chat's browser asked: "via": "browser"; client-contract.md, "Agents' browser")
        it.text = text("via") == "device"    ? tr("Network blocked for the Android device: %1 (%2)").arg(text("host"), text("reason"))
                  : text("via") == "browser" ? tr("Network blocked for the browser: %1 (%2)").arg(text("host"), text("reason"))
                                             : tr("Network blocked: %1 (%2)").arg(text("host"), text("reason"));
    } else if (type == "context_compacted") {
        it.kind = "compaction";
        it.key = QString::number(id);
        const qint64 from = p.value("from").toLongLong();
        const QString summary = text("summary").trimmed();
        it.title = tr("Context compacted");
        it.text = compactionStats(from, p.value("limit").toLongLong(), summary);
        it.detail = summary;
        if (!summary.isEmpty()) {
            m_summaries.insert(summaryKey(summary));
            for (int r = m_items.size() - 1; r >= 0 && r >= m_items.size() - 200; --r) // already shown as an answer
                if (m_items[r].kind == "assistant" && summaryKey(m_items[r].text) == summaryKey(summary)) {
                    removeRow(r, live);
                    break;
                }
            for (int r = m_items.size() - 1; r >= 0 && r >= m_items.size() - 6; --r) // folded from the agent's text already
                if (m_items[r].kind == "compaction" && m_items[r].key.startsWith("sum:")) {
                    m_items[r].key = it.key;
                    const QString &longer = m_items[r].detail.size() > summary.size() ? m_items[r].detail : summary;
                    m_items[r].text = compactionStats(from, p.value("limit").toLongLong(), longer);
                    reindex();
                    update(r, live);
                    return true;
                }
        }
    } else if (type == "interrupt_deferred") { // the user's Send now while a shell command runs: the messages wait for it (CHAT-014)
        it.kind = "system";
        it.title = tr("Your message reaches the agent when its command ends: %1")
                       .arg(oneLine(p.value("command").toMap().value("title").toString(), 200));
        const QVariantList events = p.value("events").toList();
        it.meta = {{"icon", "deferred"}, {"events", events}, {"waiting", stillQueued(events)}};
    } else if (type == "interrupted") { // the user's Send now: the agent's step was stopped for their message
        it.kind = "system";
        it.title = tr("Interrupted: the agent reads your message now");
        it.meta = {{"icon", "interrupt"}};
    } else if (type == "context_cleared") { // the user's /clear: the agent's context starts again here, and so does the chat shown
        dropAll(live);
        it.kind = "system";
        it.title = tr("Context cleared: the agent starts afresh from here");
        it.meta = {{"icon", "clear"}};
    } else if (type == "context_refreshed") { // the coordinator's context grew too big: a fresh session, with a brief of the project's state
        it.kind = "system";
        const qint64 from = p.value("from").toLongLong();
        it.title = from > 0 ? tr("Context refreshed at %1k tokens: the coordinator continues from the project's current state and your recent messages").arg(from / 1000)
                            : tr("Context refreshed: the coordinator continues from the project's current state and your recent messages");
        it.meta = {{"icon", "refresh"}};
    } else if (type == "schedule_ran") {
        it.kind = "system";
        it.title = tr("Scheduled run started: %1").arg(text("schedule"));
        it.meta = {{"thread", text("child")}, {"icon", "spawn"}};
    } else if (type == "automation_ran") { // a helper-mode run started under this chat
        it.kind = "automation";
        it.key = text("child");
        it.status = "ran";
        it.title = text("name");
        it.meta = p;
    } else if (type == "automation") { // an agent paused or deleted one (the user asked); the list shows the rest
        const QString action = text("action");
        if (text("by") == "user" || (action != "paused" && action != "deleted"))
            return false;
        it.kind = "automation";
        it.status = action;
        it.title = p.value("automation").toMap().value("name").toString();
        it.detail = oneLine(text("reason"), 200);
        it.meta = p;
    } else if (type == "resource_note") { // what ran beside the chat stopped, failed or was prepared (switchboard-core: client-contract.md, "Chat resources")
        QString t = oneLine(text("text"), 500);
        if (t.isEmpty())
            return false;
        it.kind = "system";
        it.title = t.left(1).toUpper() + t.mid(1);
        it.meta = {{"icon", "resource"}, {"kind", text("kind")}};
    } else if (type == "rate_limited") {
        it.kind = "system";
        const int secs = p.value("retry_after").toInt();
        it.title = secs > 0 ? tr("%1 is limiting requests; retrying in %2 s").arg(text("provider")).arg(secs)
                            : tr("%1 is limiting requests; retrying").arg(text("provider"));
        it.meta = {{"icon", "warning"}};
    } else if (type == "warning") { // e.g. a remote couldn't be fetched: it works from older commits
        it.kind = "system";
        it.title = text("message");
        it.meta = {{"icon", "warning"}};
    } else if (type == "placed" && !text("warning").isEmpty()) { // every machine was short of disk or memory
        it.kind = "system";
        it.title = text("warning");
        it.meta = {{"icon", "warning"}};
    } else if (type == "effort") { // the user changed the chat's reasoning effort
        it.kind = "system";
        it.title = text("to").isEmpty() ? tr("Effort set to the default") : tr("Effort set to %1").arg(effortName(text("to")));
        it.meta = {{"icon", "effort"}};
    } else if (type == "handoff") {
        it.kind = "system";
        it.title = text("reason") == "rate_limited"
            ? tr("Rate limited: switched model %1 → %2").arg(text("from").section('/', -1), text("to").section('/', -1))
            : tr("Switched model: %1 → %2").arg(text("from").section('/', -1), text("to").section('/', -1));
        it.meta = {{"icon", "handoff"}};
    } else if (type == "approval" && text("action") == "workflow_save") { // (a chat from when the server had workflows, 1.14)
        it.kind = "system";
        it.title = tr("Proposed a workflow (removed feature)");
    } else if (type == "approval") {
        it.kind = "approval";
        it.key = text("id");
        it.status = "pending";
        it.meta = p;
    } else if (type == "approval_resolved") {
        const int row = find("approval", text("id"));
        if (row < 0)
            return false;
        m_items[row].status = p.value("approved").toBool() ? "approved" : "declined";
        if (p.contains("outcome")) { // an automation's: saved, stale, replaced by the user's own…
            m_items[row].meta.insert("outcome", p.value("outcome"));
            m_items[row].meta.insert("message", p.value("message"));
            if (p.contains("automation_id"))
                m_items[row].meta.insert("automation_id", p.value("automation_id"));
        }
        update(row, live);
        return true;
    } else if (type == "op_proposal") {
        // Operator proposes a change (OperatorChangeCard): one card per proposal, its state
        // changing in place (waiting → applied, denied, stale…)
        const int row = find("op_proposal", text("id"));
        if (row >= 0) {
            m_items[row].status = text("state");
            m_items[row].meta = p;
            update(row, live);
            return true;
        }
        it.kind = "op_proposal";
        it.key = text("id");
        it.status = text("state");
        it.meta = p;
    } else if (type == "op_health") { // Operator's health check: one line per area (server data)
        it.kind = "op_health";
        it.meta = p;
    } else if (type == "op_news") { // what a chat Operator follows came to
        it.kind = "op_news";
        it.title = text("title");
        it.meta = p;
    } else if (type == "op_feed_post") { // Operator posted to the Dashboard's feed (Undo takes it off)
        it.kind = "op_feed_post";
        it.key = text("item_id");
        it.title = text("title");
        it.meta = p;
    } else if (type == "pushed") {
        it.kind = "git";
        it.title = tr("Pushed %1 to %2").arg(text("branch"), text("repo"));
        it.meta = p;
    } else if (type == "pull_request") {
        it.kind = "git";
        const QString word = text("kind") == "merge_request" ? tr("merge request") : tr("pull request");
        it.title = p.value("exists").toBool() ? tr("Updated %1 #%2").arg(word).arg(p.value("number").toInt())
                                              : tr("Opened %1 #%2").arg(word).arg(p.value("number").toInt());
        it.text = text("title");
        it.meta = p;
        // the request's cards are keyed by whose it is (the helper: `from` in its coordinator's
        // chat, else this chat), repository and number: pr_status updates them in place
        const QString owner = text("from").isEmpty() ? e.value("thread_id").toString() : text("from");
        it.key = prKey(owner, text("repo"), p.value("number").toInt());
        const int prev = find("git", it.key);
        if (prev >= 0) // new commits on it: this card starts from how it stood
            for (const char *k : {"state", "checks", "conflict", "reviews", "changes_requested", "checked", "watched"})
                if (m_items[prev].meta.contains(k))
                    it.meta.insert(k, m_items[prev].meta.value(k));
    } else if (type == "pr_status") {
        // Switchboard's watcher saw the request change: its cards show it, and nothing is added
        const QString key = prKey(text("thread_id"), text("repo"), p.value("number").toInt());
        const int row = find("git", key);
        if (row < 0)
            return false;
        for (int r = row; r >= 0; --r) {
            Item &card = m_items[r];
            if (card.kind != "git" || card.key != key)
                continue;
            for (const char *k : kPrStatus)
                if (p.contains(k))
                    card.meta.insert(k, p.value(k));
            card.meta.insert("watched", true);
            if (!text("title").isEmpty())
                card.text = text("title");
            update(r, live);
        }
        return true;
    } else if (type == "runner" && text("state") == "ready") {
        it.kind = "system";
        it.title = readyLine(p);
        it.meta = {{"icon", "started"}};
    } else if (type == "runner" && text("state") == "fresh_session") {
        it.kind = "system";
        it.title = tr("The agent's session couldn't be restored; it continues from a summary of this chat.");
        it.meta = {{"icon", "handoff"}};
    } else if (type == "start_hook" && !p.value("ok").toBool()) {
        it.kind = "error";
        it.text = tr("Start hook failed:\n%1").arg(text("output"));
    } else {
        return false;
    }
    append(std::move(it), live);
    return true;
}
