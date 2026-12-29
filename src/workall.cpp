// The work of every project (switchboard-core: docs/site/reference/rest-api.md, "Every project at
// once"): the Dashboard's one read, kept by the work events, a changed project read alone. A
// server without it gets the same shape from what the app holds, so the page has one way to draw.
#include "backend.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <algorithm>

namespace {
constexpr int kRows = 3, kAsks = 2; // (as the server cuts them)
constexpr int kRetryMs = 5000;

int countOf(const QVariantMap &project, const char *group) { return project.value("counts").toMap().value(group).toInt(); }

// As the server sorts: by whether it needs the user, whether it is being worked on, its latest activity
void sortProjects(QVariantList &list) {
    std::sort(list.begin(), list.end(), [](const QVariant &va, const QVariant &vb) {
        const QVariantMap a = va.toMap(), b = vb.toMap();
        for (const char *group : {"needs", "working"})
            if ((countOf(a, group) > 0) != (countOf(b, group) > 0))
                return countOf(a, group) > 0;
        const qint64 ua = a.value("updated").toLongLong(), ub = b.value("updated").toLongLong();
        return ua != ub ? ua > ub : a.value("project_id").toString() < b.value("project_id").toString();
    });
}

void sortRows(QVariantList &list) {
    std::sort(list.begin(), list.end(), [](const QVariant &va, const QVariant &vb) {
        const QVariantMap a = va.toMap(), b = vb.toMap();
        for (const char *group : {"needs", "working"})
            if ((a.value("group") == group) != (b.value("group") == group))
                return a.value("group") == group;
        const qint64 ua = a.value("updated").toLongLong(), ub = b.value("updated").toLongLong();
        if (ua != ub)
            return ua > ub;
        const QString ka = a.value("kind").toString(), kb = b.value("kind").toString();
        return ka != kb ? ka < kb : a.value("id").toString() < b.value("id").toString();
    });
}

QVariantMap rowOf(const char *kind, const QString &id, const char *group, const QString &title, qint64 updated, const QVariantList &asks = {}) {
    return {{"kind", kind}, {"id", id}, {"group", group}, {"title", title}, {"updated", updated}, {"new", false},
            {"asks", asks.mid(0, kAsks)}, {"asks_total", asks.size()}, {"pulls", QVariantList{}}};
}
} // namespace

bool Backend::workAllSupported() const { return m_server.value("work_all").toBool(); }

void Backend::setWorkAllReadAfter(int ms) {
    if (ms == m_workAllReadAfter)
        return;
    const bool shown = m_workAllReadAfter < 0 && ms >= 0;
    m_workAllReadAfter = ms;
    emit workAllReadAfterChanged();
    if (shown)
        loadWorkAll(); // (nothing kept it while nobody looked)
    else if (ms < 0)
        m_workAllTimer.stop();
}

void Backend::workAllMoved(const QString &project) {
    emit workMoved(project);
    if (m_workAllReadAfter < 0)
        return;
    if (project.isEmpty())
        m_workAllWhole = true;
    else
        m_workAllStale.insert(project);
    readWorkAllSoon();
}

void Backend::readWorkAllSoon() {
    if (m_workAllReadAfter >= 0 && (!m_workAllTimer.isActive() || m_workAllTimer.remainingTime() > m_workAllReadAfter)) // (a retry can be further off)
        m_workAllTimer.start(m_workAllReadAfter);
}

void Backend::loadWorkAll() {
    m_workAllWhole = true;
    readWorkAll();
}

// One read at a time: two answers landing out of order would bring back what was answered.
void Backend::readWorkAll() {
    m_workAllTimer.stop();
    if (!m_connected || m_server.isEmpty()) // (connecting reads it)
        return;
    if (!workAllSupported()) {
        const bool all = std::exchange(m_workAllWhole, false);
        loadPullsOf(std::exchange(m_workAllStale, {}), all);
        composeWorkAll();
        return;
    }
    if (m_workAllLoading)
        return;
    const bool whole = std::exchange(m_workAllWhole, false) || m_workAllStale.size() != 1 || m_workAll.isEmpty();
    const QString project = whole ? QString() : *m_workAllStale.cbegin();
    m_workAllStale.clear();
    m_workAllLoading = true;
    call("GET", "/work" + (whole ? QString() : "?project=" + QString::fromLatin1(QUrl::toPercentEncoding(project))), {},
         [this, project, sentAt = m_changes](const QString &err, const QVariant &data) {
        m_workAllLoading = false;
        if (!err.isEmpty()) {
            m_workAllError = err; // (what was read before stays on screen)
            m_workAllWhole = true; // (the next read is a whole one: which project changed is lost)
            if (m_workAllReadAfter >= 0) {
                m_workAllTimer.start(m_workAllRetryMs);
                m_workAllRetryMs = std::min(m_workAllRetryMs * 2, 60000);
            }
        } else {
            m_workAllRetryMs = kRetryMs;
            m_workAllError.clear();
            const QVariantMap answer = data.toMap();
            QVariantList list = answer.value("projects").toList();
            for (QVariant &v : list) {
                QVariantMap p = v.toMap();
                dropSettled(p, "rows", sentAt);
                v = p;
            }
            if (!project.isEmpty()) {
                QVariantList others = m_workAll.value("projects").toList();
                others.removeIf([&](const QVariant &p) { return p.toMap().value("project_id") == project; });
                list = others + list;
            }
            sortProjects(list); // (a whole answer too: an older server sorts another way, and one project's change would move them all)
            m_workAll = answer;
            m_workAll["projects"] = list;
        }
        emit workAllChanged();
        if (err.isEmpty() && (m_workAllWhole || !m_workAllStale.isEmpty()))
            readWorkAll();
    });
}

// Takes off a view's rows (a project's rows, the work's cards) what was answered since sentAt.
void Backend::dropSettled(QVariantMap &view, const QString &rowsKey, quint64 sentAt) const {
    QVariantList rows = view.value(rowsKey).toList();
    QVariantMap counts = view.value("counts").toMap();
    bool moved = false;
    for (QVariant &v : rows) {
        QVariantMap row = v.toMap();
        QVariantList asks = row.value("asks").toList();
        const int gone = int(asks.removeIf([&](const QVariant &a) { return settledSince(a.toMap().value("id").toString(), sentAt); }));
        if (gone == 0)
            continue;
        moved = true;
        const int left = std::max(int(asks.size()), row.value("asks_total").toInt() - gone);
        row["asks"] = asks;
        if (row.contains("asks_total"))
            row["asks_total"] = left;
        if (left == 0 && row.value("group") == "needs" && row.value("error").toString().isEmpty()) { // (its agent goes on; the next read says where it stands)
            row["group"] = "working";
            if (!counts.isEmpty()) {
                counts["needs"] = std::max(0, counts.value("needs").toInt() - 1);
                counts["working"] = counts.value("working").toInt() + 1;
            }
        }
        v = row;
    }
    if (!moved)
        return;
    view[rowsKey] = rows;
    if (!counts.isEmpty())
        view["counts"] = counts;
}

// (only for a server without GET /work: it says itself which requests are ready)
void Backend::loadPullsOf(const QSet<QString> &moved, bool all) {
    QSet<QString> here;
    for (const QVariant &v : std::as_const(m_projects)) {
        const QString pid = v.toMap().value("id").toString();
        here.insert(pid);
        if (!all && !moved.contains(pid) && m_allPulls.contains(pid))
            continue;
        m_allPulls.tryEmplace(pid);
        loadShared("/projects/" + pid + "/pulls", [this, pid](const QString &err, const QVariant &data) {
            if (!err.isEmpty() || !m_allPulls.contains(pid) || m_allPulls.value(pid) == data.toList())
                return;
            m_allPulls[pid] = data.toList();
            readWorkAllSoon();
        });
    }
    m_allPulls.removeIf([&](auto it) { return !here.contains(it.key()); });
}

void Backend::composeWorkAll() {
    if (workAllSupported() || m_workAllReadAfter < 0 || !m_projectsLoaded)
        return;
    QHash<QString, QVariantList> asksOf; // by the top of its chat's tree, or its coordinator's agent
    QHash<QString, bool> busy;
    QHash<QString, qint64> updated;
    const auto pieceOf = [this](QString id) { // the coordinator's agent it is under, else its top chat
        for (int n = 0; n < 64; ++n) {
            const QVariantMap t = m_threads.value(id).toMap(), up = m_threads.value(t.value("parent_id").toString()).toMap();
            if (up.isEmpty() || (up.value("kind") == "orchestrator" && up.value("parent_id").toString().isEmpty()))
                return id;
            id = up.value("id").toString();
        }
        return id;
    };
    for (const QVariant &v : std::as_const(m_inbox)) {
        const QVariantMap item = v.toMap();
        const QString kind = item.value("kind").toString(), chat = item.value("thread_id").toString();
        if (kind != "mcp_auth" && kind != "resource" && !chat.isEmpty())
            asksOf[pieceOf(chat)] << item;
    }
    QHash<QString, QVariantList> piecesOf; // by project
    for (const QVariant &v : std::as_const(m_threads)) {
        const QVariantMap t = v.toMap();
        const QString id = t.value("id").toString(), piece = pieceOf(id);
        if (piece == id)
            piecesOf[t.value("project_id").toString()] << v;
        busy[piece] = busy.value(piece) || stateOf(t, 0) == "working" || stateOf(t, 0) == "queued";
        updated[piece] = std::max(updated.value(piece), t.value("updated").toLongLong());
    }
    QVariantList projects;
    for (const QVariant &v : std::as_const(m_projects)) {
        const QString pid = v.toMap().value("id").toString(), main = mainOf(pid);
        QVariantList rows;
        qint64 latest = m_threads.value(main).toMap().value("updated").toLongLong();
        for (const QVariantList pieces = piecesOf.value(pid); const QVariant &tv : pieces) {
            const QVariantMap t = tv.toMap();
            const QString id = t.value("id").toString();
            const QVariantList asks = asksOf.value(id);
            latest = std::max(latest, updated.value(id));
            const bool top = t.value("parent_id").toString().isEmpty(), coordinator = top && t.value("kind") == "orchestrator";
            const bool failed = t.value("status") == "error" && !waitsForModel(t) && !t.value("archived").toBool();
            if (asks.isEmpty() && (coordinator || (!failed && !busy.value(id))))
                continue;
            QVariantMap row = rowOf(coordinator ? "coordinator" : top ? "chat" : "agent", id, !asks.isEmpty() || failed ? "needs" : "working",
                                    t.value("title").toString().isEmpty() ? t.value("role").toString() : t.value("title").toString(), updated.value(id), asks);
            row["role"] = t.value("role");
            row["status"] = t.value("status");
            if (failed)
                row["error"] = tr("Stopped with an error");
            const QVariantMap h = helper(id);
            if (h.value("total").toInt() > 0)
                row["steps"] = QVariantMap{{"done", h.value("done")}, {"total", h.value("total")}, {"now", h.value("current")}};
            rows << row;
        }
        for (const QVariant &pv : m_allPulls.value(pid)) {
            QVariantMap pr = pv.toMap();
            const QString checks = pr.value("checks").toString();
            if (pr.value("state") != "open" || pr.value("draft").toBool() || pr.value("conflict").toBool() || pr.value("changes_requested").toBool()
                || (checks != "passing" && checks != "none"))
                continue;
            pr["project_id"] = pid;
            QVariantMap row = rowOf("pull", pr.value("repo").toString() + "#" + pr.value("number").toString(), "ready", pr.value("title").toString(), pr.value("updated").toLongLong());
            row["pulls"] = QVariantList{pr};
            rows << row;
        }
        for (const QVariant &av : std::as_const(m_automations)) {
            const QVariantMap a = av.toMap(), last = a.value("last").toMap();
            if (a.value("project_id") != pid || !a.value("enabled").toBool() || !a.value("failing").toBool())
                continue;
            QVariantMap row = rowOf("automation", a.value("id").toString(), "needs", a.value("name").toString(), std::max(last.value("ended").toLongLong(), last.value("started").toLongLong()));
            row["error"] = last.value("error");
            rows << row;
        }
        for (const QVariant &fv : std::as_const(m_feed)) {
            const QVariantMap f = fv.toMap();
            if (f.value("project_id") == pid && f.value("kind") == "alert" && f.value("severity") == "urgent" && !f.value("read").toBool())
                rows << rowOf("alert", f.value("id").toString(), "needs", f.value("title").toString(), f.value("updated").toLongLong());
        }
        sortRows(rows);
        QVariantMap counts{{"needs", 0}, {"ready", 0}, {"new", 0}, {"working", 0}};
        for (const QVariant &r : std::as_const(rows)) {
            const QString group = r.toMap().value("group").toString();
            counts[group] = counts.value(group).toInt() + 1;
            latest = std::max(latest, r.toMap().value("updated").toLongLong());
        }
        projects << QVariantMap{{"project_id", pid}, {"chat", main}, {"counts", counts}, {"rows", rows.mid(0, kRows)},
                                {"more", std::max(0, int(rows.size()) - kRows)}, {"updated", latest}};
    }
    sortProjects(projects);
    const QVariantMap next{{"projects", projects}};
    if (next == m_workAll)
        return;
    m_workAll = next;
    m_workAllError.clear();
    emit workAllChanged();
}
