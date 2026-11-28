#include "chatmodel.h"

#include <QDateTime>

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
    endResetModel();
    emit countChanged();
}

void ChatModel::load(const QVariantList &events) {
    m_pendingRows.clear();
    m_flush.stop();
    beginResetModel();
    m_items.clear();
    m_index.clear();
    m_maxId = 0;
    m_summaries.clear();
    for (const auto &e : events)
        applyInto(e.toMap(), false);
    // Anything still marked streaming in stored history was interrupted.
    for (auto &it : m_items)
        it.streaming = false;
    endResetModel();
    emit countChanged();
}

bool ChatModel::apply(const QVariantMap &event) { return applyInto(event, true); }

void ChatModel::removeRow(int row) {
    beginRemoveRows({}, row, row);
    m_items.removeAt(row);
    m_index.clear();
    for (int i = 0; i < m_items.size(); ++i)
        if (!m_items[i].key.isEmpty())
            m_index.insert(m_items[i].kind + ':' + m_items[i].key, i);
    QSet<int> pending;
    for (int r : std::as_const(m_pendingRows))
        if (r != row)
            pending.insert(r > row ? r - 1 : r);
    m_pendingRows = pending;
    endRemoveRows();
    emit countChanged();
}

int ChatModel::find(const QString &kind, const QString &key) const {
    return key.isEmpty() ? -1 : m_index.value(kind + ':' + key, -1);
}

void ChatModel::append(Item item, bool live) {
    const int row = m_items.size();
    item.arrived = live ? QDateTime::currentMSecsSinceEpoch() : 0;
    if (live)
        beginInsertRows({}, row, row);
    if (!item.key.isEmpty())
        m_index.insert(item.kind + ':' + item.key, row);
    m_items.append(std::move(item));
    if (live) {
        endInsertRows();
        emit countChanged();
    }
}

void ChatModel::update(int row, bool live) {
    if (live)
        emit dataChanged(index(row), index(row));
}

static QString oneLine(const QString &s, int n) {
    QString t = s.simplified();
    return t.size() > n ? t.left(n) + QStringLiteral("…") : t;
}

bool ChatModel::applyInto(const QVariantMap &e, bool live) {
    const qint64 id = e.value("id").toLongLong();
    if (id > 0) {
        if (id <= m_maxId)
            return false; // already shown
        m_maxId = id;
    }
    const QString type = e.value("type").toString();
    const QVariantMap p = e.value("payload").toMap();
    const qint64 ts = e.value("ts").toLongLong();
    auto text = [&](const char *k) { return p.value(k).toString(); };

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
        } else {
            Item it{kind, key, text("text")};
            it.streaming = true;
            it.ts = ts;
            append(std::move(it), live);
        }
        return true;
    }
    if (type == "assistant_text" || type == "reasoning") {
        const QString kind = type == "assistant_text" ? "assistant" : "reasoning";
        const QString key = text("message_id");
        const int row = find(kind, key);
        if (kind == "assistant" && m_summaries.contains(text("text").trimmed())) { // a compaction's summary
            if (row >= 0)
                removeRow(row);
            return true;
        }
        if (row >= 0) {
            m_pendingRows.remove(row);
            m_items[row].text = text("text");
            m_items[row].streaming = false;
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
    Item it;
    it.ts = ts;
    if (type == "user_message") {
        it.kind = "user";
        it.text = text("text");
        if (p.contains("attachments")) // [{sha, name, mime, size}], shown with the bubble
            it.meta = QVariantMap{{"attachments", p.value("attachments")}};
    } else if (type == "agent_message") {
        it.kind = "agent";
        it.text = text("text");
        it.title = text("from") + QStringLiteral(" → ") + text("to");
        it.status = text("kind");
        it.meta = p;
    } else if (type == "subagent_started") {
        it.kind = "system";
        it.title = tr("Started helper: %1").arg(text("title").isEmpty() ? text("role") : text("title"));
        it.detail = oneLine(text("task"), 160);
        it.meta = {{"thread", text("child")}, {"icon", "spawn"}};
    } else if (type == "subagent_finished") {
        it.kind = "system";
        it.title = tr("Helper reported back: %1").arg(text("title").isEmpty() ? text("role") : text("title"));
        it.meta = {{"thread", text("child")}, {"icon", "done"}};
    } else if (type == "memory_write") {
        it.kind = "system";
        it.title = tr("Saved to memory: %1").arg(text("path"));
        it.detail = text("reason");
        it.meta = {{"icon", "memory"}};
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
    } else if (type == "media") {
        it.kind = "media";
        it.title = text("name");
        it.text = text("caption");
        it.meta = p;
    } else if (type == "question") {
        it.kind = "question";
        it.key = text("id");
        it.text = text("text");
        it.status = "pending";
        it.meta = p;
    } else if (type == "answer") { // the question's card shows it
        const int row = find("question", text("id"));
        if (row >= 0) {
            m_items[row].status = "answered";
            m_items[row].meta.insert("answer", text("text"));
            update(row, live);
            return true;
        }
        it.kind = "system";
        it.title = tr("You answered: %1").arg(oneLine(text("text"), 120));
        it.meta = {{"icon", "answer"}};
    } else if (type == "error") {
        it.kind = "error";
        it.text = text("message");
    } else if (type == "egress_blocked") {
        it.kind = "error";
        it.text = tr("Network blocked: %1 (%2)").arg(text("host"), text("reason"));
    } else if (type == "context_compacted") {
        it.kind = "compaction";
        it.key = QString::number(id);
        const qint64 from = p.value("from").toLongLong();
        it.title = from > 0 ? tr("Context compacted at %1 tokens: the conversation so far was summarised").arg(QLocale().toString(from))
                            : tr("Context compacted: the conversation so far was summarised");
        const QString summary = text("summary").trimmed();
        it.detail = summary;
        if (!summary.isEmpty()) {
            m_summaries.insert(summary);
            for (int r = m_items.size() - 1; r >= 0 && r >= m_items.size() - 200; --r) // already shown as an answer
                if (m_items[r].kind == "assistant" && m_items[r].text.trimmed() == summary) {
                    removeRow(r);
                    break;
                }
        }
    } else if (type == "schedule_ran") {
        it.kind = "system";
        it.title = tr("Scheduled run started: %1").arg(text("schedule"));
        it.meta = {{"thread", text("child")}, {"icon", "spawn"}};
    } else if (type == "rate_limited") {
        it.kind = "system";
        const int secs = p.value("retry_after").toInt();
        it.title = secs > 0 ? tr("%1 is limiting requests; retrying in %2 s").arg(text("provider")).arg(secs)
                            : tr("%1 is limiting requests; retrying").arg(text("provider"));
        it.meta = {{"icon", "warning"}};
    } else if (type == "handoff") {
        it.kind = "system";
        it.title = text("reason") == "rate_limited"
            ? tr("Rate limited: switched model %1 → %2").arg(text("from").section('/', -1), text("to").section('/', -1))
            : tr("Switched model: %1 → %2").arg(text("from").section('/', -1), text("to").section('/', -1));
        it.meta = {{"icon", "handoff"}};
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
        update(row, live);
        return true;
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
