#pragma once
#include "harness.h"

// The one test class (the app's classes name it their friend). A test is declared here, under its
// file, and written in tests/<feature>_tests.cpp.
class SwitchboardTests : public QObject {
    Q_OBJECT

public:
    struct DownloadsBench; // downloads_tests.cpp
    QList<QUrl> m_opened; // what the app opened in a browser (none opens during the tests)
    QTemporaryDir m_data; // XDG_DATA_HOME for every test: no copy of swbctl lands in the real one
    QTemporaryDir m_swbctlDir; // the stand-in swbctl that SB_SWBCTL names for every test
    QTemporaryDir m_cache; // XDG_CACHE_HOME: test processes run side by side, and each clears its posters
    QTemporaryDir m_cfg; // XDG_CONFIG_HOME for every test: no Backend reads the developer's real device-tokens file
    // Two Anthropic accounts (Work, Personal) with Claude Opus 5.5 on each, and OpenRouter; a
    // coordinator and a plain chat in one project.
    static void stubMentionModels(Backend &b) {
        b.m_providers = twoAccountProviders();
        QVariantList models = twoAccounts();
        QVariantMap opus = models[0].toMap(), caps = opus.value("caps").toMap();
        caps.insert("efforts", QVariantList{"low", "medium", "high", "xhigh", "max"});
        caps.insert("default_effort", "high");
        caps.insert("context", 1000000);
        caps.insert("reasoning", true);
        opus.insert("caps", caps);
        models[0] = opus;
        b.m_models = models;
        b.m_modelsLoaded = true;
    }
    // Preferences in a temporary directory for one test (the notifier keeps its settings there).
    struct TempPrefs {
        QTemporaryDir dir;
        TempPrefs() { QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, dir.path()); }
        ~TempPrefs() {
            const QByteArray xdg = qgetenv("XDG_CONFIG_HOME");
            QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, xdg.isEmpty() ? QDir::homePath() + "/.config" : QString::fromUtf8(xdg));
        }
    };
    // A project, QualiBooth, with its main chat (named after it), an agent of it and another chat.
    static void seedNotify(Backend &b) {
        b.m_projects = {QVariantMap{{"id", "pj"}, {"name", "QualiBooth"}}};
        auto chat = [&b](const char *id, const char *parent, const char *title) {
            b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "pj"}, {"parent_id", parent}, {"kind", *parent ? "sub" : "orchestrator"},
                                               {"title", title}, {"role", "coder"}, {"status", "idle"}});
        };
        chat("th_main", "", "QualiBooth");
        chat("th_a", "th_main", "Fix login");
        chat("th_s", "", "Search ideas");
    }
    static QVariantMap inboxItem(const char *id, const char *thread, const char *kind, const QVariantMap &req, const QString &text = {}) {
        return {{"id", id}, {"project_id", "pj"}, {"thread_id", thread}, {"kind", kind},
                {"body", req.isEmpty() ? text : QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(req)).toJson(QJsonDocument::Compact))}};
    }
    static void setInbox(Backend &b, const QVariantList &items) { // (as GET /inbox answers)
        b.m_inbox = items;
        emit b.inboxChanged();
    }
    static QVariantMap streamEvent(qint64 id, const char *type, const char *thread, const QVariantMap &payload = {}) {
        return {{"id", id}, {"type", type}, {"thread_id", thread}, {"payload", payload}};
    }

    // A project with two top-level chats and their helpers, and the requests they opened
    // (the newest first, as GET /projects/{id}/pulls lists them); the open chat is "Fix login".
    static void stubPulls(Backend &b) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        auto chat = [&](const char *id, const char *parent, const char *title) {
            b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "pj"}, {"parent_id", parent}, {"kind", *parent ? "sub" : "orchestrator"},
                                               {"title", title}, {"role", "coder"}, {"status", "idle"}, {"branch", ""}});
        };
        chat("th_main", "", "QualiBooth");
        chat("th_a", "th_main", "Fix login");
        chat("th_b", "th_main", "Add an audit log");
        chat("th_s", "", "Search ideas");
        chat("th_s1", "th_s", "Spike: search");
        b.m_projects = {QVariantMap{{"id", "pj"}, {"name", "QualiBooth"}}};
        b.m_projectId = "pj";
        b.m_threadId = "th_a";
        auto pr = [&](const char *thread, const char *repo, int number, const char *title, const char *branch, const char *state, bool draft,
                      const char *checks, bool conflict, int reviews, bool changes, qint64 checkedAgo) {
            return QVariantMap{{"thread_id", thread}, {"repo", repo}, {"project_id", "pj"}, {"kind", "pull_request"}, {"number", number},
                               {"url", QString("https://example.invalid/%1/pull/%2").arg(repo).arg(number)}, {"title", title},
                               {"branch", branch}, {"base", "main"},
                               {"state", state}, {"draft", draft}, {"checks", checks}, {"conflict", conflict}, {"reviews", reviews},
                               {"changes_requested", changes}, {"head_sha", "5c1e0a9"}, {"checked", checkedAgo < 0 ? 0 : now - checkedAgo},
                               {"created", now - 3600 * 1000}, {"updated", now}};
        };
        b.m_pulls = {
            pr("th_s1", "portal", 45, "Spike a Meilisearch adapter", "sb/spike-search", "open", true, "unknown", false, 0, false, -1),
            pr("th_b", "portal", 44, "Add an audit log for admin actions", "sb/audit-log", "open", false, "unknown", false, 3, true, 60 * 1000),
            pr("th_a", "portal", 42, "Fix the login redirect loop", "sb/fix-login", "open", true, "failing", true, 0, false, 3 * 60 * 1000),
            pr("th_b", "infra", 9, "Keep audit logs for 90 days", "sb/audit-log", "merged", false, "passing", false, 1, false, 20 * 60 * 1000),
            pr("th_a", "portal", 38, "Fix login: first attempt", "sb/fix-login-1", "closed", false, "failing", false, 2, false, 3600 * 1000),
        };
        b.rebuildTree();
    }

private:
    // A project, its main chat (open) and two agents, connected, for a MainWindowHarness.
    static void seedWindow(Backend &backend, const QString &pid) {
        backend.m_connected = true;
        backend.m_providers = {QVariantMap{{"id", "pv"}, {"name", "Local"}}};
        backend.m_projects = {QVariantMap{{"id", pid}, {"name", "Demo"}}, QVariantMap{{"id", "pj_two"}, {"name", "Website"}}};
        backend.m_projectId = pid;
        backend.m_project = backend.m_projects.first().toMap();
        for (auto [id, parent, kind, title] : std::initializer_list<std::tuple<const char *, const char *, const char *, const char *>>{
                 {"main", "", "orchestrator", "Main chat"}, {"h1", "main", "sub", "Fix the login form"}, {"h2", "main", "sub", "Write the release notes"}})
            backend.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", pid}, {"parent_id", parent}, {"kind", kind}, {"role", "coder"},
                                                     {"title", title}, {"status", "idle"}, {"created", 1}, {"branch", "sb/x"}});
        backend.m_expanded.insert(pid);
        backend.rebuildTree();
        backend.m_threadId = "main";
        backend.m_chat.apply(ev(1, "user_message", {{"text", "Make the left sidebar collapsible and the right one resizable."}}));
        backend.m_inbox = {QVariantMap{{"id", "ib1"}, {"kind", "question"}, {"project_id", pid}, {"body", "{}"}}};
    }

    // ---- The coordinator's Overview panel (OverviewPanel.qml) ----
    // A busy coordinator for the window's project: agents in each state (one under another
    // agent, one archived and idle, one archived and working, a consult agent), a pending spawn,
    // four Needs you items of the project (one with no chat) and one of another project, open
    // requests of the tree in trouble or not, one merged, one of another top-level chat, and 12
    // artifacts of 37. The mock server answers the panel's reloads with the same.
    struct OverviewSeed {
        QJsonArray inbox, pulls, artifacts, spawns;
        int artifactsTotal = 37;
    };
    static void seedOverview(MainWindowHarness &mw, OverviewSeed &s) {
        Backend &b = mw.backend;
        const QString pid = mw.pid;
        const qint64 now = QDateTime::currentMSecsSinceEpoch(), min = 60 * 1000;
        auto chat = [&](const char *id, const char *parent, const char *title, const char *status, qint64 ago, QVariantMap more = {}) {
            QVariantMap t{{"id", id}, {"project_id", pid}, {"parent_id", parent}, {"kind", *parent ? "sub" : "orchestrator"}, {"role", "coder"},
                          {"title", title}, {"status", status}, {"created", now - 3600000}, {"updated", now - ago * min}, {"branch", "sb/x"}};
            for (auto it = more.cbegin(); it != more.cend(); ++it)
                t.insert(it.key(), it.value());
            b.m_threads.insert(id, t);
        };
        chat("h1", "main", "Fix the login form", "running", 1);
        chat("h2", "main", "Write the release notes", "idle", 9, {{"pending", 2}});
        chat("h3", "h1", "Check the edge cases", "idle", 20); // (an agent's agent: needs you, below)
        chat("h4", "main", "Review the gateway change", "starting", 2);
        chat("h5", "main", "Audit the dependencies", "idle", 42);
        chat("h6", "main", "Old spike", "idle", 300, {{"archived", true}});           // archived, idle: not listed
        chat("h7", "main", "Archived but working", "running", 3, {{"archived", true}}); // archived, working: listed
        chat("h8", "main", "Ask the second opinion", "stopped", 15, {{"consult", "h1"}});
        chat("top", "", "Search ideas", "idle", 5);                                       // another top-level chat
        chat("top1", "top", "Spike: search", "running", 4);
        b.m_todosOf.insert("h1", QVariantList{QVariantMap{{"content", "Reproduce it"}, {"status", "completed"}},
                                               QVariantMap{{"content", "Fix the redirect"}, {"status", "in_progress"}},
                                               QVariantMap{{"content", "Add a test"}, {"status", "pending"}}});
        auto item = [&](const char *id, const char *thread, const char *kind, const QString &body, qint64 ago, const QString &project = {}) {
            return QJsonObject{{"id", id}, {"project_id", project.isEmpty() ? pid : project}, {"thread_id", thread}, {"kind", kind}, {"body", body}, {"created", now - ago * min}};
        };
        s.inbox = {item("ib_q", "main", "question", "Which store should sessions use?\nRedis or Postgres.", 4),
                   item("ib_push", "h3", "approval", R"({"action":"push_branch","repo":"gateway","chat_branch":"sb/rate-limit","commit":"4c1e9a7b02d3"})", 12),
                   item("ib_auth", "", "mcp_auth", R"({"action":"mcp_auth","server_id":"m1","server_name":"Tracker","reason":"expired"})", 60),
                   item("ib_old", "main", "question", "An older question", 600),
                   item("ib_other", "x", "question", "Another project's question", 1, "pj_two")};
        auto pr = [&](const char *thread, const char *repo, int number, const char *title, const char *state, bool draft, const char *checks, bool conflict) {
            return QJsonObject{{"thread_id", thread}, {"repo", repo}, {"project_id", pid}, {"kind", "pull_request"}, {"number", number},
                               {"url", QString("https://example.invalid/%1/pull/%2").arg(repo).arg(number)}, {"title", title}, {"branch", "sb/x"},
                               {"base", "main"}, {"state", state}, {"draft", draft}, {"checks", checks}, {"conflict", conflict}, {"reviews", 0},
                               {"changes_requested", false}, {"created", now}, {"updated", now}};
        };
        s.pulls = {pr("h5", "gateway", 205, "Bump the router", "open", false, "passing", false),
                   pr("h1", "shop-web", 212, "Checkout: stop the flaky retry", "open", false, "failing", false),
                   pr("h3", "gateway", 214, "Rate limiting for the gateway", "open", true, "pending", true),
                   pr("h2", "docs", 190, "Release notes", "merged", false, "passing", false),
                   pr("top1", "portal", 45, "Spike a search adapter", "open", true, "unknown", false)};
        for (int i = 0; i < 12; ++i) // (updated out of order: the panel sorts)
            s.artifacts.append(QJsonObject{{"id", QString("ar_%1").arg(i, 2, 10, QChar('0'))}, {"title", QString("Artifact %1").arg(i)},
                                           {"kind", i % 3 == 0 ? "plan" : "markdown"}, {"version", i % 4 + 1},
                                           {"updated", now - ((i * 7) % 12 + 1) * 10 * min}, {"thread_id", "main"}});
        s.spawns = {QJsonObject{{"id", "ps1"}, {"project_id", pid}, {"thread_id", "main"}, {"role", "docs"},
                                {"task", "Update the API reference\nwith the new headers"}, {"created", now - 3 * min}, {"updated", now - 3 * min}},
                    QJsonObject{{"id", "ps2"}, {"project_id", pid}, {"thread_id", "top"}, {"role", "other"}, {"task", "Not this tree's"},
                                {"created", now - 3 * min}, {"updated", now - 3 * min}}};
        b.m_inbox = s.inbox.toVariantList();
        b.m_pulls = s.pulls.toVariantList();
        b.m_artifacts = s.artifacts.toVariantList();
        b.m_artifactsTotal = s.artifactsTotal;
        b.m_pendingSpawns = s.spawns.toVariantList();
        b.rebuildTree();
        mw.custom = [&mw, &s](const MockGitHost::Req &r, int &, QByteArray &body) {
            if (r.method != "GET") return false;
            if (r.path == "/inbox") body = QJsonDocument(s.inbox).toJson();
            else if (r.path == "/projects/" + mw.pid + "/pulls") body = QJsonDocument(s.pulls).toJson();
            else if (r.path == "/projects/" + mw.pid + "/artifacts") {
                body = QJsonDocument(s.artifacts).toJson();
                mw.host.headers = "X-Total-Count: " + QByteArray::number(s.artifactsTotal) + "\r\n";
            } else if (r.path == "/pending-spawns") body = QJsonDocument(s.spawns).toJson();
            else return false;
            return true;
        };
    }
    // the delegates named so, visible, top to bottom (Repeater delegates hang off their visual
    // parent: a childItems walk, not findChild)
    static QList<QQuickItem *> rowsNamed(QQuickItem *root, const QString &name) {
        QList<QQuickItem *> out;
        if (!root) return out;
        std::function<void(QQuickItem *)> go = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems()) {
                if (!c->isVisible()) continue;
                if (c->objectName() == name) out << c;
                go(c);
            }
        };
        go(root);
        std::sort(out.begin(), out.end(), [](QQuickItem *a, QQuickItem *b) { return a->mapToScene({0, 0}).y() < b->mapToScene({0, 0}).y(); });
        return out;
    }
    static QString textsIn(QQuickItem *root) {
        QStringList out;
        if (!root) return QString(); // (a missing item: the comparison fails, not the run)
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems())
                if (c->isVisible()) {
                    if (c->inherits("QQuickText"))
                        out << c->property("text").toString();
                    walk(c);
                }
        };
        walk(root);
        return out.join("\n");
    }
    static QQuickItem *named(QQuickItem *root, const QString &name) {
        if (!root) return nullptr;
        if (root->objectName() == name) return root;
        for (QQuickItem *c : root->childItems())
            if (QQuickItem *r = named(c, name)) return r;
        return nullptr;
    }

    // A pill's parts as text: words and numbers as shown, icons as "<name>".
    static QStringList dockParts(QQuickItem *chip) {
        QStringList out;
        for (const QVariant &v : chip->property("parts").toList()) {
            const QVariantMap p = v.toMap();
            out << (p.contains("icon") ? "<" + p.value("icon").toString() + ">" : p.value("text").toString());
        }
        return out;
    }
    static double contrastOf(QColor a, QColor b) {
        auto lum = [](QColor c) {
            auto f = [](double x) { return x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); };
            return 0.2126 * f(c.redF()) + 0.7152 * f(c.greenF()) + 0.0722 * f(c.blueF());
        };
        const double la = lum(a), lb = lum(b);
        return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
    }
    static QColor over(QColor top, QColor under) { // (a see-through fill on what's below it)
        const double a = top.alphaF();
        return QColor::fromRgbF(top.redF() * a + under.redF() * (1 - a), top.greenF() * a + under.greenF() * (1 - a), top.blueF() * a + under.blueF() * (1 - a));
    }
    // The window's project with pull requests and artifacts for the dock: the coordinator's agent
    // h1 has an open draft (checks failing) and changes in two repositories (one only a binary
    // file); h2 has a merged request and nothing committed; another top-level chat has one open.
    static void seedDock(MainWindowHarness &mw) {
        seedWindow(mw.backend, mw.pid);
        Backend &b = mw.backend;
        b.m_threads.insert("o1", QVariantMap{{"id", "o1"}, {"project_id", mw.pid}, {"parent_id", ""}, {"kind", "orchestrator"}, {"role", "coordinator"},
                                             {"title", "Search spike"}, {"status", "idle"}, {"created", 2}, {"branch", ""}});
        b.m_threads.insert("h1", QVariantMap{{"id", "h1"}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "coder"},
                                             {"title", "Fix the login form"}, {"status", "idle"}, {"created", 1}, {"branch", "sb/fix-login"}});
        b.rebuildTree();
        auto pr = [&](const char *thread, const char *repo, int number, const char *state, bool draft, const char *checks) {
            return QVariantMap{{"thread_id", thread}, {"repo", repo}, {"project_id", mw.pid}, {"kind", "pull_request"}, {"number", number},
                               {"url", QString("https://example.invalid/%1/pull/%2").arg(repo).arg(number)}, {"title", "T"}, {"branch", "sb/x"},
                               {"base", "main"}, {"state", state}, {"draft", draft}, {"checks", checks}, {"conflict", false}, {"reviews", 0},
                               {"changes_requested", false}, {"head_sha", QString(40, 'a')}, {"checked", QDateTime::currentMSecsSinceEpoch() - 120000}, {"created", 1}, {"updated", 1}};
        };
        b.m_pulls = {pr("o1", "portal", 50, "open", false, "passing"), pr("h1", "portal", 42, "open", true, "failing"), pr("h2", "docs", 44, "merged", false, "passing")};
        QVariantList arts;
        for (int i = 1; i <= 12; ++i)
            arts << QVariantMap{{"id", QString("ar%1").arg(i)}, {"title", QString("Artifact %1").arg(i)}, {"kind", "markdown"}, {"version", 1}, {"updated", i},
                                {"thread_id", i <= 3 ? "h1" : "main"}}; // (the agent h1 made three)
        b.m_artifacts = arts;
        mw.custom = [&mw](const MockGitHost::Req &r, int &, QByteArray &out) {
            if (r.method != "GET")
                return false;
            // the agent's own, asked by chat: two of the project's newest and one that the
            // project's list (its newest 1000) no longer holds; the server counts 3
            if (r.path == "/projects/" + mw.pid + "/artifacts" && r.query.contains("chat=h1")) {
                QJsonArray own;
                for (const char *id : {"ar3", "ar2", "old1"})
                    own << QJsonObject{{"id", id}, {"title", QString("Artifact %1").arg(id)}, {"kind", "markdown"}, {"version", 1}, {"updated", 1}, {"thread_id", "h1"}};
                mw.host.headers = "X-Total-Count: 3\r\n";
                out = QJsonDocument(own).toJson();
                return true;
            }
            if (r.path == "/threads/h1/changes") {
                const QJsonObject a{{"path", "src/auth/LoginForm.tsx"}, {"added", 40}, {"removed", 5}, {"patch", "@@ -1 +1 @@\n-a\n+b"}};
                const QJsonObject c{{"path", "src/auth/session.ts"}, {"added", 2}, {"removed", 2}, {"patch", "@@ -1 +1 @@\n-a\n+b"}};
                const QJsonObject bin{{"path", "assets/logo.png"}, {"added", -1}, {"removed", -1}, {"patch", ""}};
                out = QJsonDocument(QJsonArray{QJsonObject{{"repo", "portal"}, {"branch", "sb/fix-login"}, {"base", "main"}, {"head", QString(40, 'a')},
                                                           {"commits", QJsonArray{"aaaaaaa Fix the login form"}}, {"truncated", false}, {"files", QJsonArray{a, c}}},
                                               QJsonObject{{"repo", "infra"}, {"branch", "sb/fix-login"}, {"base", "main"}, {"head", QString(40, 'b')},
                                                           {"commits", QJsonArray{"bbbbbbb New logo"}}, {"truncated", false}, {"files", QJsonArray{bin}}}})
                          .toJson();
                return true;
            }
            if (r.path == "/threads/h2/changes") {
                out = R"([{"repo":"portal","branch":"sb/notes","base":"main","head":"","commits":[],"files":[],"truncated":false,"error":"Nothing committed yet."}])";
                return true;
            }
            return false;
        };
    }

    // A coordinator's chat of at least n events (chat t1): turns of a message, a run of thoughts
    // and tool calls, helpers started and reporting turns later, questions answered turns later,
    // pull requests and their status, the answer. Rows that join events far apart are what a
    // page's edge cuts through.
    static QVariantList coordinatorHistory(int n) {
        QVariantList out;
        qint64 id = 0;
        auto add = [&](const char *type, const QVariantMap &payload) {
            ++id;
            out << QVariantMap{{"id", id}, {"thread_id", "t1"}, {"type", type}, {"payload", payload}, {"ts", 1700000000000 + id * 1000}};
        };
        for (int turn = 0; out.size() < n; ++turn) {
            add("user_message", {{"text", QString("Task %1: look into the flaky test").arg(turn)}});
            add("run_started", {});
            for (int k = 0; k < 3 + turn % 7; ++k) {
                add("reasoning", {{"message_id", QString("r%1_%2").arg(turn).arg(k)}, {"text", "thinking it through"}});
                add("tool_call", {{"id", QString("c%1_%2").arg(turn).arg(k)}, {"title", QString("grep -n x src/f%1.go").arg(k)},
                                  {"kind", "execute"}, {"status", "completed"}, {"output", "src/f.go:1: x"}});
            }
            if (turn % 3 == 0)
                add("subagent_started", {{"child", QString("h%1").arg(turn)}, {"title", QString("Helper %1").arg(turn)}, {"role", "coder"}, {"task", "fix it"}});
            if (turn % 3 == 2)
                add("subagent_finished", {{"child", QString("h%1").arg(turn - 2)}, {"title", QString("Helper %1").arg(turn - 2)}});
            if (turn % 4 == 0)
                add("question", {{"id", QString("q%1").arg(turn)}, {"text", "Which branch?"}});
            if (turn % 4 == 3)
                add("answer", {{"id", QString("q%1").arg(turn - 3)}, {"text", "main"}});
            if (turn % 5 == 0)
                add("pull_request", {{"repo", "app"}, {"number", turn}, {"title", QString("Fix %1").arg(turn)}, {"from", QString("h%1").arg(turn)}, {"kind", "pull_request"}});
            if (turn % 5 == 2)
                add("pr_status", {{"thread_id", QString("h%1").arg(turn - 2)}, {"repo", "app"}, {"number", turn - 2}, {"state", "merged"}});
            add("assistant_text", {{"message_id", QString("m%1").arg(turn)}, {"text", QString("Done with task %1.").arg(turn)}});
            add("run_finished", {});
            add("status", {{"status", "idle"}});
        }
        return out;
    }

    // GET /threads/t1/events as the server answers it: ?since= (5000 a page), ?last= with
    // &before=, &lean=1. legacy: a server from before ?last= (it reads since= alone).
    static void serveHistory(MockGitHost &host, const QVariantList &events, bool legacy) {
        host.custom = [&events, legacy](const MockGitHost::Req &r, int &, QByteArray &out) {
            if (r.path != "/threads/t1/events") {
                out = r.path.endsWith("/events") ? "[]" : "{}";
                return true;
            }
            const QUrlQuery q(r.query);
            const int last = legacy ? 0 : q.queryItemValue("last").toInt();
            const qint64 since = q.queryItemValue("since").toLongLong(), before = q.queryItemValue("before").toLongLong();
            QVariantList page;
            if (last > 0) {
                for (auto it = events.crbegin(); it != events.crend() && page.size() < last; ++it)
                    if (before <= 0 || it->toMap().value("id").toLongLong() < before)
                        page.prepend(*it);
            } else {
                for (const auto &v : events)
                    if (v.toMap().value("id").toLongLong() > since && page.size() < 5000)
                        page << v;
            }
            if (q.queryItemValue("lean") == "1")
                for (auto &v : page)
                    v = Backend::leanEvent(v.toMap());
            out = QJsonDocument::fromVariant(page).toJson(QJsonDocument::Compact);
            return true;
        };
    }

    // A transcript's rows, all of what they show
    static QStringList rowsOf(const ChatModel &m) {
        QStringList out;
        for (const auto &it : m.items())
            out << QStringList{it.kind, it.key, it.text, it.title, it.status, it.detail,
                               QString::fromUtf8(QJsonDocument::fromVariant(it.meta).toJson(QJsonDocument::Compact))}
                       .join(" | ");
        return out;
    }

    // A window with a design canvas open in the large view (any page under any id: the mock
    // answers GET /artifacts/<id> from `artifacts`), the comment pop-up's parts, and the page's
    // own pointer handlers to click with. Comments posted are kept; failNext makes the next
    // sends fail; duringSend runs while a send waits for its answer.
    struct CanvasRig {
        MainWindowHarness mw;
        std::unique_ptr<QQmlApplicationEngine> engine;
        QQuickWindow *w = nullptr;
        QObject *viewer = nullptr, *big = nullptr;
        QQuickItem *cc = nullptr, *card = nullptr, *input = nullptr, *web = nullptr;
        QMap<QString, QJsonObject> artifacts;
        QList<QJsonObject> posted, attempts; // (attempts: every POST of a message, failed ones too)
        QStringList postedTo;                // (the path of each one posted)
        int failNext = 0;
        std::function<void()> duringSend, duringGet; // (run once, before the answer)
        bool keepNotes = false; // (true: the comments an earlier rig left on the disk are still there)
        QObject holder;
        QJSValue keep;

        static QString fixture(const QString &name) { // (the server's pages, vendored by bin/bump-swbctl)
            QFile f(QString(FIXTURES "/") + name);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        }
        // canvas: the server's word that it built the page (-1: as a server would say for it)
        void put(const QString &id, const QString &content, int version = 3, int canvas = -1) {
            if (canvas < 0)
                canvas = content.contains("<!--sb-artboards-->") && content.contains("<meta name=\"switchboard-canvas\" content=\"2\">") ? 2 : 0;
            artifacts[id] = QJsonObject{{"id", id}, {"thread_id", "h2"}, {"title", "Fernwood: autumn storefront"}, {"kind", "html"},
                                        {"version", version}, {"latest", version}, {"author", "h2"}, {"content", content}, {"canvas", canvas}};
        }
        // the window, with `id` open in the large view (and, for a canvas, hosted)
        bool start(const QString &id, bool canvas = true) {
            if (!mw.ready)
                return false;
            seedWindow(mw.backend, mw.pid);
            if (!keepNotes)
                for (const QString &a : artifacts.keys())
                    mw.backend.removeCanvasNotes(a);
            mw.custom = [this](const MockGitHost::Req &r, int &status, QByteArray &out) {
                const QString path = r.path.section('?', 0, 0);
                if (r.method == "GET" && path.startsWith("/artifacts/") && artifacts.contains(path.mid(11))) {
                    if (auto f = std::exchange(duringGet, nullptr))
                        f();
                    QJsonObject o = artifacts.value(path.mid(11));
                    if (const int v = QUrlQuery(r.query).queryItemValue("version").toInt())
                        o["version"] = v;
                    out = QJsonDocument(o).toJson();
                    return true;
                }
                if (r.method == "GET" && path.endsWith("/" + mw.pid + "/artifacts")) {
                    QJsonArray all;
                    for (QJsonObject o : std::as_const(artifacts)) {
                        o.remove("content");
                        all << o;
                    }
                    out = QJsonDocument(all).toJson();
                    return true;
                }
                if (r.method == "POST" && r.path.endsWith("/messages")) {
                    attempts << r.body;
                    if (duringSend) {
                        auto f = duringSend;
                        duringSend = nullptr;
                        f();
                    }
                    if (failNext > 0) {
                        --failNext;
                        status = 503;
                        out = R"({"error":"the server is restarting"})";
                        return true;
                    }
                    // (as the server: outside the coordinator, here the chat "main", one model a message)
                    QSet<QString> asked;
                    for (const QJsonValue &m : r.body.value("mentions").toArray())
                        asked << m.toObject().value("model_id").toString();
                    if (asked.size() > 1 && !r.path.startsWith("/threads/main/")) {
                        status = 400;
                        out = R"({"error":"mention one model: outside the coordinator, @ asks one model at a time"})";
                        return true;
                    }
                    posted << r.body;
                    postedTo << r.path;
                    out = "{}";
                    return true;
                }
                return false;
            };
            w = mw.open(engine);
            if (!w)
                return false;
            w->resize(1480, 1000);
            QQmlEngine::setObjectOwnership(&holder, QQmlEngine::CppOwnership);
            keep = engine->evaluate("(function (h) { return function (r) { h.objectName = JSON.stringify(r === undefined ? null : r) } })")
                       .call({engine->newQObject(&holder)});
            return open(id, canvas);
        }
        bool open(const QString &id, bool canvas = true) {
            mw.backend.openArtifact(id, 0, false, true);
            viewer = w->findChild<QObject *>("artifactViewer");
            if (!viewer || !QTest::qWaitFor([&] { return viewer->property("opened").toBool(); }, 5000))
                return false;
            big = viewer->property("panel").value<QObject *>();
            if (!QTest::qWaitFor([&] { return big->property("a").toMap().value("id").toString() == id; }, 5000))
                return false;
            cc = itemsNamed(qobject_cast<QQuickItem *>(big), "canvasComposer").value(0);
            card = cc ? itemsNamed(cc, "canvasComposerCard").value(0) : nullptr;
            input = cc ? itemsNamed(cc, "canvasComposerInput").value(0) : nullptr;
            web = nullptr;
            std::function<void(QQuickItem *)> find = [&](QQuickItem *i) {
                if (!web && i->inherits("QQuickWebEngineView"))
                    web = i;
                for (QQuickItem *c : i->childItems())
                    find(c);
            };
            if (!QTest::qWaitFor([&] { find(qobject_cast<QQuickItem *>(big)); return web != nullptr; }, 5000) || !card || !input)
                return false;
            if (canvas && !QTest::qWaitFor([&] { return big->property("canvas").toBool(); }, 20000))
                return false;
            if (!canvas) // (a page that isn't hosted: there until it has loaded and drawn)
                return pageShown();
            // hosted: the app's call into the page on its ready line (hosted(2)) has run (calls into
            // the page run in turn: this one's answer comes after it), and the page shows. (Its
            // ready line came from this page: a new source takes `canvas` away until it says so.)
            return QTest::qWaitFor([&] { return ask("document.body.classList.contains('hosted')") == "true"; }, 10000)
                   && QTest::qWaitFor([&] { return !web->property("covered").toBool() && !web->property("loading").toBool(); }, 20000);
        }
        // The page in the view has loaded and drawn (SandboxView's cover is off). The view may be
        // the one before, still showing the last page: its reload starts on a 0 ms timer, covered
        // first, so the cover going on is waited for before it coming off.
        bool pageShown() {
            return QTest::qWaitFor([&] { return web->property("covered").toBool(); }, 5000)
                   && QTest::qWaitFor([&] { return !web->property("covered").toBool() && !web->property("loading").toBool(); }, 20000);
        }
        void js(const QString &code) { QMetaObject::invokeMethod(web, "runJavaScript", Q_ARG(QString, code)); }
        QString ask(const QString &code) {
            holder.setObjectName("\x01");
            QMetaObject::invokeMethod(web, "runJavaScript", Q_ARG(QString, code), Q_ARG(QJSValue, keep));
            if (!QTest::qWaitFor([&] { return holder.objectName() != "\x01"; }, 10000))
                return "(no answer)";
            return holder.objectName();
        }
        // the page's own pointer handlers, as a mouse: a move over a part, or a click on it. (After
        // the user put the pop-up away, the app takes picks again only after a press it sees
        // itself: the user's click is that press, made here first, where nothing of the design is.)
        void at(const QString &id, const QString &how) {
            if (how == "click" && big->property("pickGated").toBool()) {
                // (the press goes where nothing of the design is — the gap left of the first
                // artboard, at the view's bottom-left. A layout step may be pending (the
                // kept-comment row taking its place shrinks the canvas): the view is waited out
                // until it has stopped moving, and the point is worked out after the press's own
                // event-loop turn — a click against the old height lands on the row and reopens
                // what waits there)
                QVERIFY2(QTest::qWaitFor([&] { const qreal h = web->height(); QTest::qWait(20); return web->height() == h; }, 5000),
                         "the canvas view never stopped resizing");
                userClick([&] { return QPointF(4, web->height() - 4); });
            }
            js(QStringLiteral(R"((function () {
  Element.prototype.setPointerCapture = function () {};
  var vp = document.getElementById('viewport'), el = null, id = '%1';
  if (/^[A-Z]$/.test(id)) document.querySelectorAll('.artboard').forEach(function (a) { if (a.getAttribute('data-artboard') === id) el = a.shadowRoot.querySelector('.sb-frame'); });
  else document.querySelectorAll('.artboard').forEach(function (a) { el = el || a.shadowRoot.querySelector('[data-region="' + id + '"]'); });
  var r = el.getBoundingClientRect();
  var x = r.left + r.width / 2, y = /^[A-Z]$/.test(id) ? r.bottom - 12 : r.top + r.height / 2;
  var o = { bubbles: true, composed: true, clientX: x, clientY: y, button: 0, pointerId: 7, pointerType: 'mouse', isPrimary: true };
  var t = el.getRootNode().elementFromPoint(x, y) || el;
  t.dispatchEvent(new PointerEvent('pointermove', o));
  if ('%2' === 'click') { t.dispatchEvent(new PointerEvent('pointerdown', o)); vp.dispatchEvent(new PointerEvent('pointerup', o)); }
})())").arg(id, how));
        }
        // a click on the canvas where nothing of the design is (the gap left of the first artboard)
        void atNothing() {
            js(R"((function () {
  var vp = document.getElementById('viewport'), r = vp.getBoundingClientRect(), x = r.left + 4, y = r.bottom - 4;
  var o = { bubbles: true, composed: true, clientX: x, clientY: y, button: 0, pointerId: 7, pointerType: 'mouse', isPrimary: true };
  var t = document.elementFromPoint(x, y) || vp;
  t.dispatchEvent(new PointerEvent('pointerdown', o)); vp.dispatchEvent(new PointerEvent('pointerup', o));
})())");
        }
        // what the page posts on the bridge, as a page that says it itself would
        void say(const QString &json) { js("console.info('sb-canvas ' + JSON.stringify(" + json + "))"); }
        // the copied picture's file, as a file manager is told of it
        static QString copiedFile() {
            return QUrl::fromEncoded(QGuiApplication::clipboard()->mimeData()->data("x-special/gnome-copied-files").split('\n').value(1)).toLocalFile();
        }
        // the artboard so named in view (its tab clicked)
        bool show(const QString &board) {
            js(QString("Array.prototype.forEach.call(document.querySelectorAll('button'), function (b) { if (b.textContent === '%1') b.click(); })").arg(board));
            return QTest::qWaitFor([&] { return ask("window.sbCanvas.inView().id") == "\"" + board + "\""; }, 10000);
        }
        // the image button's menu, open on the artboard in view
        QObject *imageMenu() {
            QObject *menu = big->findChild<QObject *>("canvasImageMenu");
            QMetaObject::invokeMethod(big, "openImageMenu");
            return menu && QTest::qWaitFor([&] { return menu->property("opened").toBool() && !menu->property("board").isNull(); }, 10000) ? menu : nullptr;
        }
        // its row so named, clicked
        bool choose(const QString &row) {
            QObject *menu = imageMenu();
            return menu && press(menu, row);
        }
        bool press(QObject *menu, const QString &row, const QString &section = {}) {
            QQuickItem *i = nullptr;
            for (QQuickItem *r : itemsNamed(qvariant_cast<QQuickItem *>(menu->property("contentItem")), row))
                if (section.isEmpty() || r->property("lead").toString() == section)
                    i = r;
            if (!i || !i->isVisible() || !settledOn(*w, i))
                return false;
            QTest::mouseClick(w, Qt::LeftButton, {}, i->mapToScene({i->width() / 2, i->height() / 2}).toPoint());
            return true;
        }
        QObject *pictures() { return big->findChild<QObject *>("canvasPictures"); }
        QString toast() { return big->findChild<QObject *>("artifactToast")->property("message").toString(); }
        QVariantMap pick() { return big->property("pick").value<QJSValue>().toVariant().toMap(); }
        QString pickId() { return pick().value("id").toString(); }
        // ---- the comments that wait ----
        QQuickItem *list() { return itemsNamed(qobject_cast<QQuickItem *>(big), "canvasQueueList").value(0); }
        QStringList texts() {
            QStringList out;
            QVariant v = big->findChild<QObject *>("canvasQueue")->property("items");
            if (v.metaType() == QMetaType::fromType<QJSValue>())
                v = v.value<QJSValue>().toVariant();
            for (const QVariant &m : v.toList())
                out << m.toMap().value("text").toString();
            return out;
        }
        // a comment written on a part and added (with the comment tool on)
        bool add(const QString &part, const QString &text) {
            at(part, "click");
            if (!QTest::qWaitFor([&] { return pickId() == part && input->hasActiveFocus(); }, 5000))
                return false;
            mw.type(w, text);
            QTest::keyClick(w, Qt::Key_Return);
            return QTest::qWaitFor([&] { return !big->property("commentOpen").toBool(); }, 5000);
        }
        // "Review and send": the list, in place
        bool review() {
            QQuickItem *b = itemsNamed(qobject_cast<QQuickItem *>(big), "canvasQueueReview").value(0);
            if (!b || !settledOn(*w, b))
                return false;
            clickOn(w, b);
            return QTest::qWaitFor([&] { return list()->property("open").toBool() && list()->opacity() > 0.99; }, 5000)
                   && settledOn(*w, itemsNamed(list(), "canvasQueueSend").value(0));
        }
        // the list's Send pressed
        bool sendAll() {
            if (!list()->property("open").toBool() && !review())
                return false;
            QQuickItem *b = itemsNamed(list(), "canvasQueueSend").value(0);
            if (!b || !b->isEnabled() || !settledOn(*w, b))
                return false;
            const qsizetype before = attempts.size();
            clickOn(w, b);
            return QTest::qWaitFor([&] { return attempts.size() > before; }, 5000);
        }
        // an agent's new version: the server has it, and says so as an event
        void agentSaves(const QString &id, int version) {
            artifacts[id]["version"] = version;
            artifacts[id]["latest"] = version;
            mw.backend.handleEvent(QVariantMap{{"type", "artifact"}, {"project_id", mw.pid}, {"payload", QVariantMap{{"id", id}, {"version", version}, {"by", "h2"}}}});
        }
        // a real click of the mouse on the page (the user's own: the app sees it)
        void clickPage(QPointF where) { QTest::mouseClick(w, Qt::LeftButton, {}, web->mapToScene(where).toPoint()); }
        // That click, through: the app has seen its press (picks are taken again) and the page has
        // handled its release. The page is another process and gets the click a moment after the
        // app: pointer events a test then makes up in the page (at(), a pin) must come after it,
        // or the page takes the two for one gesture and picks nothing.
        // (the point is worked out after the ask()'s event-loop turn and just before the press:
        // a layout step landing in between would leave a point worked out earlier on the old
        // geometry — the click would land on what took the canvas's place)
        bool userClick(std::function<QPointF()> where) {
            const QString ups = "(function () { if (window.sbTestUps === undefined) { window.sbTestUps = 0; "
                                "window.addEventListener('pointerup', function () { window.sbTestUps++; }, true); } return window.sbTestUps; })()";
            const int before = ask(ups).toInt();
            clickPage(where());
            return QTest::qWaitFor([&] { return !big->property("pickGated").toBool(); }, 5000)
                   && QTest::qWaitFor([&] { return ask(ups).toInt() > before; }, 10000);
        }
        bool userClick(QPointF where) { return userClick([&] { return where; }); }
        // where a part is in the window (its middle), as the page says
        QPoint spot(const QString &part) {
            const QJsonArray r = QJsonDocument::fromJson(ask(QStringLiteral(R"((function () {
  var el = null; document.querySelectorAll('.artboard').forEach(function (a) { el = el || a.shadowRoot.querySelector('[data-region="%1"]'); });
  var r = el.getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2];
})())").arg(part)).toUtf8()).array();
            return web->mapToScene(QPointF(r.at(0).toDouble(), r.at(1).toDouble())).toPoint();
        }
    };

public slots:
    void opened(const QUrl &url) { m_opened << url; }

private: // (helpers of one or two features, written beside their tests)

    // Blocked (or the stream held) on a server dialled by a checked address (an http name, a mesh
    // IP), and the server goes down: the address is checked again, /whoami asked again, and when
    // it's back with a level that fits, the block lifts and everything loads. Down, the app says so
    // (not "connected").
    void blockedThenDown(const QString &base, bool plain) {
        ReleaseHost server;
        const quint16 port = server.server.serverPort();
        bool tooOld = true;
        server.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
            if (r.path == "/api/v1/whoami" || r.path == "/api/v1/health")
                return {200, tooOld ? R"({"version":"1.4.0","api":99,"api_min":99,"arch":"amd64","updatable":true})" : R"({"version":"99.0.0","api":2,"api_min":1,"arch":"amd64","updatable":true})", {}, -1};
            if (tooOld)
                return {426, R"({"error":"too old"})", {}, -1};
            if (r.path.startsWith("/api/v1/stream"))
                return {200, ": hi\n\n", {{"Content-Type", "text/event-stream"}}, -1, true};
            if (r.path == "/api/v1/last_event")
                return {200, R"({"id":1})", {}, -1};
            return {200, "[]", {}, -1};
        };
        Backend b(base.isEmpty() ? server.url() : base);
        QCOMPARE(b.plainMeshBase(), plain);
        int checks = 0;
        b.m_checkPlainHook = [&](const QString &, std::function<void(const QString &, bool, const QString &)> done) {
            ++checks; // (the name resolved, or the mesh route checked: to this server)
            QTimer::singleShot(0, &b, [done, port] { done({}, true, QString("http://127.0.0.1:%1").arg(port)); });
        };
        b.m_whoamiPoll.setInterval(300);
        b.refresh();
        QTRY_COMPARE(b.serverUpdate(), QString("app-too-old"));
        QVERIFY(b.connected());
        QTRY_VERIFY(server.to("/api/v1/whoami").size() >= 3);
        // the server goes down (it's being updated on its computer)...
        server.server.close();
        QTRY_VERIFY_WITH_TIMEOUT(!b.connected(), 5000);
        QVERIFY2(!b.error().isEmpty(), "down: says so");
        QTest::qWait(1000);
        QVERIFY(!b.connected()); // (not "connected" again while it's down)
        // ...and comes back, now serving this app
        tooOld = false;
        QVERIFY(server.server.listen(QHostAddress::LocalHost, port));
        QTRY_COMPARE_WITH_TIMEOUT(b.serverUpdate(), QString(), 6000);
        QTRY_VERIFY_WITH_TIMEOUT(!server.to("/api/v1/projects").isEmpty(), 5000);
        QTRY_VERIFY(b.connected());
        QVERIFY(b.error().isEmpty());
        if (plain)
            QVERIFY2(checks >= 2, qPrintable(QString::number(checks))); // (checked again after the drop)
        QVERIFY(b.m_baseChecked);
    }
    static QString artifactDocBody();
    static QJsonObject bodyOf(const MockGitHost &host, const QString &method, const QString &path);
    static QQuickItem *shownItem(QQuickWindow *win, const QString &name);
    static QQuickItem *dashCard(QQuickWindow *w, const QString &name);
    static void openNeeds(QQuickWindow *w, const QString &id = {});
    static QQuickItem *buttonOnRow(QQuickWindow *win, const QString &title, const QString &btnName);
    static bool stillHeld(QQuickItem *it);
    static void seedModals(MainWindowHarness &mw);
    static QObject *openModal(MainWindowHarness &mw, QQuickWindow *w, const QString &key);
    static QString readOnce(QQuickItem *row);
    static bool pressable(QQuickItem *i);
    static QString tabMisses(QQuickWindow *w, QQuickItem *body);
    static double threadCpuMs();
    static QVariantList syntheticHistory();
    static QString tableAnswer();
    static QHash<QString, QByteArray> lookThemes();
    static void writeTheme(const QString &dir, const QByteArray &toml);
    static QHash<QString, QByteArray> pickedThemes();
    static void pickedReads(QQuickItem *mark, QQuickItem *row, const QColor &panel, const QString &where);
    static QList<QQuickItem *> litRows(QQuickItem *in, bool all = false);
    static void pointerLightsRows(QQuickWindow *w, QObject *popup);
    static QPointF onQuestionLink(QQuickItem *t);
    static QObject *tipPopup(QmlHarness &h);
    static QRectF tipRect(QObject *tip);
    static QString tipSays(QmlHarness &h);
    static QPoint middleOf(QObject *o);
    static QList<QJsonObject> asked(const MockGitHost &host, const QString &method, const QString &path);
    static QString shownTextIn(QQuickItem *root);
    static void tapItem(QQuickWindow *w, QQuickItem *i);
    static void pickFrom(QQuickWindow *w, const char *menu, const QString &key);
    static QString operatorWarnings(const MainWindowHarness &mw);

    // Every project's work as GET /work answers it, for the Dashboard: one with a question and an
    // approval, one with a request to merge and an urgent alert, one whose automation failed, one
    // that can't be read and a quiet one.
    struct DashSeed {
        qint64 now = QDateTime::currentMSecsSinceEpoch();
        QJsonArray projects, feed;
        int reads = 0, usageReads = 0, status = 200;
        QStringList asked; // (each read's ?project=)
        double cost = 11.84;
        qint64 tokens = 9200000;
        static QJsonObject row(const char *kind, const char *id, const char *group, const char *title, const char *outcome, qint64 updated, QJsonObject more = {}) {
            QJsonObject r{{"kind", kind}, {"id", id}, {"group", group}, {"title", title}, {"outcome", outcome}, {"updated", updated}, {"new", false},
                          {"asks", QJsonArray()}, {"asks_total", 0}, {"pulls", QJsonArray()}};
            for (auto it = more.begin(); it != more.end(); ++it) r[it.key()] = it.value();
            return r;
        }
        static QJsonObject project(const QString &id, QJsonArray rows, qint64 updated, int more = 0) {
            QJsonObject counts{{"needs", 0}, {"ready", 0}, {"new", 0}, {"working", 0}};
            for (const auto &r : rows) counts[r.toObject()["group"].toString()] = counts[r.toObject()["group"].toString()].toInt() + 1;
            return {{"project_id", id}, {"chat", ""}, {"counts", counts}, {"rows", rows}, {"more", more}, {"updated", updated}};
        }
        void apply(MainWindowHarness &mw) {
            Backend &b = mw.backend;
            const qint64 min = 60000;
            b.m_projects = {QVariantMap{{"id", mw.pid}, {"name", "Storefront"}}, QVariantMap{{"id", "pj_two"}, {"name", "Website"}}, QVariantMap{{"id", "pj_api"}, {"name", "Payments API"}},
                            QVariantMap{{"id", "pj_app"}, {"name", "Mobile app"}}, QVariantMap{{"id", "pj_docs"}, {"name", "Handbook"}}};
            const QJsonObject question{{"id", "ib_q"}, {"kind", "question"}, {"project_id", mw.pid}, {"thread_id", "h1"}, {"created", now - 12 * min},
                                       {"body", "Should coupon codes ignore upper and lower case?"},
                                       {"ask", QJsonObject{{"kind", "choice"}, {"options", QJsonArray{QJsonObject{{"label", "Ignore case"}, {"recommended", true}}, QJsonObject{{"label", "Exact match"}}}}}}},
                push{{"id", "ib_p"}, {"kind", "approval"}, {"project_id", mw.pid}, {"thread_id", "h2"}, {"created", now - 30 * min},
                     {"body", R"({"action":"push_branch","repo":"storefront","chat_branch":"sb/release-notes","commit":"4c1e9a7b02d3"})"}};
            b.m_inbox = {question.toVariantMap(), push.toVariantMap()};
            projects = {
                project(mw.pid, {row("agent", "h1", "needs", "Fix the login form", "", now - 12 * min, {{"asks", QJsonArray{question}}, {"asks_total", 1}}),
                                 row("agent", "h2", "needs", "Write the release notes", "", now - 30 * min, {{"asks", QJsonArray{push}}, {"asks_total", 1}}),
                                 row("agent", "h3", "working", "Move the cart to the new API", "", now - 2 * min, {{"steps", QJsonObject{{"done", 3}, {"total", 7}, {"now", "Replace the old client"}}}})}, now - 2 * min, 4),
                project("pj_two", {row("alert", "fi_urgent", "needs", "Staging deploy failed", "", now - 40 * min),
                                   row("agent", "w1", "ready", "Faster checkout", "Checkout answers in 240 ms instead of 1.8 s", now - 50 * min,
                                       {{"new", true}, {"new_kind", "ready"}, {"pulls", QJsonArray{QJsonObject{{"repo", "website"}, {"number", 41}, {"title", "Faster checkout"}, {"state", "open"}, {"ready", true}, {"url", "https://example.invalid/41"}}}}})}, now - 40 * min),
                project("pj_api", {row("automation", "au_1", "needs", "Nightly dependency audit", "", now - 300 * min, {{"error", "The registry didn't answer"}})}, now - 300 * min),
                QJsonObject{{"project_id", "pj_app"}, {"chat", ""}, {"counts", QJsonObject()}, {"rows", QJsonArray()}, {"more", 0}, {"updated", now - 400 * min}, {"error", "its data is damaged"}},
                project("pj_docs", {}, now - 3 * 24 * 60 * min)};
            b.m_automations = {QVariantMap{{"id", "au_1"}, {"project_id", "pj_api"}, {"name", "Nightly dependency audit"}, {"enabled", true}, {"failing", true}}};
            b.m_server = {{"version", "1.99.0"}, {"work_all", true}, {"feed", true}};
            const auto post = [&](const char *id, const QString &pid, const char *kind, const char *severity, const char *title, const char *body, const char *source, qint64 at, bool read, bool pinned) {
                return QJsonObject{{"id", id}, {"project_id", pid}, {"thread_id", ""}, {"source", source}, {"kind", kind}, {"severity", severity}, {"title", title}, {"body", body},
                                   {"labels", QJsonArray()}, {"read", read}, {"pinned", pinned}, {"dismissed", false}, {"rev", 1}, {"created", at}, {"updated", at}};
            };
            feed = {post("fi_urgent", "pj_two", "alert", "urgent", "Staging deploy failed", "The image didn't build: **no space left** on the runner.", "Deploy watch", now - 40 * min, false, false),
                    post("fi_1", mw.pid, "digest", "info", "This morning", "3 requests merged, 1 waits for review.", "Morning digest", now - 90 * min, false, false),
                    post("fi_2", "pj_docs", "note", "info", "Release checklist", "Checklist body text.", "Release planner", now - 1500 * min, true, true),
                    post("fi_3", "pj_two", "list", "info", "Slow pages this week", "The product list and search.", "Speed watch", now - 3000 * min, true, false)};
            b.m_feedLoaded = false;
            const auto before = mw.custom;
            mw.custom = [this, &mw, before](const MockGitHost::Req &r, int &st, QByteArray &body) {
                if (before && before(r, st, body)) return true;
                if (r.method == "GET" && r.path == "/work") {
                    ++reads;
                    const QString only = QUrlQuery(r.query).queryItemValue("project");
                    asked << only;
                    if ((st = status) != 200) { body = R"({"error":"the database is locked"})"; return true; }
                    QJsonArray list;
                    for (const auto &p : std::as_const(projects))
                        if (only.isEmpty() || p.toObject()["project_id"].toString() == only) list.append(p);
                    body = QJsonDocument(QJsonObject{{"projects", list}, {"server", QJsonObject{{"items", QJsonArray()}, {"approvals", QJsonArray()}}}, {"now", now}}).toJson();
                } else if (r.method == "GET" && r.path == "/inbox") {
                    body = QJsonDocument(QJsonArray::fromVariantList(mw.backend.inbox())).toJson();
                } else if (r.method == "GET" && r.path == "/usage") {
                    ++usageReads;
                    body = QJsonDocument(QJsonArray{QJsonObject{{"project_id", mw.pid}, {"model_id", "opus"}, {"tokens", tokens}, {"input", tokens}, {"cost", cost}, {"requests", 212}}}).toJson();
                } else if (r.method == "GET" && r.path == "/feed") {
                    const QUrlQuery q(r.query);
                    QJsonArray items;
                    int unread = 0;
                    for (const auto &v : std::as_const(feed)) {
                        const QJsonObject i = v.toObject();
                        if (i["dismissed"].toBool() || (!q.queryItemValue("project").isEmpty() && i["project_id"].toString() != q.queryItemValue("project"))) continue;
                        items.append(i);
                        unread += !i["read"].toBool();
                    }
                    body = QJsonDocument(QJsonObject{{"items", items}, {"next", ""}, {"unread", unread}, {"open_alerts", 1}}).toJson();
                } else if (r.method == "PATCH" && r.path.startsWith("/feed/")) {
                    for (int n = 0; n < feed.size(); ++n) {
                        QJsonObject i = feed[n].toObject();
                        if (i["id"].toString() != r.path.mid(6)) continue;
                        for (const char *k : {"read", "pinned", "dismissed"})
                            if (r.body.contains(k)) i[k] = r.body.value(k);
                        i["rev"] = i["rev"].toInt() + 1;
                        feed[n] = i;
                        mw.patchedFeed = i.toVariantMap();
                        body = QJsonDocument(i).toJson();
                    }
                } else {
                    return false;
                }
                return true;
            };
        }
        void set(const QString &id, QJsonArray rows) {
            for (int i = 0; i < projects.size(); ++i)
                if (projects[i].toObject()["project_id"].toString() == id) projects[i] = project(id, rows, now);
        }
    };

    // ---- Work cards (switchboard-core: client-contract.md, "Work cards")
    // The Storefront coordinator's cards, with a server that takes marks and answers.
    struct WorkSeed {
        QJsonArray cards;
        QJsonObject counts;
        qint64 now = QDateTime::currentMSecsSinceEpoch(), min = 60000, seenAt = 0;
        int reads = 0;
        QList<QJsonObject> marks;
        QStringList answers;
        QJsonObject card(const char *id, const char *title, const char *group, const char *news, const char *outcome, int through, qint64 ago) const {
            return {{"id", id}, {"kind", "agent"}, {"title", title}, {"role", "implementer"}, {"status", QLatin1String(group) == QLatin1String("working") ? "running" : "idle"}, {"model_id", ""},
                    {"started", now - 60 * min}, {"updated", now - ago * min}, {"group", group}, {"new", *news != 0}, {"new_kind", news}, {"outcome", outcome},
                    {"proof", QJsonArray{}}, {"proof_total", 0}, {"artifacts", QJsonArray{}}, {"pulls", QJsonArray{}}, {"asks", QJsonArray{}},
                    {"checked_by", QJsonArray{}}, {"news", QJsonArray{}}, {"seen", 10}, {"seen_at", now - 90 * min}, {"through", through}};
        }
        static QJsonObject news(int id, const char *kind, const char *text, qint64 ts) { return {{"id", id}, {"kind", kind}, {"text", text}, {"ts", ts}, {"thread_id", "h1"}}; }
        QJsonObject pull(const char *repo, int number, const char *title, bool draft, const char *checks) const {
            return {{"thread_id", "h1"}, {"repo", repo}, {"project_id", "pj_window"}, {"kind", "pull_request"}, {"number", number},
                    {"url", QString("https://example.invalid/%1/pull/%2").arg(repo).arg(number)}, {"title", title}, {"branch", "sb/x"}, {"base", "main"},
                    {"state", "open"}, {"draft", draft}, {"checks", checks}, {"conflict", false}, {"ready", !draft}, {"created", now}, {"updated", now}};
        }
        WorkSeed() {
            seenAt = now - 90 * min;
            QJsonObject coupon = card("h1", "Fix the coupon field on Safari", "needs", "question", "Coupons paste and autofill again on Safari 19", 40, 4);
            coupon["asks"] = QJsonArray{QJsonObject{{"id", "ib_case"}, {"kind", "question"}, {"body", "Should coupon codes ignore case?"}, {"created", now - 4 * min},
                {"ask", QJsonObject{{"kind", "choice"}, {"allow_other", true}, {"options", QJsonArray{QJsonObject{{"label", "Ignore case"}, {"recommended", true}}, QJsonObject{{"label", "Keep as typed"}}}}}}}};
            coupon["report"] = "Coupons paste and autofill again.\n\n- **Fix:** the field reads both";
            coupon["report_at"] = now - 6 * min;
            coupon["pulls"] = QJsonArray{pull("storefront", 215, "Fix the coupon field on Safari", true, "pending")};
            coupon["checked_by"] = QJsonArray{QJsonObject{{"stage", "tester"}, {"thread_id", "t1"}, {"state", "passed"}}, QJsonObject{{"stage", "reviewer"}, {"state", "missing"}}};
            coupon["news"] = QJsonArray{news(40, "question", "Asked you a question", now - 4 * min), news(30, "report", "Reported its result", now - 6 * min),
                                        news(8, "artifact", "Wrote Why Safari drops the coupon", now - 100 * min)};
            QJsonObject api = card("h2", "Speed up the checkout API", "ready", "report", "Checkout answers in 240 ms instead of 1.8 s", 56, 12);
            api["pulls"] = QJsonArray{pull("storefront", 214, "Batch cart item loads in checkout", false, "passing"), pull("checkout-api", 88, "Load cart items in one query", false, "passing")};
            QJsonObject promo = card("h5", "Cut the autumn-drop promo", "new", "report", "Twelve seconds, silent", 44, 26);
            QJsonObject home = card("h4", "Autumn storefront homepage", "working", "", "", 50, 1);
            home["steps"] = QJsonObject{{"done", 3}, {"total", 5}, {"now", "Product page on a phone"}};
            QJsonObject dates = card("h7", "Show delivery dates in the cart", "earlier", "", "Merged: the cart shows a delivery date", 9, 300);
            cards = {coupon, api, promo, home, dates};
            counts = {{"needs", 1}, {"ready", 2}, {"new", 3}, {"working", 1}};
        }
        void seen(const QJsonObject &req) {
            marks << req;
            seenAt = now;
            for (const QJsonValue &m : req["cards"].toArray())
                for (int i = 0; i < cards.size(); ++i) {
                    QJsonObject c = cards[i].toObject();
                    if (c["id"] != m.toObject()["id"]) continue;
                    if (c["new"].toBool()) counts["new"] = counts["new"].toInt() - 1;
                    c["new"] = false; c["new_kind"] = ""; c["seen"] = m.toObject()["through"]; c["seen_at"] = now;
                    if (c["group"] == "new") c["group"] = "earlier";
                    cards[i] = c;
                }
        }
        void serve(MainWindowHarness &mw) {
            mw.backend.m_server.insert("work", true);
            mw.backend.m_inbox = {};
            const auto before = mw.custom;
            mw.custom = [this, before, pid = mw.pid](const MockGitHost::Req &r, int &status, QByteArray &body) {
                if (r.method == "GET" && r.path == "/projects/" + pid + "/work") {
                    ++reads;
                    body = QJsonDocument(QJsonObject{{"chat", "main"}, {"seen_at", seenAt}, {"counts", counts}, {"cards", cards}}).toJson();
                    return true;
                }
                if (r.method == "POST" && r.path == "/projects/" + pid + "/work/seen") {
                    seen(r.body);
                    body = R"({"changed":1})";
                    return true;
                }
                static const QRegularExpression preview("^/projects/[^/]+/pulls/([^/]+)/(\\d+)/preview$");
                if (const auto m = preview.match(r.path); m.hasMatch()) {
                    body = QJsonDocument(QJsonObject{{"repo", m.captured(1)}, {"number", m.captured(2).toInt()}, {"kind", "pull_request"}, {"title", "A request"}, {"state", "open"}, {"draft", false},
                          {"branch", "sb/x"}, {"base", "main"}, {"head_sha", QString(40, 'a')}, {"description_html", ""}, {"changed_files", 0}, {"additions", 0}, {"deletions", 0},
                          {"url", "https://example.invalid/pull"}, {"commits", QJsonArray{}}, {"files", QJsonArray{}}, {"checks", QJsonObject{{"state", "passing"}, {"runs", QJsonArray{}}}},
                          {"reviews", QJsonArray{}}, {"threads", QJsonArray{}}, {"unresolved", 0}, {"related", QJsonArray{}}, {"comments", QJsonArray{}},
                          {"agent", QJsonObject{{"thread_id", "h1"}, {"title", "Fix the login form"}, {"status", "idle"}, {"advisor", "none"}}},
                          {"gates", QJsonArray{}}, {"mergeable", true}, {"blocked", ""}}).toJson();
                    return true;
                }
                if (r.method == "POST" && r.path == "/inbox/ib_case/answer") {
                    answers << r.body["text"].toString();
                    QJsonObject c = cards[0].toObject();
                    c["asks"] = QJsonArray{}; c["group"] = "working"; c["status"] = "running";
                    cards[0] = c;
                    counts["needs"] = 0;
                    body = R"({"ok":true})";
                    return true;
                }
                if (before && before(r, status, body)) return true;
                // (a proof's picture is one: a broken one's warning names any item above it)
                if (r.method != "GET" || !r.path.startsWith("/blobs/")) return false;
                body = pngOf(640, 400, QColor("#3b6ea5"), "1");
                return true;
            };
        }
    };
    static void tap(QQuickWindow *w, QQuickItem *i);
    static QQuickItem *workNamed(QQuickItem *root, const QString &title);
    static QQuickItem *workTab(QQuickWindow *w);
    static QString groupsOf(QQuickItem *list);
    static int dotsOn(QQuickWindow *w);
    static QString keyRow(QQuickItem *item);

private slots:
    // switchboard_tests.cpp
    void initTestCase();
    // setup_tests.cpp
    void semverOrders();
    void apiLevelsCompare();
    void swbctlLockParses();
    void swbctlDownloads();
    void hostSetupReadsGoldens();
    void hostSetupNetworks();
    void hostSetupWaitsForTailnetLock();
    void serverAddressRules();
    void connectToPlainHttp();
    void welcomeNetworkChooser();
    void networkShots();
    void runHereSetsUpThisComputer();
    void serverUpdateOffers();
    void updateServerUploadsRelease();
    void tooOldClientAsksWhoami();
    void updateBanner();
    void toolsStepShowsDownload();
    void swbctlDownloadHardened();
    void swbctlRunReadsProtocol();
    void updateServerChecksThePin();
    void streamWaitsWhileTooOld();
    void coldStartLoadsEachOnce();
    void loadsAreShared();
    void callsWaitingForWhoamiGoWhenItFails();
    void streamHeldWhileWhoamiFits();
    void blockedLoopbackThenDown();
    void blockedPlainName();
    void blockedMeshIp();
    void heldPlainName();
    void sharedLoadSeesAChange();
    void quittingWaitsForLateRuns();
    void serverWorkStops();
    void sudoFieldClears();
    void hiddenAnimationsStop();
    void serverPaneDevNotice();
    void welcomeToolsErrorOnce();
    void plainHttpNeedsMeshRoute();
    // preview_tests.cpp
    void networkGuardAllowsOnlyBlobs();
    void previewSandboxMediaOnlyForPrPages();
    void mediaStreamPositions();
    void fetchMediaStreamsTheRange();
    void fetchMediaHoldsBackForASlowReader();
    void previewSandboxAllowsOnlyItsOwnPages();
    void previewThemeIsOptIn();
    void previewThemeVariables();
    void previewThemedPageFollowsTheTheme();
    // markdown_tests.cpp
    void markdownNeverLoadsRemoteImages();
    void markdownHeadingsUsePixelSizes();
    void markdownLinksChatIds();
    void markdownChatLinkedPlain();
    void markdownLinkedPlain();
    void artifactLinksSayTheTitle();
    void markdownRevisionRebindsTitles();
    void segmentsSplitClosedFences();
    void segmentsHandleUnterminatedFences();
    void segmentsHandleNestedBackticksAndTildes();
    void segmentsHandleIndentedCode();
    void segmentsCarryEveryRole();
    void highlighterEscapesHostileCode();
    void highlighterKnowsLanguages();
    void highlighterPaintsDiffLines();
    void highlighterKeepsColoursReadable();
    void highlighterCapsItsWork();
    void highlighterStaysLinear();
    void highlighterLeavesTextPlain();
    void codeLabelsAreExplicit();
    void openSegmentsAreNotCached();
    void fencesInNestedListsAreLifted();
    void structureCharactersStayOnTheirLine();
    void tokensNeverOverlap();
    void clipboardCopiesExactly();
    void codeBlocksWrapInsteadOfScrolling();
    void markdownTables();
    void markdownComesBackAboveATable_data();
    void markdownComesBackAboveATable();
    void markdownKeepsItsSelection();
    void longTextKeepsItsPlace_data();
    void longTextKeepsItsPlace();
    void transcriptTableShots();
    void transcriptRichTextShots();
    void markdownStylesMergingFragments();
    void filledDocumentsMatchTheHtml();
    // window_tests.cpp
    void helpOverlayFitsWindow();
    void windowShortcutsAndPalettes();
    void settingsAndAutomationsArePages();
    void settingsAndAutomationsKeepTheirMeasure();
    void settingsPageKeyboardAndGuards();
    void firstScreensTakeTheirClicks();
    void windowMarksAreTheAppIcon();
    void windowSidebarHides();
    void dockViewsStackSafely();
    // artifacts_tests.cpp
    void artifactPanelScrollsDeletesAndCloses();
    void artifactPanelShowsAPlanPage();
    void planAnswersGoToTheChat();
    void artifactFileNames();
    void artifactHtmlExportKeepsThePolicy();
    void artifactPanelOffersOnlyClickedLinks();
    void artifactDownloadsEachKind();
    void artifactViewerOpensAndEscCloses();
    void artifactViewerFullWindowToggle();
    void artifactsBrowserCloseButtonCloses();
    void chatArtifactsAreAskedOfTheServerByChat();
    void artifactTextOnlyWhileShown();
    void artifactSavedAsPlainPageSaysWhy();
    void artifactsViewListAndPreview();
    void artifactDismissRaceStaysDismissed();
    void artifactCacheShowsOnlyWhatIsStillNewest();
    void artifactLinksOpenOnlyArtifactIds();
    void artifactsDeletedIsOneSystemLine();
    void artifactsDeletedStaysVisibleInARun();
    void artifactGoneMarksItsCard();
    // downloads_tests.cpp
    void downloadSavesOnce();
    void downloadStopsAndResumes();
    void downloadWaitsAndGoesOn();
    void downloadCountsTheLastBytes();
    void downloadFailures();
    void downloadOpensOnlyWhenQuick();
    void downloadUnderTwoNamesIsOne();
    void downloadResumesUnderTheNameClicked();
    void downloadNamesAreSafe();
    void downloadKeepsAnSvgsName();
    void fileRowShowsItsDownload();
    void documentCardShowsItsDownload();
    // media_tests.cpp
    void pictureFileNames();
    void pictureDownloads();
    void videoPlayerPosterDownloadEnlarge();
    void picturesComeOnce();
    void videoPlayerEnlargeHandsOverTheFetchedFile();
    void lightboxStepsBetweenVideos();
    void mediaGroupTiles();
    void posterDecodeIsStrict();
    void damagedPostersShowTheFallback();
    void attachmentGridGroupsVideosWithPictures();
    void windowDownloadsAPictureFromTheViewer();
    void attachmentStripTapAndRemove();
    void helperMediaGroupsUnderTheHelper();
    void consecutiveMediaGroups();
    void attachmentGridThumbnailsAndCaptions();
    void lightboxStepsThroughAMessagesPictures();
    void lightboxTapFoldsTheBars();
    void lightboxReadsALongPicture();
    void chatPanePictures();
    void clipboardCopiesPicture();
    // transcript_tests.cpp
    void todoPanelLinksChatTitles();
    void todoPanelStepper();
    void chatLinksOpenKnownChats();
    void deltasStreamIntoOneRow();
    void readyLineSaysHowLongTheStartTook();
    void storedEventsAreNotDuplicated();
    void userMessageCarriesAttachments();
    void warningsAndInterjections();
    void turnEndClosesTheRun();
    void historyMatchesLive();
    void helperCardShowsPassedOnGrant();
    void helperCardShowsModelAndPrice();
    void chatDoneUpdatesTheCard();
    void consultCardFollowsItsState();
    void consultChatsInTheApp();
    void viaOperatorNote();
    void adviceInTheTranscript();
    void adviceOpenSurvivesTranscriptRebuild();
    void adviceOpenSurvivesADroppedRow();
    void timerTimesInWords();
    void timersInTheTranscript();
    void reportShowsItsRunLine();
    void agentMessageShowsHandedFiles();
    void transcriptTextStaysInItsColumn_data();
    void transcriptTextStaysInItsColumn();
    void consultChatFitsTheNarrowestWindow();
    void agentMessagesFoldInTidyView();
    void compactionFoldsInTidyView();
    void labelsFollowTheKind();
    void stagesReadAsWords();
    void webSearchShowsItsQuery();
    void contextRefreshedLine();
    void relayedShowsNoLine();
    void artifactKeepsOneCard();
    void compactionSummaryFoldsIntoItsRow();
    void compactionFoldsLookalikeSummary();
    void compactionRowShot();
    void contextClearedLine();
    void chatHistoryStopsAtTheClear();
    void compactionWithoutSummaryKeepsTheNextAnswer();
    void endStreamingClearsCaret();
    void approvalResolvesInPlace();
    void queuedUntilTheAgentTakesIt();
    void modelWaitIsWaitingNotFailed();
    void modelWaitOnStatusEvents();
    void runningCommandLine();
    void runningCommandOnOpen();
    void sendNowWaitsForCommand();
    void answerShowsOnItsQuestion();
    void closedQuestionLooksClosed();
    void openQuestionNeverLooksClosed();
    void planStatesReadAgainAfterAReconnect();
    void bootstrapApprovalCardStates();
    void memoryTidiedLine();
    void questionLinksItsArtifact();
    void needsYouLinksOpenInTheirProject();
    void questionPreviewsNameTheArtifact();
    void askOptionLabelsStayWhole();
    // look_tests.cpp
    void confirmButtonIgnoresADoubleClick();
    void linksShowThePointingHand();
    void roundedImageShowsUnderSoftwareRenderer();
    void closeButtonPartsFallbackWhenUnnamed();
    void iconsAreTintedAndContained();
    void theAppIconIsTheLaunchersIcon();
    void themeReadsPalette();
    void dockCountReadsOnAnyAccent();
    void themeFallsBack();
    void accentForegroundIsWhiteOnBlue();
    void lookKeepsToItsScale();
    void textReadsInEveryTheme();
    void sidebarFollowsTheCompositorsBlur();
    void componentsPage();
    void transcriptCardCorners();
    // settings_tests.cpp
    void backupsPaneLoadsCleanBeforeTheServerAnswers();
    void settingsPageOpensAndCloses();
    void archivedChatsPage();
    void archivedChatsOnAnOlderServer();
    void usagePaneOfAnOlderServer();
    void usagePaneFiltersAndPlans();
    void prefsLiveInTheAppsDirectory();
    void exportPane();
    void settingsStateShots();
    void settingsShots();
    // review_tests.cpp
    void diffModelNumbersLinesAndAnchors();
    void diffModelMatchesTheServersFixture();
    void reviewRowsInTheTranscript();
    void diffViewGutterDragAndKeys();
    void reviewThreadReplyKeepsFocusAcrossReloads();
    void diffViewKeepsItsLineAcrossReloads();
    void stagedDiffIsTheApprovalsCommit();
    void stagedDiffShowsFilesReadOnly();
    void approvalsOfferTheStagedDiff();
    // narration_tests.cpp
    void toolProgressUpdatesInPlace();
    void stepsFoldIntoOneWorkRow();
    void narrationFoldsIntoTheWorkRow();
    void narrationFoldsLiveWhenTheStepArrives();
    void narrationKeepsWhatMatters();
    void narrationAfterTheQuestionGoesUnderItsCard();
    void narrationAfterTheReportGoesUnderItsCard();
    void narrationFollowsStoredEvents();
    void narrationOpensInTheWorkRow();
    void narrationRowsKeepTheirState();
    void narrationLoadScales();
    void narrationOpenRowKeepsItsLines();
    void transcriptNarrationShots();
    // pulls_tests.cpp
    void pullRequestCardFollowsItsStatus();
    void backendKnowsThePulls();
    void pullsPanelGroupsByHelper();
    void pullDetailMergesOnlyTheSeenHead();
    void pullRequestCardShowsItsStatus();
    void pullRequestStateShots();
    void pullOpensInOneView();
    void pullChipsAndDrafts_data();
    void pullChipsAndDrafts();
    void pullOnAnOlderServer();
    void pullDetailGateChipsFit();
    void pullDetailWithoutChecks();
    void pullDetailStageGates();
    // skills_tests.cpp
    void skillsInTheTranscript();
    void skillFoldersAndImport();
    void skillImportAndDeleteCards();
    void inboxSkillImportLoadsFirst();
    // devices_tests.cpp
    void deviceScreenRecords();
    void deviceScreenFrames();
    void deviceScreenStream();
    void deviceViewerWindow();
    void storageTintsStayApart();
    void androidResourceRows();
    void androidProjectSection();
    void androidSettingsCard();
    void addingAMachineIsConfirmed();
    void addMachineWords();
    void androidMachineLimit();
    void androidMachineView();
    void deviceWatchInTheWindow();
    void androidEgressBlocked();
    void androidReachesAServer();
    void deviceWatchReachesAServer();
    // browser_tests.cpp
    void browserActionRecords();
    void browserScreenStream();
    void browserViewerWindow();
    void browserResourceRows();
    void browserProjectSection();
    void browserSettingsCard();
    void browserMachineViews();
    void browserCantCard();
    void browserNotOnThisServer();
    void browserWatchInTheWindow();
    void browserControlRules();
    void browserTakeControlWindow();
    void browserClickOnPageAndLog();
    void reducedMotionFollowsTheDesktop();
    void browserEgressBlocked();
    void browserReachesAServer();
    // resources_tests.cpp
    void resourcesStoreFollowsTheEvents();
    void resourcesFirstUseCardAndKinds();
    void resourcesProjectSection();
    void resourcesSettingsPane();
    void resourcesDockerWithoutVm();
    void resourcesMachineView();
    void resourcesInTheWindow();
    void resourcesReachAServer();
    void resourcesOnARealDocker();
    void resourcesMachineRowsAndNotice();
    void resourcesChipAndList();
    void resourcesListEdges();
    // header_tests.cpp
    void timersChipListsAndCancels();
    void connectedToolsChipListsTheProjectsServers();
    void statusPillFollowsTheAgentState();
    void startShowsItsSteps();
    void chatDockInTheWindow();
    void chatDockPullRequestStates();
    void chatDockCountsUnsentComments();
    void chatDockRightToLeft();
    void timersLiveShots();
    void overflowMenuAndHeaderLevels();
    void overflowMenuRowsAndKeys();
    void headerFormHoldsAsTheStatusChanges();
    void chatDockIconsInTheHeader();
    // project_tests.cpp
    void projectAdvisorChoiceSurvives();
    void projectDialogSections();
    void projectDialogCloseButtonCloses();
    void projectStateShots();
    void projectShots();
    void projectDefaultEffort();
    void projectModelListNamesTheAccount();
    void projectAgentModel();
    void projectModelsFitNarrowWindows();
    void projectStageAgents();
    void projectKeepsModelsTheListLacks();
    // repos_tests.cpp
    void repoPickerToggles();
    void repoBranchField();
    void repoResync();
    void registryLogins();
    void repoPickerUrlForm();
    void repoPickerCornerCloseHover();
    void repoPickerSourceListScrolls();
    void repoPickerKeyboard();
    void repoPickerStates();
    void repoPickerDesignShots();
    void repoPolicyPaneLoads();
    // automations_tests.cpp
    void automationsGroupHeadersTakeTheirSpace();
    void schedulePresetsRoundTrip();
    void scheduleInWords();
    void scheduleShortTimes();
    void automationEventsKeepTheListLive();
    void automationsInTheTranscript();
    void schedulePickerReportsTheDefinition();
    void scheduleNextMoment();
    void runOutcomeInWords();
    void automationCardWarnsAboutPushes();
    // models_tests.cpp
    void advisorDefaultSurvivesNewModels();
    void providersOpenCollapsed();
    void modelNames_data();
    void modelNames();
    void modelsReadWithoutIds();
    void modelRows();
    void olderVersionsFold();
    void modelSelectField();
    void modelListKeepsItsPlace();
    void modelTextGivesUpTheAccountFirst();
    void effortInModelPicker();
    void openProjectReloadsAfterReconnect();
    void modelsReloadWithoutRefresh();
    void savedModelsStayChosen();
    void providerRenameAndTier();
    void chatGptPlan();
    void chatGptPlanStops();
    void claudeSubscriptionProvider();
    void untestedModelLabels();
    void pickerKeepsItsModel();
    void effortRowIgnoresHover();
    // sidebar_tests.cpp
    void threadModelUpdatesRowsInPlace();
    void keyedModelKeepsTheRowsThatStay();
    void reconnectResyncsChats();
    void heldAgentMessageNotQueued();
    void queuedChatListed();
    void sidebarRowsEndFullyShownAfterQuickRebuilds();
    void pendingSpawnsInSidebar();
    void deleteArchivedSaysWhatItKept();
    void pendingSpawnsFollowTheirChat();
    void sidebarProjectNames();
    void sidebarStartsWithProjectsOnly();
    void sidebarSaysWhatsWrongWhileItLasts();
    void sidebarProjectsSortedAlphabetically();
    void sidebarProjectsSortedAlphabeticallyQML();
    void sidebarInitialProjectSelection();
    void lastProjectOpensOnStart();
    void sidebarAndChatPaneLoad();
    void sidebarListsOtherTopLevelChats();
    // shots_tests.cpp
    void readmeCaptures();
    void readmeMoreCaptures();
    // dashboard_tests.cpp
    void appOpensOnTheDashboard();
    void dashboardServerCard();
    void dashboardShowsEachProjectsWork();
    void dashboardNeedsYou();
    void answersSettleTheirCards();
    void dashboardFirstReadAndFailures();
    void workAllFollowsTheEvents();
    void workAllKeepsItsOrder();
    void workAllOnAnOlderServer();
    void dashboardUsageFollowsTheChats();
    void dashboardFeedColumn();
    void dashboardFeedShare();
    // modals_tests.cpp
    void windowModalsCloseOnEscape();
    void modalShots();
    void keyPressSaysWhatItsRowShows();
    void modalsShareOneFrame_data();
    void modalsShareOneFrame();
    void modalPagesReachedByTab();
    void modalsGiveTheFocusBack();
    void modalListsAndFormsTakeTheKeyboard();
    void modalPullRequestByKeyboard();
    void modalsKeepWhatsTyped();
    // overview_tests.cpp
    void overviewPanelShowsTheCoordinatorsWork();
    void planRibbonSitsAboveTheComposer();
    void overviewPanelEmpty();
    void overviewPanelNarrowAndKeys();
    // canvas_tests.cpp
    void canvasComposerPlacesAndComposes();
    void canvasCommentsMessageMatchesTheSharedCases();
    void canvasCommentsGoThroughTheApp();
    void canvasPinOpensItsComment();
    void canvasQueueEditsRemovesAndDiscards();
    void canvasQueueHoldsTheVersionAndSurvives();
    void canvasKeysLeaveTheDesignsFields();
    void canvasCommentKeepsItsVersion();
    void canvasFailedSendKeepsTheQueue();
    void canvasCommentMentionsAModel();
    void canvasFailureAfterLeavingIsSaid();
    void canvasCommentsWithTwoModelsSayWhy();
    void canvasHistoryStaysShort();
    void canvasLevelOneAppsStillWork();
    void canvasPageCantKeepTheUser();
    void canvasTapAfterATouchTakenAway();
    void canvasPickNeedsTheUsersPress();
    void canvasKeysGiveEscBack();
    void canvasPagePolicyStopsHandlers();
    void canvasTwinStartsClean();
    void canvasCommentsReachAServer();
    void canvasCopiesFromItsMenu();
    void canvasCopyAlwaysEnds();
    void canvasSavesPicturesAndPdfs();
    void canvasExportCancels();
    void canvasOffersSections();
    // documents_tests.cpp
    void documentPreviewsInTheModel();
    void documentCardShowsFirstPage();
    void attachmentPreviewEventUpdatesCard();
    void documentCommentText();
    void commentOnABoxSendsPageAndBox();
    void documentViewerOpensFromTheChat();
    void documentViewerFailureStates();
    // composer_tests.cpp
    void slashPickerActionsThenSkills();
    void queuedBubbleSendNow();
    // connections_tests.cpp
    void loopbackAuth();
    void loopbackAuthMcp();
    void loopbackAuthHeld();
    void mcpInTheTranscript();
    void mcpConnectionsRows();
    void mcpToolsSheet();
    void mcpConnectDialog();
    void mcpApprovalCardStates();
    void mcpProjectSection();
    void mcpConnectScope();
    void automationMcpAskSwitch();
    void gitAppIconLink();
    void gitReplaceToken();
    void gitAccountFormAndRename();
    void gitAccountsShots();
    // history_tests.cpp
    void chatPaneBenchmark();
    void chatSwitchFrames();
    void chatHistoryCache();
    void chatHistoryPages();
    void chatPaneOpensAtItsEnd();
    void chatReadsBackPastRowlessEvents();
    void projectOpensOnItsKnownMainChat();
    // machines_tests.cpp
    void machinesTailscaleVersion();
    void machinesOutdated();
    void machinesPressure();
    void machinesMac();
    void machinePressureCard();
    void machineUsageStaysCentred();
    void docMachineShots();
    void machineStorage();
    // scrolling_tests.cpp
    void chatFollowsItsEnd();
    void wheelNotchLeavesTheEndAtOnce();
    void touchpadSwipeGlides();
    void pullDetailTallDescriptionScrolls();
    void pullOverviewScrollsToItsEnd_data();
    void pullOverviewScrollsToItsEnd();
    void touchpadSwipeInWebView();
    void smallWheelStepAtEndLands();
    void memoryOpensLargeAndScrolls();
    void latestPillHidesAtBottom();
    // mentions_tests.cpp
    void mentionTriggerRules();
    void mentionTokenText();
    void mentionsTable();
    void mentionPickerRows();
    void mentionTokensFollowEdits();
    void mentionComposer();
    void mentionPickerLight();
    void pickedRowShowsInEveryTheme();
    void menuRowsShowInEveryTheme();
    void menuRowsFollowKeysAndPointer();
    void zoneListKeepsClearOfItsField();
    void mentionTranscript();
    void mentionsLive();
    void mentionComposerReview();
    // hexcolors_tests.cpp
    void hexColorRules();
    void hexColorMarkdown();
    void hexColorComposer();
    void pickersKeepTheirClicks();
    void hexColorTranscript();
    // artifactrefs_tests.cpp
    void artifactRefRules();
    void artifactRefComposer();
    void artifactRefTranscript();
    // gauge_tests.cpp
    void contextGaugeCompactReadsTokOnly();
    void contextGaugePanelShowsBreakdown();
    void contextGaugePanelWithoutBreakdown();
    void contextGaugePanelThresholdWithoutBreakdown();
    void contextGaugePanelZeroRows();
    void contextGaugePanelCoordinatorWording();
    void contextGaugeNumberEdges();
    void contextGaugeKeepsADotInAGermanLocale();
    void contextGaugePanelCacheLine();
    void contextGaugePanelGrowsUpward();
    void contextGaugePanelStaysInsideTheWindow();
    void contextGaugePanelShowsTheChatsUse();
    void contextGaugeWithoutFigures();
    void contextGaugeAgeFormat();
    void chatUsageIsReadWhileWatched();
    // notifications_tests.cpp
    void notifyDescribesEachItem();
    void notifyNeedsYouOnceEach();
    void notifyClickOpensIt();
    void notifySparesTheChatInFront();
    void notifyModes();
    void notifyWithoutSound();
    void notifyClosesItself();
    void notifyAgentFinished();
    void notifyHeldWhileRecordIsRead();
    void notifyDBusArguments();
    void notifyWithoutSessionBus();
    void notifyChimeSound();
    void notifyKnownIdsStayBounded();
    void notifyForgetsADeletedChat();
    void notifyOverDBus();
    void notifyCacheFileIsWrittenWhole();
    void notifyChimeWithoutSoundOutput();
    void notifySettingsPane();
    void notifyClickInTheWindow();
    // video_tests.cpp
    void videoNotesFixture();
    void videoNotesClean();
    void chunkedUploadResumes();
    void uploadLimitsAndRoute();
    void blobFetchResumes();
    void blobStreamJumpsAhead();
    void blobStreamSurvivesADrop();
    void blobPutAsideKeepsItsStart();
    void blobLostKeepsWhatAPlayerReads();
    void blobTriesRunOutWithoutProgress();
    void blobServerWithoutRanges();
    void blobPlayerPlaysWhileItComes();
    void blobPlayerPlaysWhatCameOfALostOne();
    void blobPlayerSaysWhyItFailed();
    void blobPlayerWaitsForTheSize();
    void blobPlayerRestsOnceItLetsGo_data();
    void blobPlayerRestsOnceItLetsGo();
    void videoViewerClosesWithAVideoLoaded();
    void attachmentCacheHasALimit();
    void videoNotesStore();
    void sendVideoNotesPosts();
    void videoScrubberMaths();
    void videoViewerNotes();
    void videoViewerMarks();
    void videoViewerSendAndVersions();
    void videoViewerAskedAndMentions();
    // tips_tests.cpp
    void tipFollowsTheTheme();
    void tipKeepsItsWrittenLines();
    void tipSitsOverItsItem();
    void oneTipAtATime();
    void tipByKeyboard();
    void tipBesideItsItem();
    void tipTextsAreShort();
    // operator_tests.cpp
    void operatorTranscriptRows();
    void answeredViaOperator();
    void operatorLateReasoningMakesNoRow();
    void operatorDeepLinkForms();
    void operatorTranscriptTakesItsOwnEvents();
    void operatorReplayAndRetry();
    void operatorTextKeepsLinksInTheApp();
    void operatorDeepLinksLead();
    void operatorStreamFollowsTheServer();
    void operatorPageInTheWindow();
    void operatorOverEveryProject();
    void operatorFilesInTheWindow();
    void operatorUnsentConversationGoesAtTheNextStart();
    void operatorSettingsAndEntryPoints();
    void operatorConversationsAndStates();
    // deviceauth_tests.cpp
    void deviceTokenStore();
    void deviceTokenCorruptBackup();
    void confirmHoldThenSecretRetries();
    void approvalRequestsFromOtherDevices();
    void approvalModalShowsHowARemoteEndEnded();
    void notifyApprovalRequests();
    void confirmCardWaitsForAnOwnerDevice();
    void confirmCardDeniedOrGivenUpEnds();
    void confirmCardFollowsTheServersWordAndItsClock();
    void vaultFailureIsNotNoVault();
    void pairCodeCapsScopeAndSpending();
    void tokenKeysAreNormalized();
    void confirmBindsTheCanonicalTarget();
    void canonicalTargetVectors();
    void pairingGateHoldsEverythingElse();
    void localServerClaimAsksBeforeSendingTheSecret();
    void loopbackScratchServerIsNotAutoClaimed();
    void unpairedAppIsGatedInEveryMode_data();
    void unpairedAppIsGatedInEveryMode();
    void updateToPairedDevicesOnlyRaisesTheGate();
    void revokedDeviceStreamRefusalRaisesTheGate();
    void lostStreamSaysNotConnected();
    void wordlessStreamRefusalKeepsTheToken();
    void blobLoadCarriesTheDeviceToken();
    void claimThenRestoreAtAnotherServer();
    void deviceTokenLockHeldAcrossWrite();
    void credentialCopyExpiresAfterThePaneClears();
    void sbvkLoaderReadsTheSelectedFile();
    void unpairedAppAsksNoAdminRoute();
    void chatsDontWaitForSettingsLists();
    void aDeviceNeverAsksForOwnerLists();
    void ownerListsFollowTheScope();
    void anUnpairedAppHasTheOwnerLists();
    void overtakenListsBringNothingBack();
    void aDeletedProjectStaysDeleted();
    void anOlderProjectListDoesntReplaceANewer();
    void anOlderProjectFailureSaysNothing();
    void everyFirstRequestAllowsTheConnections();
    void whoamiCarriesThisDevicesScope();
    void signOutRevokesThisDeviceFirst();
    void revokedDeviceStaysGatedUntilPaired();
    void promotedDeviceReadsTheOwnersListsOnOpening();
    void vaultExportIsAcknowledgedOnceWritten();
    void claimAtAnotherServerWhileOwnIsDown();
    // work_tests.cpp
    void workTabListsAndOpens();
    void projectOpensOnItsTab();
    void workBesideTheChat();
    void workNarrowTakesTurns();
    void workByKeyboard();
    void workChecksMoveWhileUnderWay();
    void workDetailLeadsWithReview();
    void workDetailNamesModels();
    void workKeptByItsRequestLooksSeen();
    void chatNamesModels();
    void workReviewOpensTheRequest();
    void workOpensFromTheDashboard();
    void askOperatorNamesTheChat();
    void workListKeepsItsPlace();
    void workNeedsTheServersFlag();
};
