// Chat resources: the app's one store of what runs beside the chats (switchboard-core:
// docs/site/reference/client-contract.md, "Chat resources"). Every machine's resources and
// shared items, by id: read whole by GET /resources once the server shows it has them (and
// after a reconnect), and kept by the events (resource, resource_gone, resource_shared). The
// chat, the coordinator, Project settings and the machine view each filter it; their own GETs
// (for the fields only they have: readiness, capability) are merged in, never over a newer event.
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
    const int asked = m_resSeq;
    call("GET", "/resources", {}, [this, asked](const QString &err, const QVariant &data) {
        if (!err.isEmpty()) // (a server without the route answers 404: nothing to show)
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
        if (shared != m_resShared) {
            m_resShared = shared;
            emit resourcesChanged();
        }
    });
}

void Backend::loadChatResources(const QString &threadId, bool tree) {
    if (threadId.isEmpty() || !resourcesSupported())
        return;
    const int asked = m_resSeq;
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
        if (v.toMap().value("id").toString().isEmpty() || m_resEventAt.value("shared:" + sid) > asked || m_resShared.value(sid) == v)
            continue;
        m_resShared.insert(sid, v);
        changed = true;
    }
    if (changed)
        emit resourcesChanged();
}

// A list a GET answered for a scope: what it holds replaces the store's, what the store has in
// that scope and it doesn't is gone; an id an event set or dropped since the GET was asked keeps
// the event's word.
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
        if (m_resources.value(id) != v) {
            putResource(r, false);
            changed = true;
        }
    }
    for (auto it = m_resources.begin(); it != m_resources.end();) {
        const QVariantMap r = it.value().toMap();
        if (!seen.contains(it.key()) && inScope(r) && m_resEventAt.value(it.key()) <= asked) {
            const QString tid = r.value("thread_id").toString();
            m_resSteps.remove(it.key());
            m_resPrepSince.remove(it.key());
            it = m_resources.erase(it);
            patchResourceSummary(tid);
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
    const QVariantMap progress = r.value("progress").toMap();
    const QStringList steps = progress.value("steps").toStringList();
    if (!steps.isEmpty())
        m_resSteps.insert(id, steps);
    if (state == "preparing") {
        if (!m_resPrepSince.contains(id))
            m_resPrepSince.insert(id, QDateTime::currentMSecsSinceEpoch());
    } else if (state != "starting") { // (the card stays through the start; a new preparation starts its clock again)
        m_resPrepSince.remove(id);
        m_resSteps.remove(id);
    }
    m_resources.insert(id, r);
    if (fromEvent)
        m_resEventAt.insert(id, ++m_resSeq);
    patchResourceSummary(r.value("thread_id").toString());
}

void Backend::dropResource(const QString &id) {
    const QString tid = m_resources.value(id).toMap().value("thread_id").toString();
    m_resources.remove(id);
    m_resSteps.remove(id);
    m_resPrepSince.remove(id);
    m_resEventAt.insert(id, ++m_resSeq);
    patchResourceSummary(tid.isEmpty() ? id.section('/', 0, 0) : tid);
}

// The chat's `resources` summary (the kinds not stopped), as the server would list it now: the
// server sends no `thread` event when a resource changes, so the cards and the Overview's rows
// (which read only the summary) follow the store. Only the kinds the store knows of are touched.
void Backend::patchResourceSummary(const QString &threadId) {
    if (threadId.isEmpty() || !m_threads.contains(threadId))
        return;
    QVariantMap t = m_threads.value(threadId).toMap();
    QList<QVariantMap> sum;
    for (const auto &v : t.value("resources").toList()) { // (kinds the store doesn't hold stay as the server said)
        const QString kind = v.toMap().value("kind").toString();
        if (!m_resources.contains(threadId + "/" + kind) && !m_resEventAt.contains(threadId + "/" + kind))
            sum.append(v.toMap());
    }
    for (const auto &v : m_resources) {
        const QVariantMap r = v.toMap();
        if (r.value("thread_id") == threadId && r.value("state") != "stopped")
            sum.append({{"kind", r.value("kind")}, {"state", r.value("state")}});
    }
    std::stable_sort(sum.begin(), sum.end(), kindLess);
    QVariantList list;
    for (const auto &s : sum)
        list.append(s);
    if (list == t.value("resources").toList() || (list.isEmpty() && !t.contains("resources")))
        return;
    if (list.isEmpty())
        t.remove("resources");
    else
        t.insert("resources", list);
    m_threads.insert(threadId, t);
    scheduleTree();
    helpersTouched();
    if (threadId == m_threadId)
        emit threadChanged();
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
