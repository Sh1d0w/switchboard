#include "switchboard_tests.h"

void SwitchboardTests::threadModelUpdatesRowsInPlace() {
    ThreadModel m;
    auto row = [](const char *key, const char *state = "idle") {
        return QVariantMap{{"key", key}, {"threadId", key}, {"agentState", state}};
    };
    m.update({row("p"), row("a"), row("b")});
    QSignalSpy reset(&m, &QAbstractItemModel::modelReset);
    QSignalSpy changed(&m, &QAbstractItemModel::dataChanged);
    QSignalSpy inserted(&m, &QAbstractItemModel::rowsInserted);
    QSignalSpy removed(&m, &QAbstractItemModel::rowsRemoved);
    m.update({row("p"), row("a", "working"), row("b")}); // a state change: one row signalled
    QCOMPARE(changed.count(), 1);
    QCOMPARE(m.data(m.index(1), ThreadModel::StateRole).toString(), QString("working"));
    m.update({row("p"), row("a", "working"), row("c"), row("b")}); // a helper appears
    QCOMPARE(inserted.count(), 1);
    QCOMPARE(m.data(m.index(2), ThreadModel::IdRole).toString(), QString("c"));
    m.update({row("p"), row("a", "working"), row("b")}); // it's archived
    QCOMPARE(removed.count(), 1);
    m.update({row("p")}); // the project collapses
    QCOMPARE(removed.count(), 3);
    QCOMPARE(reset.count(), 0);
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.data(m.index(0), ThreadModel::DepthRole).toInt(), 0); // typed default
    // what deleting takes along: typed too, so the sidebar's required properties fit
    QCOMPARE(m.data(m.index(0), ThreadModel::HelpersRole).typeId(), QMetaType::Int);
    QCOMPARE(m.data(m.index(0), ThreadModel::UnsavedRole).typeId(), QMetaType::Bool);
    m.update({row("b"), row("a")});
    m.update({row("a"), row("b")}); // only a real reorder resets
    QCOMPARE(reset.count(), 1);
    QCOMPARE(m.data(m.index(0), ThreadModel::IdRole).toString(), QString("a"));
}

// A list rebuilt from a new array keeps the rows that stay (their data is updated in place,
// and only when it differs) and touches only what comes, goes or moves: no reset, so a
// view keeps its delegates (and a hovered row its light) while data streams in.
void SwitchboardTests::keyedModelKeepsTheRowsThatStay() {
    KeyedModel m;
    m.setKey("id");
    QSignalSpy reset(&m, &QAbstractItemModel::modelReset), inserted(&m, &QAbstractItemModel::rowsInserted),
        removed(&m, &QAbstractItemModel::rowsRemoved), moved(&m, &QAbstractItemModel::rowsMoved),
        changed(&m, &QAbstractItemModel::dataChanged);
    auto row = [](const char *id, int n) { return QVariant(QVariantMap{{"id", id}, {"n", n}}); };
    auto ids = [&] {
        QStringList out;
        for (int i = 0; i < m.rowCount(); ++i)
            out << m.data(m.index(i), KeyedModel::DataRole).toMap().value("id").toString();
        return out.join(",");
    };
    m.setRows({row("a", 1), row("b", 1), row("c", 1)});
    QCOMPARE(ids(), QString("a,b,c"));
    QCOMPARE(inserted.count(), 3);
    m.setRows({row("a", 1), row("b", 1), row("c", 1)}); // the same again: nothing
    QCOMPARE(changed.count(), 0);
    m.setRows({row("a", 1), row("b", 2), row("c", 1)}); // one row's data: that row, in place
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed[0][0].toModelIndex().row(), 1);
    QCOMPARE(m.data(m.index(1), KeyedModel::DataRole).toMap().value("n").toInt(), 2);
    m.setRows({row("b", 2), row("c", 1)}); // one goes
    QCOMPARE(removed.count(), 1);
    QCOMPARE(ids(), QString("b,c"));
    m.setRows({row("d", 1), row("b", 2), row("c", 1), row("e", 1)}); // some come
    QCOMPARE(inserted.count(), 5);
    QCOMPARE(ids(), QString("d,b,c,e"));
    m.setRows({row("e", 1), row("d", 1), row("b", 2), row("c", 1)}); // one moves
    QCOMPARE(moved.count(), 1);
    QCOMPARE(ids(), QString("e,d,b,c"));
    QCOMPARE(inserted.count(), 5);
    QCOMPARE(removed.count(), 1);
    m.setRows({row("c", 3), row("x", 1), row("e", 1)}); // all at once
    QCOMPARE(ids(), QString("c,x,e"));
    QCOMPARE(m.data(m.index(0), KeyedModel::DataRole).toMap().value("n").toInt(), 3);
    QCOMPARE(m.property("count").toInt(), 3);
    QCOMPARE(reset.count(), 0);
    // several fields name a row; rows without a key, or with one seen already, go by place
    KeyedModel prs;
    prs.setKey("repo,number");
    prs.setRows({QVariantMap{{"repo", "a"}, {"number", 1}}, QVariantMap{{"repo", "b"}, {"number", 1}}, QVariantMap{{"repo", "a"}, {"number", 1}}, QVariantMap{}});
    QCOMPARE(prs.rowCount(), 4);
    QSignalSpy prsInserted(&prs, &QAbstractItemModel::rowsInserted), prsRemoved(&prs, &QAbstractItemModel::rowsRemoved);
    prs.setRows({QVariantMap{{"repo", "a"}, {"number", 1}, {"state", "merged"}}, QVariantMap{{"repo", "b"}, {"number", 1}}, QVariantMap{{"repo", "a"}, {"number", 1}}, QVariantMap{}});
    QCOMPARE(prsInserted.count() + prsRemoved.count(), 0);
    QCOMPARE(prs.data(prs.index(0), KeyedModel::DataRole).toMap().value("state").toString(), QString("merged"));
    // plain values name themselves (memory's file paths)
    KeyedModel files;
    files.setRows({QString("RULES.md"), QString("MEMORY.md")});
    QSignalSpy filesRemoved(&files, &QAbstractItemModel::rowsRemoved);
    files.setRows({QString("RULES.md"), QString("facts/a.md"), QString("MEMORY.md")});
    QCOMPARE(filesRemoved.count(), 0);
    QCOMPARE(files.data(files.index(1), KeyedModel::DataRole).toString(), QString("facts/a.md"));
}

// A chat that waits to run (messages queued, not yet taken) shows in the list as queued,
// even when it had finished or was archived: it's about to work again.
// After a reconnect (a sleep, a timeout) the chat list is read again: a chat deleted
// meanwhile goes (its thread_deleted may predate the replay), one made while the list was
// on its way stays, and one the stream told a newer status of keeps it but takes the
// list's title and model. A chat the server answers 404 for when opened goes too.
void SwitchboardTests::reconnectResyncsChats() {
    MockGitHost host;
    host.getDelayMs = 150;
    host.custom = [](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.method == "GET" && r.path == "/threads") {
            out = R"([{"id":"m0","project_id":"pj","parent_id":"","kind":"orchestrator","title":"Renamed","model_id":"pv/new","status":"idle","updated":10,"pending":0},
                          {"id":"h1","project_id":"pj","parent_id":"m0","kind":"sub","title":"Kept","model_id":"pv/a","status":"idle","updated":10,"pending":0},
                          {"id":"h4","project_id":"pj","parent_id":"m0","kind":"sub","title":"Deleted meanwhile","model_id":"pv/a","status":"idle","updated":10,"pending":0},
                          {"id":"h5","project_id":"pj","parent_id":"m0","kind":"sub","title":"Old name","model_id":"pv/a","status":"idle","updated":10,"pending":0}])";
            return true;
        }
        if (r.method == "GET" && r.path == "/threads/h1") {
            status = 404;
            out = R"({"error":"not found"})";
            return true;
        }
        if (r.method == "GET") {
            out = r.path == "/inbox" || r.path == "/projects" ? "[]" : "{}";
            return true;
        }
        return false;
    };
    Backend b(host.url());
    b.m_baseChecked = true;
    auto chat = [&](const char *id, const char *parent, const char *title, const char *status, qint64 updated) {
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "pj"}, {"parent_id", parent}, {"kind", parent[0] ? "sub" : "orchestrator"},
                                           {"title", title}, {"status", status}, {"updated", updated}, {"model_id", "pv/a"}, {"pending", 0}});
    };
    chat("m0", "", "Old title", "running", 20); // the stream's newer status
    chat("h1", "m0", "Kept", "idle", 5);
    chat("h2", "m0", "Deleted while asleep", "running", 5);
    chat("h4", "m0", "Deleted meanwhile", "idle", 5);
    chat("h5", "m0", "Old name", "idle", 5);
    b.m_lastEventId = 50;
    b.resync();
    chat("h3", "m0", "Made meanwhile", "starting", 30); // (its thread event came before the list)
    // while the list is on its way: h4 is deleted and h5 renamed (the list predates both)
    b.handleEvent({{"id", 51}, {"type", "thread_deleted"}, {"payload", QVariantMap{{"id", "h4"}}}});
    b.handleEvent({{"id", 52}, {"type", "thread"}, {"thread_id", "h5"},
                   {"payload", QVariantMap{{"id", "h5"}, {"project_id", "pj"}, {"parent_id", "m0"}, {"kind", "sub"}, {"title", "New name"}, {"status", "idle"}, {"updated", 6}}}});
    QTRY_VERIFY(!b.m_threads.contains("h2"));
    QVERIFY(b.m_threads.contains("h3"));
    QVERIFY(!b.m_threads.contains("h4")); // not brought back by the older list
    QCOMPARE(b.m_threads.value("h5").toMap().value("title").toString(), QString("New name"));
    const QVariantMap m0 = b.m_threads.value("m0").toMap();
    QCOMPARE(m0.value("status").toString(), QString("running"));
    QCOMPARE(m0.value("title").toString(), QString("Renamed"));
    QCOMPARE(m0.value("model_id").toString(), QString("pv/new"));
    b.selectThread("h1");
    QTRY_VERIFY(!b.m_threads.contains("h1"));
}

// The live case (2026-12-09): an idle coordinator whose only agent works got that agent's
// held mid-turn message (starts_turn false), and showed "Queued" until the agent's report
// started its turn. Held news (and a message to a coordinator the user stopped) starts no
// turn: not queued; the report that does is; an older server's event (no starts_turn) is
// counted as before.
void SwitchboardTests::heldAgentMessageNotQueued() {
    Backend b("http://127.0.0.1:1");
    auto chat = [&](const char *id, const char *parent, const char *status) {
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "pj"}, {"parent_id", parent}, {"kind", parent[0] ? "sub" : "orchestrator"},
                                           {"title", id}, {"status", status}, {"pending", 0}, {"created", qint64(id[1])}, {"branch", ""}});
    };
    chat("m0", "", "idle");
    chat("h1", "m0", "running");
    b.m_projects = {QVariantMap{{"id", "pj"}, {"name", "Demo"}}};
    b.m_expanded.insert("pj");
    auto state = [&](const char *id) { return b.stateOf(b.m_threads.value(id).toMap(), 0); };
    auto message = [&](const char *to, const char *kind, const QVariantMap &extra) {
        QVariantMap p{{"from", "h1"}, {"to", to}, {"kind", kind}, {"text", "PR #2 is ready for review"}};
        p.insert(extra);
        b.handleEvent({{"type", "agent_message"}, {"thread_id", to}, {"payload", p}});
    };
    message("m0", "agent", {{"starts_turn", false}}); // held: the agent still works
    QCOMPARE(b.m_threads.value("m0").toMap().value("pending").toInt(), 0);
    QCOMPARE(state("m0"), QString("idle"));
    b.rebuildTree();
    for (const auto &v : b.m_threadModel.rows())
        if (v.toMap().value("threadId") == "m0")
            QVERIFY(v.toMap().value("agentState").toString() != "queued");
    message("m0", "report", {}); // the report starts the coordinator's turn: queued until it runs
    QCOMPARE(state("m0"), QString("queued"));
    b.handleEvent({{"type", "status"}, {"thread_id", "m0"}, {"ts", 5}, {"payload", QVariantMap{{"status", "running"}}}});
    QCOMPARE(state("m0"), QString("working"));
    b.handleEvent({{"type", "status"}, {"thread_id", "m0"}, {"ts", 6}, {"payload", QVariantMap{{"status", "stopped"}, {"pending", 0}}}});
    message("m0", "agent", {{"starts_turn", false}}); // the user stopped it: a note for its next turn
    QCOMPARE(state("m0"), QString("stopped"));
    b.handleEvent({{"type", "status"}, {"thread_id", "m0"}, {"ts", 7}, {"payload", QVariantMap{{"status", "idle"}, {"pending", 0}}}});
    message("m0", "agent", {}); // an older server: counted as before
    QCOMPARE(state("m0"), QString("queued"));
}

void SwitchboardTests::queuedChatListed() {
    QmlHarness h(300, 360);
    Backend &b = h.backend;
    auto chat = [&](const char *id, const char *parent, const char *title, const char *status, int pending, bool archived) {
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "pj"}, {"parent_id", parent}, {"kind", parent[0] ? "sub" : "orchestrator"},
                                           {"role", "implementer"}, {"title", title}, {"status", status}, {"pending", pending},
                                           {"archived", archived}, {"created", qint64(id[1])}, {"branch", ""}});
    };
    chat("m0", "", "Demo", "running", 0, false);
    chat("h1", "m0", "Fix login", "running", 0, false);
    chat("h2", "m0", "Add audit log", "idle", 1, false);
    chat("h3", "m0", "Retry uploads", "idle", 2, true); // archived, then given more work
    chat("h5", "m0", "Reporting", "done", 1, false); // reported, and given messages mid-turn: not queued
    chat("h4", "m0", "Old work", "done", 0, true);
    b.m_projects = {QVariantMap{{"id", "pj"}, {"name", "Demo"}}};
    b.m_projectId = "pj";
    b.m_expanded.insert("pj");
    b.rebuildTree();
    QHash<QString, QString> state;
    for (const auto &v : b.m_threadModel.rows()) {
        const QVariantMap r = v.toMap();
        if (r.value("rowType") == "agent")
            state.insert(r.value("threadId").toString(), r.value("agentState").toString());
    }
    QCOMPARE(state.value("h2"), QString("queued"));
    QCOMPARE(state.value("h3"), QString("queued")); // listed, not left in the archive
    QCOMPARE(state.value("h5"), QString("done"));
    b.handleEvent({{"type", "interjected"}, {"thread_id", "h2"}, {"payload", QVariantMap{{"mail_ids", QVariantList{1}}}}});
    b.rebuildTree();
    for (const auto &v : b.m_threadModel.rows())
        if (v.toMap().value("threadId") == "h2" && v.toMap().value("rowType") == "agent")
            QCOMPARE(v.toMap().value("agentState").toString(), QString("idle")); // took its message mid-turn
    // a turn that ends before it runs (its container exits while starting) leaves no
    // "running" to clear the count: the server's count in the status event does
    auto stateOf = [&](const char *id) {
        b.rebuildTree();
        for (const auto &v : b.m_threadModel.rows())
            if (v.toMap().value("threadId") == id && v.toMap().value("rowType") == "agent")
                return v.toMap().value("agentState").toString();
        return QString();
    };
    b.handleEvent({{"type", "status"}, {"thread_id", "h3"}, {"ts", 5}, {"payload", QVariantMap{{"status", "starting"}}}});
    b.handleEvent({{"type", "status"}, {"thread_id", "h3"}, {"ts", 6}, {"payload", QVariantMap{{"status", "stopped"}, {"pending", 0}}}});
    QCOMPARE(b.m_threads.value("h3").toMap().value("pending").toInt(), 0);
    QVERIFY(stateOf("h3") != "queued");
    b.handleEvent({{"type", "status"}, {"thread_id", "h3"}, {"ts", 7}, {"payload", QVariantMap{{"status", "stopped"}, {"pending", 1}}}});
    QCOMPARE(stateOf("h3"), QString("queued")); // stopped with its message still waiting
    b.handleEvent({{"type", "status"}, {"thread_id", "h3"}, {"ts", 8}, {"payload", QVariantMap{{"status", "idle"}}}}); // an older server: kept
    QCOMPARE(stateOf("h3"), QString("queued"));
    QVERIFY(!state.contains("h4"));
    // an agent that asked the user and waits for the answer: "needs you", over working and queued
    b.m_inbox = {QVariantMap{{"id", "ib_q"}, {"kind", "question"}, {"project_id", "pj"}, {"thread_id", "h1"}, {"body", "Which one?"}},
                 QVariantMap{{"id", "ib_q2"}, {"kind", "question"}, {"project_id", "pj"}, {"thread_id", "h2"}, {"body", "And this?"}}};
    b.rebuildTree();
    for (const auto &v : b.m_threadModel.rows())
        if (v.toMap().value("rowType") == "agent" && (v.toMap().value("threadId") == "h1" || v.toMap().value("threadId") == "h2"))
            QCOMPARE(v.toMap().value("agentState").toString(), QString("needs"));
    QVERIFY(h.load("import QtQuick\nRectangle { color: Ui.sidebar; Sidebar { anchors.fill: parent } }"));
    QTRY_VERIFY(h.texts().contains("Retry uploads"));
    QVERIFY(h.texts().contains("needs you"));
    h.shot("sidebar-queued");
}

// At start the sidebar's rows arrive over several quick rebuilds (projects, then their chats,
// then the inbox): rows inserted while others move must still end fully shown, never stuck
// faded or invisible half way through their fade-in.
void SwitchboardTests::sidebarRowsEndFullyShownAfterQuickRebuilds() {
    AppHarness h("http://127.0.0.1:1", "dark", 300, 520);
    Backend &b = h.backend;
    QVERIFY(h.load("Rectangle { color: Ui.sidebar; Sidebar { anchors.fill: parent } }"));
    const QStringList names{"QualiBooth", "Switchboard", "Personal", "Horeca", "Senteca"};
    auto addProject = [&](int i) {
        const QString pid = "p" + QString::number(i), mid = "m" + QString::number(i);
        b.m_projects.prepend(QVariantMap{{"id", pid}, {"name", names[i]}}); // (above the others: they move)
        b.m_threads.insert(mid, QVariantMap{{"id", mid}, {"project_id", pid}, {"parent_id", ""}, {"kind", "orchestrator"}, {"title", names[i]},
                                            {"status", "idle"}, {"created", 10 - i}, {"branch", ""}});
        b.m_expanded.remove(pid);
    };
    // the way a start goes: rows arrive a few frames apart, each moving the others while they
    // still fade in
    for (int i = 0; i < names.size(); ++i) {
        addProject(i);
        b.rebuildTree();
        QTest::qWait(60);
    }
    QTest::qWait(1200); // (every transition has ended)
    int shown = 0;
    for (QQuickItem *n : itemsNamed(h.view.contentItem(), "projectName")) {
        if (!n->isVisible())
            continue;
        qreal opacity = 1;
        for (QQuickItem *i = n; i; i = i->parentItem())
            opacity *= i->opacity();
        QVERIFY2(qFuzzyCompare(opacity, 1.0), qPrintable(n->property("text").toString() + " at opacity " + QString::number(opacity)));
        ++shown;
    }
    QCOMPARE(shown, names.size());
}

// Spawns the agent limit refused, still pending: a muted row each after the coordinator's
// agents (before other top-level chats), with the role, how long it has waited and its
// task's first line; a pending_spawn event reloads them; drop asks once more, then DELETEs
// and the row goes. An older server without the list shows none. Picture with SB_SHOTS.
void SwitchboardTests::pendingSpawnsInSidebar() {
    MockGitHost host;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QJsonArray pending{
        QJsonObject{{"id", "ps_1"}, {"project_id", "ps"}, {"thread_id", "ms"}, {"role", "reviewer"}, {"task", "Review PR #36 for the login flow\nThen check the tests."},
                    {"refusals", 2}, {"created", now - 12 * 60000}, {"updated", now}},
        QJsonObject{{"id", "ps_2"}, {"project_id", "ps"}, {"thread_id", "ms"}, {"role", "docs-writer"}, {"task", "Document the pending spawns view"},
                    {"refusals", 1}, {"created", now - 20000}, {"updated", now}},
    };
    bool older = false; // an older server: no list
    host.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.path == "/pending-spawns" && req.method == "GET") {
            if (older) {
                status = 404;
                body = R"({"error":"not found"})";
            } else {
                body = QJsonDocument(pending).toJson();
            }
            return true;
        }
        if (req.path.startsWith("/pending-spawns/") && req.method == "DELETE") {
            const QString id = req.path.mid(16);
            for (int i = 0; i < pending.size(); ++i)
                if (pending[i].toObject()["id"].toString() == id) {
                    pending.removeAt(i);
                    body = R"({"ok":true})";
                    return true;
                }
            status = 404;
            body = R"({"error":"not found"})";
            return true;
        }
        return false;
    };
    AppHarness h(host.url(), "dark", 300, 400);
    Backend &b = h.backend;
    auto chat = [&](const char *id, const char *parent, const char *kind, const char *title, const char *status, qint64 created) {
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "ps"}, {"parent_id", parent}, {"kind", kind}, {"role", "implementer"},
                                           {"title", title}, {"status", status}, {"created", created}, {"branch", ""}});
    };
    chat("ms", "", "orchestrator", "Switchboard", "running", 1);
    chat("h1", "ms", "sub", "Fix the login redirect", "running", 2);
    chat("h2", "ms", "sub", "Add the audit log", "running", 3);
    chat("solo", "", "chat", "A chat of its own", "idle", 4);
    b.m_projects = {QVariantMap{{"id", "ps"}, {"name", "Switchboard"}}};
    b.m_projectId = "ps";
    b.m_threadId = "ms";
    b.m_expanded.insert("ps");
    b.loadPendingSpawns();
    QTRY_COMPARE(b.m_pendingSpawns.size(), 2);
    b.rebuildTree();
    QStringList order;
    QVariantMap first;
    for (const auto &v : b.m_threadModel.rows()) {
        const QVariantMap r = v.toMap();
        order << r.value("key").toString();
        if (r.value("key") == "w:ps_1")
            first = r;
    }
    QCOMPARE(order, (QStringList{"p:ps", "t:h1", "t:h2", "w:ps_1", "w:ps_2", "t:solo"}));
    QCOMPARE(first.value("rowType").toString(), QString("pending"));
    QCOMPARE(first.value("title").toString(), QString("reviewer"));
    QCOMPARE(first.value("detail").toString(), QString("Review PR #36 for the login flow")); // the first line
    QCOMPARE(first.value("pendingId").toString(), QString("ps_1"));
    QCOMPARE(first.value("count").toInt(), 2);

    QVERIFY(h.load("Rectangle { color: Ui.sidebar; Sidebar { anchors.fill: parent } }"));
    QTRY_VERIFY(h.texts().contains("reviewer"));
    QVERIFY(h.texts().contains("Review PR #36 for the login flow"));
    QVERIFY(!h.texts().contains("Then check the tests."));
    QVERIFY(h.texts().contains("waiting · 12m"));
    QVERIFY(h.texts().split("\n").contains("waiting")); // (under a minute: no time yet)
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
    h.shot("sidebar-pending-spawns");

    // a pending_spawn event (a new one refused) reloads the list
    pending.append(QJsonObject{{"id", "ps_3"}, {"project_id", "ps"}, {"thread_id", "ms"}, {"role", "tester"}, {"task", "Test the logout"},
                               {"refusals", 1}, {"created", now}, {"updated", now}});
    b.handleEvent({{"id", 10}, {"type", "pending_spawn"}, {"project_id", "ps"}, {"thread_id", "ms"},
                   {"payload", QVariantMap{{"action", "added"}, {"id", "ps_3"}, {"role", "tester"}}}});
    QTRY_VERIFY(h.texts().contains("tester"));

    // drop: the first click arms it, a second one (not a double click) drops it
    QQuickItem *row = nullptr;
    for (QQuickItem *r : itemsNamed(h.view.contentItem(), "pendingRow"))
        for (QQuickItem *t : itemsNamed(r, "pendingRole"))
            if (t->property("text") == "reviewer")
                row = r;
    QVERIFY(row);
    QTest::mouseMove(&h.view, row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint());
    QQuickItem *drop = itemsNamed(row, "dropPending").value(0);
    QVERIFY(drop);
    QTRY_VERIFY(drop->isVisible() && drop->parentItem()->parentItem()->opacity() > 0.99);
    h.click(drop);
    QQuickItem *confirm = itemsNamed(row, "dropPendingConfirm").value(0);
    QTRY_VERIFY(confirm && confirm->isVisible());
    QCOMPARE(host.count("DELETE", "/pending-spawns/ps_1"), 0);
    h.shot("sidebar-pending-spawn-drop");
    QTest::qWait(550);
    h.click(confirm);
    QTRY_COMPARE(host.count("DELETE", "/pending-spawns/ps_1"), 1);
    QTRY_VERIFY(!h.texts().contains("reviewer"));
    QVERIFY(h.texts().contains("docs-writer"));
    QCOMPARE(host.count("DELETE", "/pending-spawns/ps_2"), 0);

    // the coordinator's chat deleted: the server drops its pending spawns without a
    // pending_spawn event; thread_deleted reloads the list
    pending = QJsonArray{};
    b.handleEvent({{"id", 11}, {"type", "thread_deleted"}, {"project_id", "ps"}, {"thread_id", "h2"}, {"payload", QVariantMap{{"id", "h2"}}}});
    QTRY_VERIFY(!h.texts().contains("docs-writer"));
    QTRY_VERIFY(b.m_pendingSpawns.isEmpty());

    // an older server: no list, nothing shown, no toast
    QSignalSpy toasts(&b, &Backend::toast);
    older = true;
    b.m_pendingSpawns.clear();
    b.loadPendingSpawns();
    QTRY_VERIFY(host.count("GET", "/pending-spawns") >= 4);
    QTest::qWait(200);
    QVERIFY(b.m_pendingSpawns.isEmpty());
    QCOMPARE(toasts.count(), 0);
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// A bulk delete says why it left chats, by the server's codes, or without them as an older
// server's: those are in use.
void SwitchboardTests::deleteArchivedSaysWhatItKept() {
    MockGitHost host;
    QByteArray answer;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (!r.path.endsWith("/archive/delete"))
            return false;
        body = answer;
        return true;
    };
    Backend b(host.url());
    const auto from = [](const char *project) { return QVariantList{QVariantMap{{"project", project}, {"ids", QVariantList{"a", "b"}}}}; };
    QSignalSpy toast(&b, &Backend::toast);
    for (const auto &[body, words] : std::initializer_list<std::pair<const char *, const char *>>{
             {R"({"deleted":["a","b"],"skipped":[]})", "Deleting 2 archived chats"},
             {R"({"deleted":["a","b","a1"],"skipped":[]})", "Deleting 2 archived chats, with 1 agent"},
             {R"({"deleted":["a"],"skipped":[{"id":"b","reason":"it holds unsaved work","code":"unsaved"}]})", "Deleting 1 archived chat · 1 kept: it holds unsaved work"},
             {R"({"deleted":[],"skipped":[{"id":"a","code":"unsaved"},{"id":"b","code":"unsaved"},{"id":"c","code":"unknown"},{"id":"d","code":"working"}]})",
              "No archived chats to delete · 4 kept: 2 with unsaved work, 1 whose work couldn't be checked, 1 in use"},
             {R"({"deleted":[],"skipped":[{"id":"a"},{"id":"b"}]})", "No archived chats to delete · 2 kept: 2 in use"}}) {
        answer = body;
        toast.clear();
        b.deleteArchived(from("pj"));
        QTRY_COMPARE(toast.size(), 1);
        QCOMPARE(toast.at(0).at(0).toString(), QString::fromUtf8(words));
        if (!answer.contains("\"deleted\":[]"))
            b.handleEvent({{"type", "archive_deleted"}, {"project_id", "pj"}, {"payload", QVariantMap{{"deleted", 1}}}});
        QCOMPARE(toast.size(), 1);
    }
    toast.clear();
    const QVariantMap after{{"type", "archive_deleted"}, {"project_id", "pj"}, {"payload", QVariantMap{{"deleted", 1}, {"skipped", QVariantList{
        QVariantMap{{"id", "a"}, {"code", "unmerged"}}, QVariantMap{{"id", "b"}, {"code", "changed"}}}}}}};
    b.handleEvent(after);
    QCOMPARE(toast.at(0).at(0).toString(), QString("2 archived chats weren't deleted: 1 with work that isn't merged, 1 that changed meanwhile, or failed"));
    // ... by itself, as another device's delete: nothing of an earlier one's comes with it
    QVariantMap ended = after;
    ended["payload"] = QVariantMap{{"deleted", 1}, {"skipped", QVariantList()}};
    const auto alone = [&] {
        toast.clear();
        b.handleEvent(after);
        QCOMPARE(toast.size(), 1);
        QVERIFY2(toast.at(0).at(0).toString().startsWith("2 archived"), qPrintable(toast.at(0).at(0).toString()));
    };
    answer = R"({"deleted":["a"],"skipped":[{"id":"c","code":"unsaved"}]})";
    for (const bool first : {true, false}) { // (the event before the answer, and after it)
        toast.clear();
        b.deleteArchived(from("pj"));
        if (first) b.handleEvent(ended);
        QTRY_COMPARE(toast.size(), 1);
        if (!first) b.handleEvent(ended);
        QCOMPARE(toast.size(), 1);
        alone();
    }
    // two projects at once: each its own
    toast.clear();
    b.deleteArchived(from("pj"));
    b.deleteArchived(from("pj2"));
    b.handleEvent(after);
    QTRY_COMPARE(toast.size(), 2);
    QStringList said{toast.at(0).at(0).toString(), toast.at(1).at(0).toString()};
    said.sort();
    QVERIFY2(said.at(0).contains(" 1 kept: ") && said.at(1).contains(" 3 kept: "), qPrintable(said.join("\n")));
    ended["project_id"] = "pj2";
    b.handleEvent(ended);
    // one project twice before the first ended: each event counts what both kept, a chat once
    answer = R"({"deleted":["a","b","d"],"skipped":[{"id":"c","code":"unsaved"}]})";
    toast.clear();
    b.deleteArchived(from("pj"));
    b.deleteArchived(from("pj"));
    QTRY_COMPARE(toast.size(), 2);
    for (int i = 0; i < 2; ++i) {
        b.handleEvent(after);
        QVERIFY2(toast.last().at(0).toString().startsWith("3 archived"), qPrintable(toast.last().at(0).toString()));
    }
    alone();
    // ... both events before either answer
    toast.clear();
    b.deleteArchived(from("pj"));
    b.deleteArchived(from("pj"));
    b.handleEvent(after);
    b.handleEvent(after);
    QTRY_COMPARE(toast.size(), 2);
    alone();
    // ... and not one the first kept and the second deleted
    toast.clear();
    b.deleteArchived(from("pj"));
    QTRY_COMPARE(toast.size(), 1);
    b.handleEvent({{"type", "thread_deleted"}, {"project_id", "pj"}, {"payload", QVariantMap{{"id", "c"}}}});
    b.handleEvent(after);
    QVERIFY2(toast.last().at(0).toString().startsWith("2 archived"), qPrintable(toast.last().at(0).toString()));
    // the event can come just before the answer or just after it: the last toast tells both
    answer = R"({"deleted":["a","b","d"],"skipped":[{"id":"c","code":"unsaved"}]})";
    toast.clear();
    b.deleteArchived(from("pj"));
    b.handleEvent(after);
    QTRY_COMPARE(toast.size(), 1);
    QCOMPARE(toast.at(0).at(0).toString(), QString::fromUtf8("Deleting 1 archived chat · 3 kept: 1 with unsaved work, 1 with work that isn't merged, 1 that changed meanwhile, or failed"));
    toast.clear();
    b.deleteArchived(from("pj"));
    QTRY_COMPARE(toast.size(), 1);
    b.handleEvent(after);
    QCOMPARE(toast.last().at(0).toString(), QString("3 archived chats weren't deleted: 1 with unsaved work, 1 with work that isn't merged, 1 that changed meanwhile, or failed"));
}

// A pending spawn follows the agents of the chat that asked: the main chat's at the first
// indent, another top-level coordinator's after its own agents, one level in; one whose
// chat isn't listed (archived) after the main chat's. Another project's stay there.
void SwitchboardTests::pendingSpawnsFollowTheirChat() {
    Backend b("http://127.0.0.1:1");
    auto chat = [&](const char *id, const char *parent, const char *kind, qint64 created, bool archived = false) {
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "pj"}, {"parent_id", parent}, {"kind", kind}, {"role", "r"},
                                           {"title", id}, {"status", "idle"}, {"created", created}, {"archived", archived}, {"branch", ""}});
    };
    chat("main", "", "orchestrator", 1);
    chat("h1", "main", "sub", 2);
    chat("co2", "", "orchestrator", 3);
    chat("k1", "co2", "sub", 4);
    chat("solo", "", "chat", 5);
    chat("old", "", "orchestrator", 6, true);
    auto ps = [](const char *id, const char *pid, const char *asker, qint64 created) {
        return QVariantMap{{"id", id}, {"project_id", pid}, {"thread_id", asker}, {"role", "x"}, {"task", "t"}, {"refusals", 1}, {"created", created}};
    };
    b.m_pendingSpawns = {ps("ps_a", "pj", "co2", 10), ps("ps_b", "pj", "main", 11), ps("ps_c", "pj", "old", 12), ps("ps_d", "other", "z", 13)};
    b.m_projects = {QVariantMap{{"id", "pj"}, {"name", "P"}}};
    b.m_expanded.insert("pj");
    b.rebuildTree();
    QStringList order;
    QHash<QString, int> depth;
    for (const auto &v : b.m_threadModel.rows()) {
        order << v.toMap().value("key").toString();
        depth.insert(order.last(), v.toMap().value("depth").toInt());
    }
    QCOMPARE(order, (QStringList{"p:pj", "t:h1", "w:ps_b", "w:ps_c", "t:co2", "t:k1", "w:ps_a", "t:solo"}));
    QCOMPARE(depth.value("w:ps_b"), 1);
    QCOMPARE(depth.value("w:ps_c"), 1);
    QCOMPARE(depth.value("w:ps_a"), 2);
}

// Several projects in the sidebar (pictures with SB_SHOTS): the open one, one with an unread
// main chat, an idle one, a stopped one that needs you, and an unread one with a long name.
// Every name reads alike, at full strength; unread is a dot just after the name.
void SwitchboardTests::sidebarProjectNames() {
    AppHarness h("http://127.0.0.1:1", "dark", 300, 440);
    Backend &b = h.backend;
    auto chat = [&](const char *id, const char *pid, const char *parent, const char *title, const char *status, int pending, bool unread, qint64 created) {
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", pid}, {"parent_id", parent}, {"kind", parent[0] ? "sub" : "orchestrator"},
                                           {"role", "implementer"}, {"title", title}, {"status", status}, {"pending", pending}, {"unread", unread},
                                           {"created", created}, {"branch", ""}});
    };
    chat("mq", "pq", "", "QualiBooth", "idle", 0, true, 1);
    chat("ms", "ps", "", "Switchboard", "running", 0, false, 2);
    chat("hs", "ps", "ms", "Fix server-update banner", "idle", 1, false, 3);
    chat("mp", "pp", "", "Personal", "stopped", 0, false, 4);
    chat("mh", "ph", "", "Horeca", "idle", 0, false, 5);
    chat("ml", "pl", "", "A project with a rather long name", "idle", 0, true, 6);
    b.m_projects = {QVariantMap{{"id", "pq"}, {"name", "QualiBooth"}}, QVariantMap{{"id", "ps"}, {"name", "Switchboard"}},
                    QVariantMap{{"id", "pp"}, {"name", "Personal"}}, QVariantMap{{"id", "ph"}, {"name", "Horeca"}},
                    QVariantMap{{"id", "pl"}, {"name", "A project with a rather long name"}}};
    b.m_inbox = {QVariantMap{{"id", "ib_q"}, {"kind", "question"}, {"project_id", "pp"}, {"thread_id", "mp"}, {"body", "Which one?"}}};
    b.m_projectId = "ps";
    b.m_threadId = "hs";
    for (const char *p : {"pq", "pp", "ph", "pl"})
        b.m_expanded.remove(p);
    b.m_expanded.insert("ps");
    b.rebuildTree();
    QVERIFY(h.load("Rectangle { color: Ui.sidebar; Sidebar { anchors.fill: parent } }"));
    QTRY_VERIFY(h.texts().contains("Horeca"));
    QHash<QString, QQuickItem *> names;
    for (QQuickItem *n : itemsNamed(h.view.contentItem(), "projectName"))
        if (n->isVisible())
            names.insert(n->property("text").toString(), n);
    QCOMPARE(names.size(), 5);
    const QQuickItem *first = names.value("Personal");
    for (QQuickItem *n : std::as_const(names)) { // alike: no name dimmed or thinner than another
        QCOMPARE(n->property("color"), first->property("color"));
        QCOMPARE(n->property("font").value<QFont>().weight(), first->property("font").value<QFont>().weight());
    }
    QCOMPARE(first->property("color").value<QColor>(), QColor(h.theme->strong()));
    QStringList dotted;
    for (QQuickItem *n : std::as_const(names)) {
        QQuickItem *dot = nullptr;
        for (QQuickItem *s : n->parentItem()->childItems())
            if (s->objectName() == "unreadDot")
                dot = s;
        QVERIFY(dot);
        if (!dot->isVisible())
            continue;
        dotted << n->property("text").toString();
        // just after the name (a long one elides and keeps its dot in the row)
        QVERIFY(dot->x() >= n->x() + n->width());
        QVERIFY(dot->x() - (n->x() + n->width()) < 12);
        QVERIFY(dot->x() + dot->width() <= n->parentItem()->width());
    }
    dotted.sort();
    QCOMPARE(dotted, (QStringList{"A project with a rather long name", "QualiBooth"}));
    QVERIFY(names.value("A project with a rather long name")->property("truncated").toBool());
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
    h.shot("sidebar-project-names");
}

// Projects start closed: the arrow opens one's agents and stays open; a click on the row only
// goes to the project. The + beside the title makes one.
void SwitchboardTests::sidebarStartsWithProjectsOnly() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_expanded.clear(); // (as a first start)
    b.rebuildTree();
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    QQuickItem *side = w->findChild<QQuickItem *>("sidebar");
    QVERIFY(side);
    QTRY_VERIFY(textsIn(side).contains("Demo"));
    QVERIFY(!textsIn(side).contains("Fix the login form"));
    b.selectProject("pj_two");
    b.selectProject(mw.pid);
    QCoreApplication::processEvents();
    QVERIFY2(!textsIn(side).contains("Fix the login form"), "opening a project doesn't open its agents");
    b.toggleProject(mw.pid);
    QTRY_VERIFY(textsIn(side).contains("Fix the login form"));
    QCOMPARE(QSettings().value("sidebar/open").toStringList(), QStringList{mw.pid});
    b.toggleProject(mw.pid);
    QTRY_VERIFY(!textsIn(side).contains("Fix the login form"));
    QVERIFY(QSettings().value("sidebar/open").toStringList().isEmpty());
    QQuickItem *plus = w->findChild<QQuickItem *>("newProject");
    QTest::mouseClick(w, Qt::LeftButton, {}, middleOf(plus));
    QTRY_VERIFY(w->findChild<QObject *>("projectDlg")->property("opened").toBool());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// What's wrong or due is a line above Settings only while it lasts, and opens where it's
// settled; Operator turns a ring while it works, unless it waits for the user.
void SwitchboardTests::sidebarSaysWhatsWrongWhileItLasts() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    QQuickItem *side = w->findChild<QQuickItem *>("sidebar");
    const auto lines = [&] {
        QStringList out;
        for (const char *n : {"lineConnection", "lineMachine", "lineBackup", "lineUpdate"})
            for (QQuickItem *l : itemsNamed(side, n))
                if (l->isVisible()) out << l->property("text").toString();
        return out;
    };
    QTRY_COMPARE(lines(), QStringList());
    QVERIFY(!textsIn(side).contains("connected"));
    const QVariantMap disk{{"low", true}, {"free", 2000000000.0}};
    const QVariantList machines{QVariantMap{{"id", "local"}, {"name", ""}, {"online", true}, {"running", 4}, {"capacity", 4}}, QVariantMap{{"id", "m1"}, {"name", "nas"}, {"online", false}},
                                QVariantMap{{"id", "m7"}, {"name", "forge"}, {"online", true}, {"pressure", QVariantMap{{"level", "high"}, {"reason", "CPU"}}}},
                                QVariantMap{{"id", "m2"}, {"name", "studio"}, {"online", true}, {"disk", disk}}, QVariantMap{{"id", "m3"}, {"name", "lab"}, {"online", true}, {"capacity", 0}, {"running", 9}},
                                QVariantMap{{"id", "m4"}, {"name", "macbook"}, {"online", false}, {"outdated", QVariantMap{{"build", "1.25.0"}, {"arch", "arm64"}, {"self_update", true}}}},
                                QVariantMap{{"id", "m5"}, {"name", "mini"}, {"online", false}, {"outdated", QVariantMap{{"build", "1.25.0"}, {"arch", "arm64"}, {"self_update", true}, {"reason", "no answer"}}}},
                                QVariantMap{{"id", "m6"}, {"name", "pro"}, {"online", false}, {"outdated", QVariantMap{{"build", "1.25.0"}, {"arch", "arm64"}, {"self_update", false}}}}};
    const QVariantMap backup{{"warning", "The last backup failed: access denied"}, {"settings", QVariantMap{{"enabled", true}}}};
    double cpu = 97;
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path == "/machines") body = QJsonDocument(QJsonArray::fromVariantList(machines)).toJson();
        else if (r.path == "/backup") body = QJsonDocument(QJsonObject::fromVariantMap(backup)).toJson();
        else if (r.path == "/machines/m3/usage") body = QString(R"({"cpu":{"percent":%1,"cores":8},"memory":{"used":1,"total":16}})").arg(cpu).toUtf8();
        else if (r.path.endsWith("/usage") && r.path.startsWith("/machines/")) body = R"({"cpu":{"percent":3,"cores":8},"memory":{"used":1,"total":16}})";
        else return false;
        return true;
    };
    for (const char *path : {"/machines", "/backup"})
        QTRY_VERIFY(!b.m_loads.value(path).busy); // (a read from the start, answered without them)
    b.loadMachines();
    b.loadBackup();
    QTRY_COMPARE(lines(), QStringList({"The server is full", "nas is offline", "forge is overloaded", "studio is low on disk", "macbook is updating itself", "mini is waiting for its update",
                                       "pro is outdated", "Backups need attention"}));
    // overloaded: two readings in a row, and gone with a calm one
    const auto loadOf = [&] { return side->property("loads").value<QJSValue>().property("m3").toInt(); };
    QMetaObject::invokeMethod(side, "readLoads");
    QTRY_COMPARE(loadOf(), 1);
    QVERIFY(!lines().contains("lab is overloaded"));
    QMetaObject::invokeMethod(side, "readLoads");
    QTRY_VERIFY(lines().contains("lab is overloaded"));
    mw.shot(w, "sidebar-lines");
    cpu = 20;
    QMetaObject::invokeMethod(side, "readLoads");
    QTRY_VERIFY(!lines().contains("lab is overloaded"));
    QObject *settings = w->findChild<QObject *>("settings");
    for (const auto &[line, tab] : std::initializer_list<std::pair<const char *, int>>{{"lineMachine", 4}, {"lineBackup", 6}}) {
        QMetaObject::invokeMethod(itemsNamed(side, line).first(), "clicked");
        QTRY_VERIFY(settings->property("opened").toBool());
        QCOMPARE(settings->property("tab").toInt(), tab);
        QMetaObject::invokeMethod(settings, "close");
        QTRY_VERIFY(!settings->property("visible").toBool());
    }

    b.m_server.insert("operator", true);
    b.m_opConvs = {{"op1", QVariantMap{{"id", "op1"}, {"title", "Operator"}, {"running", true}}}};
    emit b.serverChanged();
    emit b.operatorConversationsChanged();
    QQuickItem *ring = nullptr;
    QTRY_VERIFY((ring = itemsNamed(side, "operatorAtWork").value(0)) && ring->isVisible());

    // not connected: that alone (the rest is from before). The server drops every connection,
    // open or new: any answer would say connected again
    const auto drop = [&] {
        for (QTcpSocket *s : mw.host.server.findChildren<QTcpSocket *>())
            s->abort();
    };
    const auto down = QObject::connect(&mw.host.server, &QTcpServer::newConnection, &mw.host.server, drop);
    drop();
    b.startStream();
    QTRY_VERIFY(!b.connected() && lines().contains("Not connected, trying again") && !lines().contains("nas is offline"));
    QVERIFY(!w->findChild<QObject *>("firstRun")->property("visible").toBool()); // (what was open stays readable)
    QObject::disconnect(down);
    b.refresh();
    QTRY_VERIFY(b.connected() && !lines().contains("Not connected, trying again"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The sidebar lists projects A to Z by name, case-insensitively, however the server listed
// them; a project added by an event lands in its alphabetical slot.
void SwitchboardTests::sidebarProjectsSortedAlphabetically() {
    Backend b("http://127.0.0.1:1");
    auto chat = [&](const char *id, const char *pid, qint64 created) {
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", pid}, {"parent_id", ""}, {"kind", "orchestrator"},
                                           {"role", "r"}, {"title", id}, {"status", "idle"}, {"created", created}, {"branch", ""}});
    };
    // seeded in created order, deliberately NOT alphabetical, with mixed case
    b.m_projects = {QVariantMap{{"id", "p1"}, {"name", "charlie"}, {"created", 1}},
                    QVariantMap{{"id", "p2"}, {"name", "Alpha"}, {"created", 2}},
                    QVariantMap{{"id", "p3"}, {"name", "echo"}, {"created", 3}},
                    QVariantMap{{"id", "p4"}, {"name", "Delta"}, {"created", 4}},
                    QVariantMap{{"id", "p5"}, {"name", "bravo"}, {"created", 5}}};
    chat("m1", "p1", 1); chat("m2", "p2", 2); chat("m3", "p3", 3); chat("m4", "p4", 4); chat("m5", "p5", 5);
    // the open project (and its chats) must not affect the order; none selected here
    b.rebuildTree();
    QStringList titles;
    for (const auto &v : b.m_threadModel.rows())
        if (v.toMap().value("rowType") == "project")
            titles << v.toMap().value("title").toString();
    QCOMPARE(titles, (QStringList{"Alpha", "bravo", "charlie", "Delta", "echo"}));
    // an event appends the unknown project at the end; it renders in its slot
    const QVariantMap payload{{"id", "p6"}, {"name", "Beta"}, {"created", 6}};
    b.handleEvent({{"id", 1}, {"type", "project"}, {"project_id", "p6"}, {"payload", payload}});
    b.rebuildTree();
    titles.clear();
    for (const auto &v : b.m_threadModel.rows())
        if (v.toMap().value("rowType") == "project")
            titles << v.toMap().value("title").toString();
    QCOMPARE(titles, (QStringList{"Alpha", "Beta", "bravo", "charlie", "Delta", "echo"}));
}

// The same order, through the QML sidebar (pictures with SB_SHOTS).
void SwitchboardTests::sidebarProjectsSortedAlphabeticallyQML() {
    AppHarness h("http://127.0.0.1:1", "dark", 300, 520);
    Backend &b = h.backend;
    const QStringList names{"Charlie", "alpha", "Echo", "bravo", "Delta", "Foxtrot"};
    for (int i = 0; i < names.size(); ++i) {
        const QString pid = "p" + QString::number(i), mid = "m" + QString::number(i);
        b.m_threads.insert(mid, QVariantMap{{"id", mid}, {"project_id", pid}, {"parent_id", ""}, {"kind", "orchestrator"},
                                            {"role", "r"}, {"title", names[i]}, {"status", "idle"}, {"created", i + 1}, {"branch", ""}});
    }
    // seeded out of order, oldest first; each one collapsed so the list reads as names
    for (int i = 0; i < names.size(); ++i)
        b.m_projects << QVariantMap{{"id", "p" + QString::number(i)}, {"name", names[i]}, {"created", i + 1}};
    b.m_expanded.clear();
    b.rebuildTree();
    QVERIFY(h.load("Rectangle { color: Ui.sidebar; Sidebar { anchors.fill: parent } }"));
    auto shown = [&]() -> QStringList {
        QStringList out;
        for (QQuickItem *n : itemsNamed(h.view.contentItem(), "projectName"))
            if (n->isVisible())
                out << n->property("text").toString();
        return out;
    };
    QTRY_VERIFY(shown().size() == 6);
    QCOMPARE(shown(), (QStringList{"alpha", "bravo", "Charlie", "Delta", "Echo", "Foxtrot"}));
    h.shot("sidebar-sorted");
}

// At start the open project is the one with the latest created (never the alphabetically
// last one); a selection is kept as it is.
void SwitchboardTests::sidebarInitialProjectSelection() {
    MockGitHost host;
    // served deliberately NOT in created order: last-in-list and newest-by-created are
    // different projects. Selection must follow created, never the list.
    host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) {
        if (req.path == "/projects" && req.method == "GET") {
            const QJsonArray arr = {
                QJsonObject{{"id", "beta"}, {"name", "Beta"}, {"created", 2}},
                QJsonObject{{"id", "zeta"}, {"name", "Zeta"}, {"created", 4}},
                QJsonObject{{"id", "alpha"}, {"name", "alpha"}, {"created", 3}},
            };
            body = QJsonDocument(arr).toJson();
            return true;
        }
        return false;
    };
    QSettings().remove("project/last"); // (nothing remembered: a first start)
    AppHarness h(host.url(), "dark", 300, 400);
    Backend &b = h.backend;
    b.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!b.m_projectId.isEmpty(), 5000);
    QCOMPARE(b.m_projectId, QString("zeta")); // the latest created, not the last in the list ("alpha")
    QSettings().remove("project/last");
}

// The app reopens on the project that was open when it closed (not the newest); one the
// server no longer has gives way to the newest.
void SwitchboardTests::lastProjectOpensOnStart() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) {
        if (req.path == "/projects" && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"id", "beta"}, {"name", "Beta"}, {"created", 2}},
                                            QJsonObject{{"id", "zeta"}, {"name", "Zeta"}, {"created", 4}},
                                            QJsonObject{{"id", "alpha"}, {"name", "alpha"}, {"created", 3}}})
                       .toJson();
            return true;
        }
        return false;
    };
    auto clean = qScopeGuard([] { QSettings().remove("project/last"); });
    QSettings().setValue("project/last", "beta"); // (the oldest)
    {
        Backend b(host.url());
        b.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!b.m_projectId.isEmpty(), 5000);
        QCOMPARE(b.m_projectId, QString("beta"));
        b.selectProject("alpha"); // the user moves on, then quits
        QCOMPARE(QSettings().value("project/last").toString(), QString("alpha"));
    }
    {
        Backend b(host.url()); // reopened
        b.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!b.m_projectId.isEmpty(), 5000);
        QCOMPARE(b.m_projectId, QString("alpha"));
    }
    QSettings().setValue("project/last", "gone"); // deleted meanwhile
    {
        Backend b(host.url());
        b.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!b.m_projectId.isEmpty(), 5000);
        QCOMPARE(b.m_projectId, QString("zeta"));
    }
}

// The sidebar and the chat pane load and bind without QML warnings, with a main chat, a
// helper and another top-level chat; the pane tells the main chat from the others.
void SwitchboardTests::sidebarAndChatPaneLoad() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    Theme theme;
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Backend backend("http://127.0.0.1:1");
    const QString pid = "pj_load_test";
    auto chat = [&](const char *id, const char *parent, const char *kind, qint64 created) {
        backend.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", pid}, {"parent_id", parent}, {"kind", kind}, {"role", "tester"},
                                                 {"title", QString(id) + " title"}, {"status", "idle"}, {"created", created}, {"branch", ""}});
    };
    chat("main", "", "orchestrator", 1);
    chat("h1", "main", "sub", 2);
    chat("solo", "", "chat", 3);
    backend.m_projects = {QVariantMap{{"id", pid}, {"name", "Demo"}}};
    backend.m_projectId = pid;
    backend.m_expanded.insert(pid);
    backend.rebuildTree();
    backend.m_chat.apply(ev(1, "user_message", {{"text", "also this"}})); // a bubble with the mid-task mark
    backend.m_chat.apply(ev(0, "interjected", {{"mail_ids", QVariantList{1}}, {"kinds", QVariantList{"user"}}}));
    backend.m_chat.apply(ev(2, "warning", {{"message", "Couldn't update app"}}));
    for (const char *name : {"log.txt", "notes.pdf"}) // a helper's files, in the main chat (no pictures: nothing to fetch)
        backend.m_chat.apply(ev(name[0] == 'n' ? 4 : 3, "media", {{"sha", QString(64, name[0])}, {"name", name}, {"mime", name[0] == 'n' ? "application/pdf" : "text/plain"},
                                             {"size", 10}, {"caption", "the empty state"}, {"from", "h1"}, {"role", "tester"}, {"title", "h1 title"}}));
    for (const char *name : {"a-empty.png", "b-full.png"}) // and pictures, each with what it shows
        backend.m_chat.apply(ev(name[0] == 'a' ? 6 : 7, "media", {{"sha", QString(64, name[0])}, {"name", name}, {"mime", "image/png"}, {"size", 10},
                                             {"caption", QString("caption of ") + name}, {"from", "h1"}, {"role", "tester"}, {"title", "h1 title"}}));
    QCOMPARE(backend.m_chat.items().last().kind, QString("helperMedia"));
    QCOMPARE(backend.m_chat.items().last().meta.value("items").toList().size(), 4);
    // a push waiting for approval: its card, with the staged diff, loads cleanly
    backend.m_chat.apply(ev(8, "approval", {{"id", "ib_push"}, {"action", "push_branch"}, {"repo", "app"}, {"chat_branch", "sb/x"}, {"commit", QString(40, 'a')}}));
    backend.m_inbox = {QVariantMap{{"id", "ib_push"}, {"kind", "approval"}, {"project_id", pid}, {"body", "{}"}}};
    QVERIFY(backend.m_chat.items()[0].meta.value("delivered").toBool());
    QStringList warnings;
    for (const char *file : {"qrc:/Sidebar.qml", "qrc:/ChatPane.qml"}) {
        QQuickView view;
        QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) {
            for (const auto &w : ws)
                if (!w.toString().contains("Connection refused")) // the pictures' fetch, from the test's dead backend
                    warnings << w.toString();
        });
        backend.setEngine(view.engine());
        view.engine()->addImageProvider("icon", new IconProvider);
        view.rootContext()->setContextProperty("theme", &theme);
        view.rootContext()->setContextProperty("backend", &backend);
        view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
        view.rootContext()->setContextProperty("markdown", &md);
        view.rootContext()->setContextProperty("preview", &preview);
        view.rootContext()->setContextProperty("clipboard", &clipboard);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.setSource(QUrl(file));
        QCOMPARE(view.status(), QQuickView::Ready);
        view.resize(900, 700);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        if (QString(file).contains("ChatPane")) {
            for (const char *id : {"solo", "main", "h1"}) {
                backend.m_threadId = id;
                emit backend.threadSelected();
                emit backend.threadChanged();
                QTest::qWait(20);
                const QObject *pane = view.rootObject();
                QCOMPARE(pane->property("isMain").toBool(), QString(id) == "main");
                QCOMPARE(pane->property("isLean").toBool(), QString(id) == "main");
                QCOMPARE(pane->property("isHelper").toBool(), QString(id) == "h1");
                // the header: a coordinator's branch lives in the ••• menu's WHERE IT RUNS,
                // at every width — the context line has no home in the bar any more
                bool attributed = false, titled = false;
                std::function<void(const QQuickItem *)> walk = [&](const QQuickItem *item) { // (delegates are items, not QObject children)
                    const QString text = item->property("text").toString();
                    attributed |= text == "Files from h1 title";
                    titled |= text == QString(id) + " title"; // a helper's header: its own title, not its role
                    for (const QQuickItem *c : item->childItems())
                        walk(c);
                };
                walk(qobject_cast<const QQuickItem *>(pane));
                QVERIFY2(attributed, "the helper's files aren't attributed to it");
                { // the ••• menu: the coordinator shows what it does, not a branch
                    QQuickItem *ov = itemsNamed(view.contentItem(), "chatOverflow").value(0);
                    QVERIFY(ov);
                    const QPoint at = ov->mapToScene(QPointF(ov->width() / 2, ov->height() / 2)).toPoint();
                    QTest::mouseMove(&view, at);
                    QTest::mouseClick(&view, Qt::LeftButton, {}, at);
                    QObject *menu = view.rootObject()->findChild<QObject *>("overflowMenu");
                    QVERIFY(menu);
                    QTRY_VERIFY(menu->property("visible").toBool());
                    const auto branches = itemsNamed(view.contentItem(), "ovBranch");
                    QVERIFY(!branches.isEmpty());
                    QCOMPARE(branches.value(0)->property("label").toString() == QString("plans and delegates · base sb/main"), QString(id) == "main");
                    QTest::keyClick(&view, Qt::Key_Escape);
                    QTRY_VERIFY(!menu->property("visible").toBool());
                }
                { // a picture's caption sits under its own tile, not in a "name: caption" list
                    QStringList under;
                    for (QQuickItem *c : itemsNamed(const_cast<QQuickItem *>(qobject_cast<const QQuickItem *>(pane)), "attachmentCaption"))
                        if (c->isVisible())
                            under << c->property("text").toString();
                    under.sort();
                    QCOMPARE(under, (QStringList{"caption of a-empty.png", "caption of b-full.png"}));
                    bool listed = false;
                    std::function<void(const QQuickItem *)> find = [&](const QQuickItem *item) {
                        listed |= item->property("text").toString().contains("a-empty.png: ");
                        for (const QQuickItem *c : item->childItems())
                            find(c);
                    };
                    find(qobject_cast<const QQuickItem *>(pane));
                    QVERIFY2(!listed, "a picture's caption is still listed under the grid");
                }
                if (QString(id) != "main")
                    QVERIFY2(titled, qPrintable(QString("%1's header doesn't show its title").arg(id)));
                if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
                    QTest::qWait(300);
                    view.grabWindow().save(dir + "/chatpane-" + id + ".png");
                }
            }
            QQuickItem *staged = nullptr; // the push's card offers its staged diff
            QTRY_VERIFY((staged = itemsNamed(view.contentItem(), "cardStagedDiff").value(0)));
            QTRY_VERIFY(staged->isVisible());
            QCOMPARE(staged->property("itemId").toString(), QString("ib_push"));
            QCOMPARE(staged->property("commit").toString(), QString(40, 'a'));
        }
        QTest::qWait(50);
    }
    // (the pictures have no server to come from here: chatPanePictures shows them)
    warnings.removeIf([](const QString &w) { return w.contains("QQuickImage: Connection refused"); });
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
}

// The sidebar: under a project, its main chat's helpers, then its other top-level chats
// (made through the API or swbctl) with their helpers; archived ones go to the archive.
void SwitchboardTests::sidebarListsOtherTopLevelChats() {
    Backend backend("http://127.0.0.1:1");
    const QString pid = "pj_sidebar_test";
    auto chat = [&](const char *id, const char *parent, const char *kind, qint64 created, bool archived = false) {
        backend.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", pid}, {"parent_id", parent}, {"kind", kind},
                                                 {"title", id}, {"status", "idle"}, {"created", created}, {"archived", archived}});
    };
    chat("main", "", "orchestrator", 1);
    chat("h1", "main", "sub", 2);
    chat("solo", "", "chat", 3);
    chat("soloh", "solo", "sub", 4);
    chat("old", "", "chat", 5, true);
    backend.m_projects = {QVariantMap{{"id", pid}, {"name", "Demo"}}};
    backend.m_expanded.insert(pid);
    backend.rebuildTree();
    const ThreadModel *m = backend.threadModel();
    QStringList ids;
    for (int i = 0; i < m->rowCount(); ++i)
        ids << m->data(m->index(i), ThreadModel::RowTypeRole).toString() + ":" + m->data(m->index(i), ThreadModel::IdRole).toString();
    QCOMPARE(ids, QStringList({"project:main", "agent:h1", "agent:solo", "agent:soloh"}));
    QCOMPARE(m->data(m->index(2), ThreadModel::KindRole).toString(), QString("chat")); // shown muted
    QCOMPARE(m->data(m->index(3), ThreadModel::DepthRole).toInt(), 2);
    QCOMPARE(m->data(m->index(0), ThreadModel::CountRole).toInt(), 3);
}
