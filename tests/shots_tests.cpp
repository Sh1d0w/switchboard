#include "switchboard_tests.h"

// The README's pictures (SB_README_SHOTS=<dir>): one believable working day across three
// projects, the coordinator's chat with its agents, reports and a pull request, and the
// Dashboard over it all. Not an assertion: a capture.
void SwitchboardTests::readmeCaptures() {
    const QString dir = qEnvironmentVariable("SB_README_SHOTS");
    if (dir.isEmpty())
        QSKIP("set SB_README_SHOTS");
    const QByteArray oldShots = qgetenv("SB_SHOTS");
    const bool hadShots = qEnvironmentVariableIsSet("SB_SHOTS");
    qputenv("SB_SHOTS", dir.toUtf8());
    const auto restoreShots = qScopeGuard([&] { hadShots ? qputenv("SB_SHOTS", oldShots) : qunsetenv("SB_SHOTS"); });
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    Backend &b = mw.backend;
    const qint64 now = QDateTime::currentMSecsSinceEpoch(), min = 60000;
    const QString pid = "pj_shop", mob = "pj_mobile", infra = "pj_infra";
    b.m_connected = true;
    b.m_providers = {QVariantMap{{"id", "pv"}, {"name", "Anthropic"}}, QVariantMap{{"id", "lab"}, {"name", "gpu-box vLLM"}}};
    b.m_models = {QVariantMap{{"id", "pv/claude-opus-5-5"}, {"provider_id", "pv"}, {"name", "claude-opus-5-5"}, {"caps", QVariantMap{}}},
                  QVariantMap{{"id", "pv/claude-haiku-5-5"}, {"provider_id", "pv"}, {"name", "claude-haiku-5-5"}, {"caps", QVariantMap{}}},
                  QVariantMap{{"id", "lab/qwen3-coder-30b"}, {"provider_id", "lab"}, {"name", "qwen3-coder-30b"}, {"caps", QVariantMap{}}}};
    b.m_projects = {QVariantMap{{"id", pid}, {"name", "Storefront"}}, QVariantMap{{"id", mob}, {"name", "Mobile app"}},
                    QVariantMap{{"id", infra}, {"name", "Infra"}}};
    b.m_projectId = pid;
    b.m_project = b.m_projects.first().toMap();
    struct T { const char *id, *pj, *parent, *kind, *role, *title, *status; int agoMin; const char *machine; };
    for (const T &t : std::initializer_list<T>{
             {"main", "pj_shop", "", "orchestrator", "", "Storefront", "idle", 1, "m1"},
             {"h1", "pj_shop", "main", "sub", "coder", "Speed up the checkout API", "idle", 2, "m2"},
             {"h2", "pj_shop", "main", "sub", "coder", "Fix the coupon field on Safari", "idle", 9, "m1"},
             {"h3", "pj_shop", "main", "sub", "tester", "Checkout regression tests", "running", 1, "m1"},
             {"h4", "pj_shop", "main", "sub", "reviewer", "Review PR #214", "idle", 31, "m2"},
             {"m0", "pj_mobile", "", "orchestrator", "", "Mobile app", "idle", 40, "m1"},
             {"m1c", "pj_mobile", "m0", "sub", "coder", "Offline cart sync", "running", 3, "m2"},
             {"m2c", "pj_mobile", "m0", "sub", "designer", "Dark mode for the order screen", "idle", 55, "m1"},
             {"i0", "pj_infra", "", "orchestrator", "", "Infra", "idle", 120, "m1"},
             {"i1", "pj_infra", "i0", "sub", "coder", "Rotate the staging certificates", "done", 70, "m1"}}) {
        QVariantMap row{{"id", t.id}, {"project_id", t.pj}, {"parent_id", t.parent}, {"kind", t.kind}, {"role", t.role},
                        {"title", t.title}, {"status", t.status}, {"created", now - (t.agoMin + 50) * min},
                        {"updated", now - t.agoMin * min}, {"machine_id", t.machine}, {"branch", QString("sb/%1").arg(t.id)},
                        {"model_id", "pv/claude-opus-5-5"}, {"effort", "high"}};
        if (QString(t.id) == "h2")
            row["pending"] = 0;
        b.m_threads.insert(t.id, row);
    }
    b.m_collapsed.remove(pid);
    b.m_collapsed.remove(mob);
    b.m_inbox = {QVariantMap{{"id", "ib1"}, {"kind", "question"}, {"project_id", pid}, {"thread_id", "h2"},
                             {"body", "Coupon codes · case\nShould coupon codes match case-insensitively? Marketing prints them in caps."},
                             {"created", now - 6 * min}}};
    b.rebuildTree();
    b.m_threadId = "main";
    qint64 seq = 0, at = now - 14 * min;
    auto add = [&](const QString &type, const QVariantMap &payload, int stepSec = 20) {
        QVariantMap e = ev(++seq, type, payload);
        at += stepSec * 1000;
        e["ts"] = at;
        b.m_chat.apply(e);
    };
    add("user_message", {{"text", "Checkout feels slow on mobile, and the coupon field throws on Safari. Fix both, add "
                                   "regression tests, and open PRs for me to review."}});
    add("reasoning", {{"message_id", "r1"}, {"text", "Two independent fixes and a test suite: three agents in parallel."}});
    add("tool_call", {{"id", "c1"}, {"kind", "other"}, {"title", "switchboard_memory_search"}, {"status", "completed"},
                      {"input", "{\"query\":\"checkout performance\"}"}, {"output", "MEMORY.md: checkout reads carts through CartRepo"}});
    add("tool_call", {{"id", "c2"}, {"kind", "other"}, {"title", "switchboard_project_pull_requests"}, {"status", "completed"},
                      {"input", "{}"}, {"output", "Open pull requests: none."}});
    add("assistant_text", {{"message_id", "a1"}, {"text", "On it. Three agents, in parallel:\n\n"
                                                          "- **Speed up the checkout API**: profile `/api/checkout` and fix the slow path.\n"
                                                          "- **Fix the coupon field on Safari**: reproduce in WebKit, fix, add a test.\n"
                                                          "- **Checkout regression tests**: cover cart → coupon → payment end to end.\n\n"
                                                          "You'll get PRs to review; nothing merges without you."}});
    add("subagent_started", {{"child", "h1"}, {"role", "coder"}, {"title", "Speed up the checkout API"}, {"model", "pv/claude-opus-5-5"},
                             {"task", "Profile /api/checkout under the mobile load profile and fix what makes it slow. Open a draft PR."}});
    add("subagent_started", {{"child", "h2"}, {"role", "coder"}, {"title", "Fix the coupon field on Safari"}, {"model", "lab/qwen3-coder-30b"},
                             {"task", "The coupon input throws on Safari 19. Reproduce it in WebKit, fix it, add a test, open a draft PR."}});
    add("subagent_started", {{"child", "h3"}, {"role", "tester"}, {"title", "Checkout regression tests"}, {"model", "pv/claude-haiku-5-5"},
                             {"task", "End-to-end tests for cart → coupon → payment, run on every PR."}});
    add("subagent_finished", {{"child", "h2"}, {"role", "coder"}, {"title", "Fix the coupon field on Safari"}}, 240);
    add("pull_request", {{"repo", "storefront"}, {"number", 215}, {"title", "Fix the coupon field on Safari"}, {"from", "h2"},
                         {"kind", "pull_request"}, {"draft", true}, {"branch", "sb/h2"}, {"base", "main"}});
    add("subagent_finished", {{"child", "h1"}, {"role", "coder"}, {"title", "Speed up the checkout API"}}, 120);
    add("pull_request", {{"repo", "storefront"}, {"number", 214}, {"title", "Batch cart item loads in checkout (p95 1.8 s → 240 ms)"},
                         {"from", "h1"}, {"kind", "pull_request"}, {"draft", true}, {"branch", "sb/h1"}, {"base", "main"}});
    add("assistant_text", {{"message_id", "a2"}, {"text", "Both fixes are in as draft PRs: **#214** (checkout, p95 1.8 s → 240 ms) "
                                                          "and **#215** (Safari coupon field). A reviewer on a different model is "
                                                          "checking #214, and the regression suite is still running. One question "
                                                          "for you in the inbox: should coupon codes ignore case?"}});
    b.m_todos = {QVariantMap{{"content", "Speed up the checkout API → PR #214"}, {"status", "completed"}},
                 QVariantMap{{"content", "Fix the coupon field on Safari → PR #215"}, {"status", "completed"}},
                 QVariantMap{{"content", "Checkout regression tests"}, {"status", "in_progress"}},
                 QVariantMap{{"content", "Independent review of #214"}, {"status", "in_progress"}},
                 QVariantMap{{"content", "Hand both PRs to you for merge"}, {"status", "pending"}}};
    const QVariantList mainTodos = b.m_todos;
    b.m_todos.clear(); // (the plan ribbon would take room from the picture; the Dashboard shows it)
    b.m_automations = {QVariantMap{{"id", "au1"}, {"project_id", pid}, {"name", "Nightly dependency audit"}, {"describe", "0 3 * * *"},
                                   {"enabled", true}, {"next", QVariantList{now + 9 * 3600000}}, {"failing", false}, {"running_thread", ""}},
                       QVariantMap{{"id", "au2"}, {"project_id", infra}, {"name", "Weekly backup restore test"}, {"describe", "0 6 * * 1"},
                                   {"enabled", true}, {"next", QVariantList{now + 50 * 3600000}}, {"failing", false}, {"running_thread", ""}}};
    b.m_machines = {QVariantMap{{"id", "m1"}, {"name", "workstation"}, {"online", true}},
                    QVariantMap{{"id", "m2"}, {"name", "gpu-box"}, {"online", true}},
                    QVariantMap{{"id", "m3"}, {"name", "nas"}, {"online", false}}};
    auto feedItem = [&](const char *id, const QString &pj, const char *kind, const char *title, const char *source, const char *body,
                        int agoMin, bool read, bool pinned) {
        return QVariantMap{{"id", id}, {"project_id", pj}, {"source", source}, {"kind", kind},
                           {"severity", kind == QLatin1String("alert") ? "urgent" : "info"}, {"title", title}, {"body", body},
                           {"labels", QVariantList{}}, {"read", read}, {"pinned", pinned}, {"dismissed", false}, {"rev", 1},
                           {"created", now - agoMin * min}, {"updated", now - agoMin * min}};
    };
    b.m_feed = {feedItem("fi_1", infra, "alert", "Staging deploy has failed", "Deploy watch",
                         "staging-412 stopped at the migration step; the previous build is still serving.", 25, false, false),
                feedItem("fi_2", pid, "note", "Release checklist 2.4", "Release planner",
                         "Two of five done: #214 and #215 wait for review, then the changelog and the tag.", 180, true, true),
                feedItem("fi_3", pid, "digest", "Morning digest", "Morning repo digest",
                         "12 commits overnight: three pull requests merged, the flaky checkout test fixed.", 140, false, false),
                feedItem("fi_4", pid, "list", "Dependency audit", "Nightly dependency audit",
                         "Two packages a minor version behind, none with a known vulnerability.", 360, true, false)};
    b.m_feedLoaded = true;
    b.m_feedUnread = int(std::count_if(b.m_feed.cbegin(), b.m_feed.cend(), [](const QVariant &v) { return !v.toMap().value("read").toBool(); }));
    b.m_server.insert("feed", true);
    // a design canvas the server built (tests/fixtures/readme-canvas-v2.html, kept up to date by the Go
    // test TestDesktopCanvasFixture), listed in the Artifacts view with the project's others
    QFile canvasFile(QString(FIXTURES "/readme-canvas-v2.html"));
    const QJsonArray artifactRows{
        QJsonObject{{"id", "ar_canvas"}, {"title", "Fernwood: autumn storefront"}, {"kind", "html"}, {"version", 3}, {"latest", 3}, {"updated", now - 4 * min}},
        QJsonObject{{"id", "ar_plan"}, {"title", "Plan: faster checkout API"}, {"kind", "plan"}, {"version", 2}, {"latest", 2}, {"updated", now - 52 * min}},
        QJsonObject{{"id", "ar_flow"}, {"title", "Checkout flow"}, {"kind", "mermaid"}, {"version", 1}, {"latest", 1}, {"updated", now - 3 * 60 * min}},
        QJsonObject{{"id", "ar_notes"}, {"title", "Release notes 2.4"}, {"kind", "markdown"}, {"version", 4}, {"latest", 4}, {"updated", now - 26 * 60 * min}}};
    b.m_artifacts = artifactRows.toVariantList();
    QVERIFY(canvasFile.open(QIODevice::ReadOnly));
    const QString canvas = QString::fromUtf8(canvasFile.readAll());
    mw.host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) {
        if (req.path.startsWith("/usage") && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"project_id", pid}, {"model_id", "opus"}, {"input", 4100000}, {"output", 520000},
                                                         {"cached", 0}, {"cache_write", 0}, {"cost", 11.84}, {"requests", 386}}}).toJson();
            return true;
        }
        if (req.path == "/settings/advisor" && req.method == "GET") {
            body = R"({"model":"pv/claude-opus-5-5"})";
            return true;
        }
        if ((req.path == "/providers" || req.path == "/models") && req.method == "GET") {
            body = QJsonDocument::fromVariant(req.path == "/providers" ? b.m_providers : b.m_models).toJson();
            return true;
        }
        if (req.path.startsWith("/feed") && req.method == "GET") {
            QJsonArray items;
            for (const auto &v : b.m_feed)
                items.append(QJsonObject::fromVariantMap(v.toMap()));
            body = QJsonDocument(QJsonObject{{"items", items}, {"next", ""}, {"unread", b.m_feedUnread}, {"open_alerts", 1}}).toJson();
            return true;
        }
        if (req.path.startsWith("/projects/") && req.path.endsWith("/pulls") && req.method == "GET") {
            const QString of = req.path.section('/', 2, 2);
            auto pr = [&](const char *th, int n, const char *title, const char *state, bool draft, const char *checks, const char *repo) {
                return QJsonObject{{"thread_id", th}, {"repo", repo}, {"project_id", of}, {"kind", "pull_request"}, {"number", n},
                                   {"url", QString("https://example.invalid/%1").arg(n)}, {"title", title}, {"branch", "sb/x"},
                                   {"base", "main"}, {"state", state}, {"draft", draft}, {"checks", checks}};
            };
            QJsonArray list;
            if (of == pid)
                list = {pr("h1", 214, "Batch cart item loads in checkout", "open", true, "passing", "storefront"),
                        pr("h2", 215, "Fix the coupon field on Safari", "open", true, "pending", "storefront"),
                        pr("h0", 211, "Show delivery dates in the cart", "merged", false, "passing", "storefront")};
            else if (of == mob)
                list = {pr("m1c", 88, "Offline cart sync with conflict merge", "open", false, "passing", "mobile")};
            else if (of == infra)
                list = {pr("i1", 41, "Rotate the staging certificates", "merged", false, "passing", "infra")};
            body = QJsonDocument(list).toJson();
            return true;
        }
        if (req.method == "GET" && req.path.section('?', 0, 0) == "/projects/" + pid + "/artifacts") {
            body = QJsonDocument(artifactRows).toJson();
            return true;
        }
        if (req.path == "/artifacts/ar_canvas" && req.method == "GET") {
            body = QJsonDocument(QJsonObject{{"id", "ar_canvas"}, {"title", "Fernwood: autumn storefront"}, {"kind", "html"},
                                             {"version", 3}, {"latest", 3}, {"author", "agent"}, {"content", canvas}, {"canvas", 2}}).toJson();
            return true;
        }
        if (req.path == "/machines" && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"id", "m1"}, {"name", "workstation"}, {"online", true}},
                                            QJsonObject{{"id", "m2"}, {"name", "gpu-box"}, {"online", true}},
                                            QJsonObject{{"id", "m3"}, {"name", "nas"}, {"online", false}}}).toJson();
            return true;
        }
        if (req.path == "/machines/m1/usage") {
            body = R"({"cpu":{"percent":38,"cores":16},"memory":{"used":21000000000,"total":64000000000},"disks":[{"roles":["system","docker","data"],"total":1000000000000,"free":620000000000}]})";
            return true;
        }
        if (req.path == "/machines/m2/usage") {
            body = R"({"cpu":{"percent":71,"cores":32},"memory":{"used":88000000000,"total":128000000000},"disks":[{"roles":["system"],"total":500000000000,"free":300000000000},{"roles":["docker","data"],"total":2000000000000,"free":410000000000}]})";
            return true;
        }
        auto todos = [&](QJsonArray items) { body = QJsonDocument(QJsonObject{{"todos", items}}).toJson(); return true; };
        auto td = [](const char *c, const char *st) { return QJsonObject{{"content", c}, {"status", st}}; };
        if (req.path == "/threads/h1")
            return todos({td("Profile /api/checkout", "completed"), td("Batch the cart item loads", "completed"),
                          td("Load test at 200 rps", "completed"), td("Open the draft PR", "completed")});
        if (req.path == "/threads/h3")
            return todos({td("Cart → coupon → payment happy path", "completed"), td("Expired and invalid coupons", "completed"),
                          td("Payment declined and retried", "in_progress"), td("Run on every PR", "pending")});
        if (req.path == "/threads/m1c")
            return todos({td("Queue cart edits offline", "completed"), td("Merge on reconnect", "in_progress"), td("Instrumented test", "pending")});
        if (req.path == "/threads/main")
            return todos({});
        return false;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1480, 1140);
    b.loadPulls();
    QTRY_COMPARE(b.m_pulls.size(), 3);
    QTest::qWait(400);
    QTest::mouseMove(w, QPoint(900, 1100));
    mw.shot(w, "readme-chat");
    b.m_todosOf.insert("main", mainTodos);
    w->setProperty("view", "dashboard");
    w->resize(1480, 960);
    QTest::qWait(1200);
    QTest::mouseMove(w, QPoint(1400, 30));
    mw.shot(w, "readme-dashboard");
    w->resize(1320, 648);
    QTest::qWait(600);
    QTest::mouseMove(w, QPoint(1300, 30));
    mw.shot(w, "readme-feed");
    w->resize(1480, 1140);

    // the design canvas, large: a comment written above one part, a pin on one sent before
    w->setProperty("view", "chat");
    w->resize(1640, 880); // (wide and short: the artboards get the room)
    b.openArtifact("ar_canvas", 0, false, true);
    auto *viewer = w->findChild<QObject *>("artifactViewer");
    QVERIFY(viewer);
    QTRY_VERIFY(viewer->property("opened").toBool());
    QQuickItem *web = nullptr;
    std::function<void(QQuickItem *)> find = [&](QQuickItem *i) {
        if (!web && i->inherits("QQuickWebEngineView") && i->isVisible())
            web = i;
        for (QQuickItem *c : i->childItems())
            find(c);
    };
    QTRY_VERIFY_WITH_TIMEOUT((find(w->contentItem()->parentItem() ? w->contentItem()->parentItem() : w->contentItem()), web), 10000);
    QObject *big = viewer->property("panel").value<QObject *>();
    QTRY_VERIFY_WITH_TIMEOUT(big->property("canvas").toBool(), 20000);
    QTest::qWait(800);
    big->setProperty("sentLog", QVariantMap{{"order", QVariantList{"B2"}},
                                           {"byId", QVariantMap{{"B2", QVariantList{QVariantMap{{"text", "Price first, then the grind"}, {"version", 3}}}}}}});
    QMetaObject::invokeMethod(big, "page", Q_ARG(QVariant, "mark"), Q_ARG(QVariant, QVariantList{"B2"}), Q_ARG(QVariant, QVariant()));
    QMetaObject::invokeMethod(big, "page", Q_ARG(QVariant, "tool"), Q_ARG(QVariant, "comment"), Q_ARG(QVariant, QVariant()));
    // (synthetic pointer events through the page's own handlers: the click path)
    QMetaObject::invokeMethod(web, "runJavaScript", Q_ARG(QString, QStringLiteral(R"((function click() {
  Element.prototype.setPointerCapture = function () {};
  var vp = document.getElementById('viewport'), el = null;
  document.querySelectorAll('.artboard').forEach(function (a) { el = el || a.shadowRoot && a.shadowRoot.querySelector('[data-region="A3"]'); });
  var r = el ? el.getBoundingClientRect() : { width: 0 };
  if (!r.width) return setTimeout(click, 50); // (not drawn yet)
  var o = { bubbles: true, composed: true, clientX: r.left + 40, clientY: r.top + r.height / 2, button: 0, pointerId: 7, pointerType: 'mouse', isPrimary: true };
  el.dispatchEvent(new PointerEvent('pointerdown', o));
  vp.dispatchEvent(new PointerEvent('pointerup', o));
})())")));
    QTRY_VERIFY_WITH_TIMEOUT(big->property("commentOpen").toBool(), 5000);
    mw.type(w, "One button: \"Shop the roast\", in terracotta");
    QTest::qWait(1200);
    QTest::mouseMove(w, QPoint(1630, 870));
    mw.shot(w, "readme-canvas");
    // (the comment put away unsent: its draft would hold the view open)
    big->setProperty("drafts", QVariantMap{});
    QMetaObject::invokeMethod(big, "closeComposer", Q_ARG(QVariant, false));
    QMetaObject::invokeMethod(viewer, "close");
    w->resize(1480, 1140);

    // the advisor: the Safari fix runs on a local model; stuck twice, it asks a frontier model
    b.closeArtifact();
    QTRY_VERIFY(!viewer->property("opened").toBool());
    {
        QVariantMap row = b.m_threads.value("h2").toMap();
        row["model_id"] = "lab/qwen3-coder-30b";
        b.m_threads.insert("h2", row);
    }
    b.selectThread("h2");
    QTest::qWait(600);
    b.m_chat.clear();
    seq = 0;
    at = now - 12 * min;
    add("user_message", {{"text", "The coupon input throws on Safari 19. Reproduce it in WebKit, fix it, add a test, open a draft PR."}});
    add("tool_call", {{"id", "s1"}, {"kind", "execute"}, {"title", "npx playwright test coupon --project=webkit"}, {"status", "failed"},
                      {"output", "TypeError: null is not an object (evaluating 'e.dataTransfer.getData')\n  at onBeforeInput (CouponField.tsx:41)"}});
    add("tool_call", {{"id", "s2"}, {"kind", "edit"}, {"title", "src/checkout/CouponField.tsx"}, {"status", "completed"}});
    add("tool_call", {{"id", "s3"}, {"kind", "execute"}, {"title", "npx playwright test coupon --project=webkit"}, {"status", "failed"},
                      {"output", "Expected \"AUTUMN10\", received \"\""}});
    add("advice", {{"situation", "stuck"},
                   {"question", "The coupon field fails only in WebKit. I guarded `e.dataTransfer?.getData()` and now the field stays empty. What am I missing?"},
                   {"advice", "Safari fills the field through **autofill**, and its `beforeinput` comes with no `dataTransfer`: "
                              "the text is in `e.data`. Read `e.data ?? e.dataTransfer?.getData('text')`, and add a WebKit test "
                              "for the autofill path, not only for paste."},
                   {"model", "pv/claude-opus-5-5"}, {"ms", 6100}}, 30);
    add("tool_call", {{"id", "s4"}, {"kind", "edit"}, {"title", "src/checkout/CouponField.tsx"}, {"status", "completed"}}, 40);
    add("tool_call", {{"id", "s5"}, {"kind", "edit"}, {"title", "e2e/coupon.spec.ts"}, {"status", "completed"}});
    add("tool_call", {{"id", "s6"}, {"kind", "execute"}, {"title", "npx playwright test coupon"}, {"status", "completed"},
                      {"output", "12 passed (chromium, firefox, webkit)"}}, 50);
    add("assistant_text", {{"message_id", "f1"}, {"text", "Fixed. Safari's autofill puts the code in `e.data`, not in "
                                                          "`dataTransfer`, so the field now reads both. A new WebKit test covers "
                                                          "autofill and paste; all 12 coupon tests pass in Chromium, Firefox and "
                                                          "WebKit. Draft PR **#215** is open."}});
    b.m_chat.endStreaming();
    QTest::qWait(800);
    QTest::mouseMove(w, QPoint(1470, 1130));
    mw.shot(w, "readme-advisor");

    // Settings → Models: a Claude subscription beside the API key and the local vLLM
    const qint64 day = 86400000;
    b.m_providers = {QVariantMap{{"id", "pv_s"}, {"name", "Claude plan"}, {"kind", "claude-subscription"}, {"has_key", true},
                                 {"base_url", "https://api.anthropic.com/v1"}, {"key_set", now - 40 * day}, {"expires", now + 325 * day}},
                     QVariantMap{{"id", "pv"}, {"name", "Anthropic"}, {"kind", "anthropic"}, {"base_url", ""}, {"has_key", true}, {"key_set", now - 90 * day}},
                     QVariantMap{{"id", "lab"}, {"name", "gpu-box vLLM"}, {"kind", "openai-compatible"}, {"base_url", "http://gpu-box.tail4c2e.ts.net:8000/v1"}, {"has_key", false}}};
    const QVariantMap claudeCaps{{"tools", true}, {"vision", true}, {"reasoning", true}, {"context", 200000}};
    b.m_models = {QVariantMap{{"id", "pv_s/claude-opus-5-5"}, {"provider_id", "pv_s"}, {"name", "claude-opus-5-5"}, {"tested", 0}, {"caps", claudeCaps}},
                  QVariantMap{{"id", "pv_s/claude-sonnet-5-5"}, {"provider_id", "pv_s"}, {"name", "claude-sonnet-5-5"}, {"tested", 0}, {"caps", claudeCaps}},
                  QVariantMap{{"id", "pv/claude-fable-5-2"}, {"provider_id", "pv"}, {"name", "claude-fable-5-2"}, {"tested", now - 2 * day}, {"caps", claudeCaps}},
                  QVariantMap{{"id", "pv/claude-opus-5-5"}, {"provider_id", "pv"}, {"name", "claude-opus-5-5"}, {"tested", now - 2 * day}, {"caps", claudeCaps}},
                  QVariantMap{{"id", "pv/claude-sonnet-5-5"}, {"provider_id", "pv"}, {"name", "claude-sonnet-5-5"}, {"tested", now - 2 * day}, {"caps", claudeCaps}},
                  QVariantMap{{"id", "pv/claude-haiku-5-5"}, {"provider_id", "pv"}, {"name", "claude-haiku-5-5"}, {"tested", now - 2 * day}, {"caps", claudeCaps}},
                  QVariantMap{{"id", "lab/qwen3-coder-30b"}, {"provider_id", "lab"}, {"name", "qwen3-coder-30b"}, {"tested", now - 6 * day},
                              {"caps", QVariantMap{{"tools", true}, {"context", 131072}}}}};
    b.m_modelsLoaded = true;
    emit b.modelsChanged();
    b.m_chat.clear();
    b.selectThread("main");
    QObject *settings = w->findChild<QObject *>("settings");
    QVERIFY(settings);
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 0));
    QTest::qWait(600);
    const QList<QQuickItem *> chevrons = itemsNamed(w->contentItem(), "providerDisclose");
    QCOMPARE(chevrons.size(), 3);
    for (QQuickItem *c : chevrons)
        QTest::mouseClick(w, Qt::LeftButton, {}, c->mapToScene(QPointF(10, c->height() / 2)).toPoint());
    QTest::qWait(800);
    QTest::mouseMove(w, QPoint(10, 1130));
    mw.shot(w, "readme-models");
    QMetaObject::invokeMethod(settings, "close");
}

// The README's single-component pictures, on the same story: the video card and the browser
// viewer (stacked into video-browser.webp), machines, automations and the first-run screen.
void SwitchboardTests::readmeMoreCaptures() {
    const QString dir = qEnvironmentVariable("SB_README_SHOTS"), media = qEnvironmentVariable("SB_README_MEDIA");
    if (dir.isEmpty())
        QSKIP("set SB_README_SHOTS");
    const qint64 now = QDateTime::currentMSecsSinceEpoch(), min = 60000;
    // (video-browser.webp needs a poster.png 1280x720 and a checkout.jpg 1280x800 in SB_README_MEDIA)
    QFile posterFile(media + "/poster.png"), frameFile(media + "/checkout.jpg");
    const bool withMedia = !media.isEmpty() && posterFile.open(QIODevice::ReadOnly) && frameFile.open(QIODevice::ReadOnly);
    const QByteArray posterPng = withMedia ? posterFile.readAll() : QByteArray(), frameJpg = withMedia ? frameFile.readAll() : QByteArray();
    if (!withMedia)
        qInfo("no poster.png and checkout.jpg in SB_README_MEDIA: the video and browser pictures are left out");
    if (withMedia) {
        const QString psha(64, 'e');
        const QString man = QString(R"({"sbvideo":1,"duration":12.0,"width":1920,"height":1080,"fps":30,)"
                                    R"("file":{"sha":"1111111111111111111111111111111111111111111111111111111111111111","name":"autumn-drop.mp4","mime":"video/mp4","size":8177938},)"
                                    R"("review":{"sha":"2222222222222222222222222222222222222222222222222222222222222222","size":4004211,"width":1280,"height":720},)"
                                    R"("poster":{"sha":"%1","w":1280,"h":720,"at":2.0}})").arg(psha);
        QVariantList events{
            ev(1, "user_message", {{"text", "Cut the autumn drop: twelve seconds, type-led, the Fernwood palette. Title card, the three pieces, the coupon on the last beat. Silent."}}),
            ev(2, "tool_call", {{"id", "v1"}, {"kind", "execute"}, {"title", "switchboard_motion render"}, {"status", "completed"}, {"output", "rendered autumn-drop.mp4 (12.0 s, 1920x1080)"}}),
            ev(3, "artifact", {{"id", "ar_vid"}, {"title", "Autumn drop: 12 s cut"}, {"kind", "video"}, {"version", 1}, {"action", "created"}}),
            ev(4, "assistant_text", {{"text", "Here is the cut: a word-by-word hook, the title card, the three pieces with their prices, and AUTUMN10 on the last beat. Twelve seconds, silent. A vertical cut for the feed is one word away."}}),
        };
        qint64 t = now - 6 * min;
        for (auto &e : events) {
            QVariantMap m = e.toMap();
            m["ts"] = (t += 40000);
            e = m;
        }
        MockGitHost host;
        host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
            if (r.path == "/threads/tv/events") {
                QVariantList page = events;
                for (auto &v : page)
                    v = Backend::leanEvent(v.toMap());
                out = QJsonDocument::fromVariant(page).toJson(QJsonDocument::Compact);
            } else if (r.path.startsWith("/artifacts/ar_vid")) {
                out = QJsonDocument(QJsonObject{{"id", "ar_vid"}, {"title", "Autumn drop: 12 s cut"}, {"kind", "video"}, {"version", 1}, {"latest", 1},
                                                {"content", man}}).toJson();
            } else if (r.path == "/blobs/" + psha) {
                out = posterPng;
            } else
                out = r.path.endsWith("/events") || r.path.endsWith("/todos") ? "[]" : "{}";
            return true;
        };
        AppHarness h(host.url(), "dark", 1025, 760);
        h.backend.setShowDetails(false);
        h.backend.m_projects = {QVariantMap{{"id", "pj_shop"}, {"name", "Storefront"}}};
        h.backend.m_projectId = "pj_shop";
        h.backend.m_threads.insert("main", QVariantMap{{"id", "main"}, {"project_id", "pj_shop"}, {"kind", "orchestrator"}, {"status", "idle"}, {"title", "Storefront"}});
        h.backend.m_threads.insert("tv", QVariantMap{{"id", "tv"}, {"project_id", "pj_shop"}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "designer"},
                                                     {"status", "idle"}, {"title", "Cut the autumn-drop promo"}, {"model_id", "pv/claude-opus-5-5"}});
        QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
        h.backend.selectThread("tv");
        QTRY_VERIFY(!h.backend.historyLoading());
        QTRY_VERIFY_WITH_TIMEOUT(!itemsNamed(h.view.contentItem(), "videoCardPoster").isEmpty(), 5000);
        QTest::qWait(1500);
        QVERIFY(h.view.grabWindow().save(dir + "/readme-video.png"));
    }
    if (withMedia) {
        ScreenServer srv;
        srv.onOpen = [&](QTcpSocket *s) {
            QByteArray recs = browserMeta("http://localhost:3000/checkout", "Checkout · Fernwood", 2, 2, 1280, 800);
            const QList<QJsonObject> acts{
                {{"t", double(now - 96000)}, {"kind", "navigate"}, {"text", "went to http://localhost:3000/checkout"}, {"url", "http://localhost:3000/checkout"}},
                {{"t", double(now - 82000)}, {"kind", "type"}, {"text", "typed 22 characters into #email"}},
                {{"t", double(now - 64000)}, {"kind", "type"}, {"text", "typed 20 characters into #address"}},
                {{"t", double(now - 41000)}, {"kind", "type"}, {"text", "typed 8 characters into #coupon"}},
                {{"t", double(now - 22000)}, {"kind", "click"}, {"text", "clicked 'Apply'"}, {"x", 1100}, {"y", 336}},
                {{"t", double(now - 9000)}, {"kind", "shot"}},
            };
            for (const auto &a : acts)
                recs += browserAction(a);
            char t[8];
            qToBigEndian<quint64>(quint64(now), t);
            recs += screenRecord('F', QByteArray(t, 8) + frameJpg);
            ScreenServer::send(s, recs, 4096);
        };
        QmlHarness h(200, 200, srv.url());
        h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Checkout regression tests"}, {"status", "running"}});
        h.backend.m_machines = {QVariantMap{{"id", "m1"}, {"name", "workstation"}, {"capability", QVariantMap{{"browser", QVariantMap{{"tier", "browser"}, {"limit", 0}}}}}}};
        QJsonObject br = browserRes("th", "running", now, 2);
        br["machine"] = "workstation";
        h.backend.handleEvent(resourceEv(br));
        h.backend.setEngine(h.view.engine());
        QVERIFY(h.load("import QtQuick\nItem {}"));
        QQmlComponent c(h.view.engine(), QUrl("qrc:/DeviceViewer.qml"));
        std::unique_ptr<QObject> o(c.createWithInitialProperties({{"threadId", "th"}, {"kind", "browser"}}, h.view.rootContext()));
        QVERIFY2(o, qPrintable(c.errorString()));
        auto *w = qobject_cast<QQuickWindow *>(o.get());
        w->resize(1025, 620);
        w->show();
        QVERIFY(QTest::qWaitForWindowExposed(w));
        QTRY_COMPARE(srv.open(), 1);
        auto *dev = qobject_cast<DeviceScreen *>(w->findChild<QObject *>("deviceScreen"));
        QTRY_COMPARE(dev->frames(), 1);
        QTest::qWait(1500);
        QVERIFY(w->grabWindow().save(dir + "/readme-browser.png"));
    }
    {
        HostSetup hostSetup;
        QmlHarness h(900, 594);
        h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
        h.backend.m_machines = {
            QVariantMap{{"id", "local"}, {"name", "This machine"}, {"online", true}, {"state", "active"}, {"running", 2}, {"capacity", 4}, {"labels", QVariantList{}},
                        {"info", QVariantMap{{"tailscale_version", "1.82.5"}}}},
            QVariantMap{{"id", "m_2"}, {"name", "gpu-box"}, {"online", true}, {"state", "active"}, {"running", 3}, {"capacity", 8}, {"labels", QVariantList{"gpu"}},
                        {"info", QVariantMap{{"hostname", "gpu-box"}, {"cpus", 32}, {"memory_mb", 131072}, {"tailscale_version", "1.82.5"}}}},
            QVariantMap{{"id", "m_3"}, {"name", "nas"}, {"online", false}, {"state", "active"}, {"running", 0}, {"capacity", 2}, {"labels", QVariantList{}},
                        {"info", QVariantMap{{"hostname", "nas"}, {"cpus", 4}, {"memory_mb", 8192}}},
                        {"disk", QVariantMap{{"free", 3.4 * (1LL << 30)}, {"total", 950 * (1LL << 30)}, {"low", true}}}},
        };
        QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                        " Material.background: Ui.raised; Material.foreground: Ui.strong; MachinesPane { objectName: \"pane\"; anchors.fill: parent } }"),
                 qPrintable(h.warnings.join("\n")));
        QTest::qWait(800);
        QVERIFY(h.view.grabWindow().save(dir + "/readme-machines.png"));
    }
    {
        // each schedule's real next runs, in Berlin time (days: 1 Monday .. 7 Sunday)
        const QTimeZone berlin("Europe/Berlin");
        const auto nextRuns = [&](int hour, int minute, const QList<int> &days, int count) {
            QJsonArray out;
            const QDate today = QDateTime::fromMSecsSinceEpoch(now, berlin).date();
            for (int i = 0; out.size() < count && i < 30; ++i) {
                const QDateTime at(today.addDays(i), QTime(hour, minute), berlin);
                if (days.contains(at.date().dayOfWeek()) && at.toMSecsSinceEpoch() > now)
                    out.append(double(at.toMSecsSinceEpoch()));
            }
            return out;
        };
        const QList<int> daily{1, 2, 3, 4, 5, 6, 7}, weekdays{1, 2, 3, 4, 5};
        MockGitHost host;
        host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
            if (r.path == "/automations/preview") {
                out = QJsonDocument(QJsonObject{{"next", nextRuns(3, 0, daily, 3)}}).toJson();
                return true;
            }
            if (r.path.endsWith("/runs")) {
                out = "[]";
                return true;
            }
            return false;
        };
        QmlHarness h(1400, 900, host.url());
        QVERIFY2(h.load("import QtQuick\nItem { width: 1400; height: 900; AutomationsBrowser { objectName: \"ab\" } }"), qPrintable(h.warnings.join("\n")));
        h.backend.setEngine(h.view.engine());
        h.backend.m_projects = {QVariantMap{{"id", "pj_shop"}, {"name", "Storefront"}}, QVariantMap{{"id", "pj_mobile"}, {"name", "Mobile app"}},
                                QVariantMap{{"id", "pj_infra"}, {"name", "Infra"}}};
        h.backend.m_project = h.backend.m_projects.first().toMap();
        h.backend.m_projectId = "pj_shop";
        emit h.backend.projectsChanged();
        const QVariantMap caps{{"tools", true}};
        h.backend.m_models = {QVariantMap{{"id", "pv/claude-opus-5-5"}, {"provider_id", "pv"}, {"name", "claude-opus-5-5"}, {"caps", caps}},
                              QVariantMap{{"id", "pv/claude-haiku-5-5"}, {"provider_id", "pv"}, {"name", "claude-haiku-5-5"}, {"caps", caps}}};
        h.backend.m_modelsLoaded = true;
        emit h.backend.modelsChanged();
        const auto mk = [&](const char *id, const char *pid, const char *name, const char *cron, const QJsonArray &next, const char *task, const char *model,
                            bool on = true) {
            return QVariantMap{{"id", id}, {"project_id", pid}, {"name", name}, {"cron", cron}, {"once_at", 0}, {"tz", "Europe/Berlin"}, {"enabled", on},
                               {"task", task}, {"model", model}, {"next", on ? next.toVariantList() : QVariantList{}}};
        };
        QObject *ab = h.find("ab");
        QVERIFY(ab);
        QMetaObject::invokeMethod(ab, "open");
        QTRY_VERIFY(ab->property("opened").toBool());
        h.backend.m_automations = {
            mk("a1", "pj_shop", "Nightly dependency update", "0 3 * * *", nextRuns(3, 0, daily, 1),
               "Update the dependencies, run the unit and checkout tests, and if they pass, open a draft pull request with the changes and the changelog lines.", "pv/claude-opus-5-5"),
            mk("a2", "pj_shop", "Morning digest", "30 8 * * 1-5", nextRuns(8, 30, weekdays, 1), "Summarise yesterday's merged pull requests, failing checks and open questions for the team.", "pv/claude-haiku-5-5"),
            mk("a3", "pj_mobile", "Crash report triage", "0 9 * * 1-5", nextRuns(9, 0, weekdays, 1), "Group last night's crash reports, link each group to an issue, and flag anything new.", "pv/claude-opus-5-5"),
            mk("a4", "pj_mobile", "Weekly release notes", "0 16 * * 5", nextRuns(16, 0, {5}, 1), "Draft the release notes for this week's build from the merged pull requests.", "pv/claude-haiku-5-5", false),
            mk("a5", "pj_infra", "Certificate check", "0 7 * * 1", nextRuns(7, 0, {1}, 1), "Check every certificate and token expiry on the servers and report anything due within 30 days.", "pv/claude-haiku-5-5"),
        };
        emit h.backend.automationsChanged();
        QTest::qWait(400);
        ab->setProperty("projectFilter", QVariant(""));
        QTest::qWait(400);
        QMetaObject::invokeMethod(ab, "select", Q_ARG(QVariant, "a1"));
        QTest::qWait(1500);
        if (QQuickItem *f = h.view.activeFocusItem())
            f->setFocus(false); // (no caret in the name field)
        QTest::qWait(300);
        QVERIFY(h.view.grabWindow().save(dir + "/readme-automations.png"));
    }
    {
        HostSetup hostSetup;
        Clipboard clipboard;
        QmlHarness h(800, 620);
        h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
        h.view.rootContext()->setContextProperty("clipboard", &clipboard);
        QVERIFY2(h.load("import QtQuick\nWelcome { choice: \"here\" }"), qPrintable(h.warnings.join("\n")));
        QTest::qWait(800);
        QVERIFY(h.view.grabWindow().save(dir + "/readme-first-run.png"));
    }
}
