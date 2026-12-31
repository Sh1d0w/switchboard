// Chat resources: the app's one store of what runs beside the chats (switchboard-core:
// docs/site/reference/client-contract.md, "Chat resources"). Every machine's resources and
// shared items, by id: read whole by GET /resources once the server shows it has them (and
// after a reconnect), and kept by the events (resource, resource_gone, resource_shared). The
// chat, the coordinator, Project settings and the machine view each filter it; their own GETs
// (for the fields only they have: readiness, capability) are merged in, never over a newer event
// or over what a GET asked later put in. One sequence orders them: an event takes the next
// number when it comes, a GET when it's asked; each id remembers the number that last set it.
#include "backend.h"

#include <QDateTime>
#include <algorithm>

namespace {
// A shared item's key: its machine and its id (the server's ids, "docker-image", are a machine's own)
QString sharedKey(const QVariantMap &s) {
    return s.value("machine_id").toString() + "/" + s.value("id").toString();
}
int kindRank(const QString &kind) {
    return kind == "docker" ? 0 : kind == "android" ? 1 : 2;
}
bool kindLess(const QVariantMap &a, const QVariantMap &b) {
    const int ra = kindRank(a.value("kind").toString()), rb = kindRank(b.value("kind").toString());
    return ra != rb ? ra < rb : a.value("kind").toString() < b.value("kind").toString();
}
} // namespace

bool Backend::feedSupported() const { return m_server.value("feed").toBool(); }
bool Backend::workSupported() const { return m_server.value("work").toBool(); }
bool Backend::usageReportSupported() const { return m_server.value("usage_report").toBool(); }
bool Backend::chatGptPlanSupported() const { return m_server.value("chatgpt_plan").toBool(); }
bool Backend::chatUsageSupported() const { return m_server.value("chat_usage").toBool(); }
bool Backend::pullPreviewSupported() const { return m_server.value("pull_preview").toBool(); }
bool Backend::pullReviewSupported() const { return m_server.value("pull_review").toBool(); }
bool Backend::exportTrainingSupported() const { return m_server.value("export_training").toBool(); }

bool Backend::resourcesSupported() const {
    for (const auto &m : m_machines)
        if (m.toMap().value("capability").typeId() == QMetaType::QVariantMap)
            return true;
    return false;
}

QVariantList Backend::chatResources(const QString &threadId, bool tree) const {
    QList<QVariantMap> rows;
    for (const auto &v : m_resources) {
        const QVariantMap r = v.toMap();
        const QString t = r.value("thread_id").toString();
        if (t == threadId || (tree && isUnder(t, threadId)))
            rows.append(r);
    }
    // the chat's own first, then its agents' (by title, then id), each in kind order
    std::stable_sort(rows.begin(), rows.end(), [&](const QVariantMap &a, const QVariantMap &b) {
        const QString ta = a.value("thread_id").toString(), tb = b.value("thread_id").toString();
        if (ta != tb) {
            if (ta == threadId || tb == threadId)
                return ta == threadId;
            const QString na = chatTitle(ta).toLower(), nb = chatTitle(tb).toLower();
            return na != nb ? na < nb : ta < tb;
        }
        return kindLess(a, b);
    });
    QVariantList out;
    for (const auto &r : rows)
        out.append(r);
    return out;
}

QVariantList Backend::projectResources(const QString &projectId) const {
    QVariantList out;
    for (const auto &v : m_resources)
        if (v.toMap().value("project_id") == projectId)
            out.append(v);
    return out;
}

QVariantList Backend::machineResources(const QString &machineId) const {
    QVariantList out;
    for (const auto &v : m_resources)
        if (v.toMap().value("machine_id") == machineId)
            out.append(v);
    return out;
}

void Backend::loadResources() {
    if (!resourcesSupported())
        return;
    m_resLoaded = true;
    const int asked = ++m_resSeq;
    call("GET", "/resources", {}, [this, asked](const QString &err, const QVariant &data) {
        if (!err.isEmpty() || !resourcesSupported()) // (a server without the route answers 404: nothing to show)
            return;
        const QVariantMap d = data.toMap();
        applyResourceList(d.value("resources").toList(), [](const QVariantMap &) { return true; }, asked);
        QMap<QString, QVariant> shared;
        for (const auto &v : d.value("shared").toList())
            shared.insert(sharedKey(v.toMap()), v);
        for (auto it = m_resEventAt.cbegin(); it != m_resEventAt.cend(); ++it) // (changed since it was asked: the event's word)
            if (it.key().startsWith(QLatin1String("shared:")) && it.value() > asked) {
                const QString sid = it.key().mid(7);
                if (m_resShared.contains(sid))
                    shared.insert(sid, m_resShared.value(sid));
                else
                    shared.remove(sid);
            }
        QSet<QString> touched(shared.keyBegin(), shared.keyEnd()); // (and what it dropped: a GET asked before this one doesn't bring it back)
        for (auto it = m_resShared.keyBegin(); it != m_resShared.keyEnd(); ++it)
            touched.insert(*it);
        for (const QString &sid : touched)
            if (m_resEventAt.value("shared:" + sid) < asked)
                m_resEventAt.insert("shared:" + sid, asked);
        if (shared != m_resShared) {
            m_resShared = shared;
            emit resourcesChanged();
        }
    });
}

void Backend::loadChatResources(const QString &threadId, bool tree) {
    if (threadId.isEmpty() || !resourcesSupported())
        return;
    const int asked = ++m_resSeq;
    call("GET", "/threads/" + threadId + "/resources" + (tree ? "?tree=1" : ""), {}, [this, threadId, tree, asked](const QString &err, const QVariant &data) {
        if (!err.isEmpty())
            return;
        applyResourceList(data.toMap().value("resources").toList(), [this, threadId, tree](const QVariantMap &r) {
            const QString t = r.value("thread_id").toString();
            return t == threadId || (tree && isUnder(t, threadId));
        }, asked);
    });
}

void Backend::mergeResources(const QVariantList &list, const QVariantList &shared, const QString &scope, const QString &id, int asked) {
    if (scope == "project")
        applyResourceList(list, [id](const QVariantMap &r) { return r.value("project_id") == id; }, asked);
    else if (scope == "machine")
        applyResourceList(list, [id](const QVariantMap &r) { return r.value("machine_id") == id; }, asked);
    bool changed = false;
    for (const auto &v : shared) { // (shared items: added or updated, never dropped from here)
        const QString sid = sharedKey(v.toMap());
        if (v.toMap().value("id").toString().isEmpty() || m_resEventAt.value("shared:" + sid) > asked)
            continue;
        m_resEventAt.insert("shared:" + sid, asked); // (its word as of this asking, also when it says the same)
        if (m_resShared.value(sid) == v)
            continue;
        m_resShared.insert(sid, v);
        changed = true;
    }
    if (changed)
        emit resourcesChanged();
}

// A list a GET answered for a scope: what it holds replaces the store's, what the store has in
// that scope and it doesn't is gone; an id an event set or dropped since the GET was asked keeps
// the event's word, and one a GET asked later set or dropped keeps that one's (answers can come
// out of order: a chat's slow GET after the machine's newer one).
void Backend::applyResourceList(const QVariantList &list, const std::function<bool(const QVariantMap &)> &inScope, int asked) {
    QSet<QString> seen;
    bool changed = false;
    for (const auto &v : list) {
        const QVariantMap r = v.toMap();
        const QString id = r.value("id").toString();
        if (id.isEmpty())
            continue;
        seen.insert(id);
        if (m_resEventAt.value(id) > asked)
            continue;
        m_resEventAt.insert(id, asked);
        if (m_resources.value(id) != v) {
            putResource(r, false);
            changed = true;
        }
    }
    for (auto it = m_resources.begin(); it != m_resources.end();) {
        const QVariantMap r = it.value().toMap();
        if (!seen.contains(it.key()) && inScope(r) && m_resEventAt.value(it.key()) <= asked) {
            m_resPrepSince.remove(it.key());
            m_resReadyAt.remove(it.key());
            m_resEventAt.insert(it.key(), asked);
            it = m_resources.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed)
        emit resourcesChanged();
}

void Backend::putResource(const QVariantMap &r, bool fromEvent) {
    const QString id = r.value("id").toString();
    const qint64 now = r.value("now").toLongLong();
    if (now > 0)
        m_resOffset = now - QDateTime::currentMSecsSinceEpoch();
    const QString state = r.value("state").toString();
    const qint64 at = QDateTime::currentMSecsSinceEpoch();
    if (state == "preparing" || state == "starting") {
        // (a start this app sees from preparing or starting: the first-use card's clock; the steps
        // and their times are the server's, kept on `progress` until it runs)
        if (!m_resPrepSince.contains(id))
            m_resPrepSince.insert(id, at);
        m_resReadyAt.remove(id);
    } else if (state == "running" && m_resPrepSince.contains(id)) {
        if (!m_resReadyAt.contains(id))
            m_resReadyAt.insert(id, at); // (the card shows the finished steps a moment longer)
    } else { // (a new start starts its clock again)
        m_resPrepSince.remove(id);
        m_resReadyAt.remove(id);
    }
    m_resources.insert(id, r);
    if (fromEvent)
        m_resEventAt.insert(id, ++m_resSeq);
}

void Backend::dropResource(const QString &id) {
    m_resources.remove(id);
    m_resPrepSince.remove(id);
    m_resReadyAt.remove(id);
    m_resEventAt.insert(id, ++m_resSeq);
}

// The resource events (ephemeral): the store's; true when handled (they aren't the transcript's).
bool Backend::handleResourceEvent(const QString &type, const QVariantMap &p) {
    if (type == "resource") {
        const QString id = p.value("id").toString();
        if (!id.isEmpty()) {
            putResource(p, true);
            emit resourcesChanged();
        }
        return true;
    }
    if (type == "resource_gone") {
        const QString id = p.value("id").toString();
        if (!id.isEmpty()) {
            dropResource(id);
            emit resourcesChanged();
        }
        return true;
    }
    if (type == "resource_shared") {
        const QString id = sharedKey(p);
        if (!p.value("id").toString().isEmpty()) {
            if (p.value("state") == "removed")
                m_resShared.remove(id);
            else
                m_resShared.insert(id, p);
            m_resEventAt.insert("shared:" + id, ++m_resSeq);
            emit resourcesChanged();
            emit resourceSharedChanged();
        }
        return true;
    }
    return false;
}
