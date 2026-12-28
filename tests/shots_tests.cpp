#include "switchboard_tests.h"

// The README's pictures (SB_README_SHOTS=<dir>): the working day of switchboard-core's docs
// pictures (Dashboard, Needs you, Work), here in the coordinator's chat, an agent's chat, a
// canvas, Settings and Operator. Not an assertion: a capture.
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
    const QString pid = mw.pid;
    b.m_connected = true;
    b.m_providers = {QVariantMap{{"id", "pv"}, {"name", "Anthropic"}}, QVariantMap{{"id", "lab"}, {"name", "gpu-box vLLM"}}};
    b.m_models = {QVariantMap{{"id", "pv/claude-opus-5-5"}, {"provider_id", "pv"}, {"name", "claude-opus-5-5"}, {"caps", QVariantMap{}}},
                  QVariantMap{{"id", "pv/claude-haiku-5-5"}, {"provider_id", "pv"}, {"name", "claude-haiku-5-5"}, {"caps", QVariantMap{}}},
                  QVariantMap{{"id", "lab/qwen3-coder-30b"}, {"provider_id", "lab"}, {"name", "qwen3-coder-30b"}, {"caps", QVariantMap{}}}};
    b.m_projects = {QVariantMap{{"id", pid}, {"name", "Storefront"}}, QVariantMap{{"id", "pj_api"}, {"name", "Billing API"}}, QVariantMap{{"id", "pj_brand"}, {"name", "Brand kit"}},
                    QVariantMap{{"id", "pj_docs"}, {"name", "Docs site"}}, QVariantMap{{"id", "pj_app"}, {"name", "Mobile app"}}};
    b.m_projectId = pid;
    b.m_project = b.m_projects.first().toMap();
    struct T { const char *id; QString pj; const char *parent, *kind, *role, *title, *status; int agoMin; };
    for (const T &t : std::initializer_list<T>{
             {"main", pid, "", "orchestrator", "", "Storefront", "idle", 1},
             {"h1", pid, "main", "sub", "implementer", "Apple Pay on the cart page", "idle", 36},
             {"h2", pid, "main", "sub", "implementer", "Fix the coupon field on Safari", "idle", 9},
             {"h3", pid, "main", "sub", "implementer", "Search remembers your filters", "running", 1},
             {"h4", pid, "main", "sub", "implementer", "Rounding on split shipments", "idle", 9},
             {"h5", pid, "main", "sub", "implementer", "Order confirmation in dark mode", "idle", 2},
             {"h6", pid, "main", "sub", "implementer", "Zoom on product pictures", "idle", 70},
             {"a0", "pj_app", "", "orchestrator", "", "Mobile app", "idle", 40},
             {"a1", "pj_app", "a0", "sub", "implementer", "Delivery notifications", "running", 3}})
        b.m_threads.insert(t.id, QVariantMap{{"id", t.id}, {"project_id", t.pj}, {"parent_id", t.parent}, {"kind", t.kind}, {"role", t.role},
                                             {"title", t.title}, {"status", t.status}, {"created", now - (t.agoMin + 50) * min},
                                             {"updated", now - t.agoMin * min}, {"branch", QString("sb/%1").arg(t.id)},
                                             {"model_id", "pv/claude-opus-5-5"}, {"effort", "high"}});
    b.m_threadId = "main";
    qint64 seq = 0, at = now - 48 * min;
    auto add = [&](const QString &type, const QVariantMap &payload, int stepSec = 20) {
        QVariantMap e = ev(++seq, type, payload);
        at += stepSec * 1000;
        e["ts"] = at;
        b.m_chat.apply(e);
    };
    add("user_message", {{"text", "Three things before Friday: Apple Pay on the cart page, the rounding bug on split shipments, "
                                   "and the search filters forgetting what you picked."}});
    add("tool_call", {{"id", "c1"}, {"kind", "other"}, {"title", "switchboard_memory_search"}, {"status", "completed"},
                      {"input", "{\"query\":\"cart totals\"}"}, {"output", "MEMORY.md: totals are computed in server/cart/totals.ts"}});
    add("tool_call", {{"id", "c2"}, {"kind", "other"}, {"title", "switchboard_project_pull_requests"}, {"status", "completed"},
                      {"input", "{}"}, {"output", "Open pull requests: none."}});
    add("assistant_text", {{"message_id", "a1"}, {"text", "Three agents, one per change, in parallel:\n\n"
                                                          "- **Apple Pay on the cart page**: the button, the sheet and the merchant check.\n"
                                                          "- **Rounding on split shipments**: find where the cent goes, then fix `totals.ts`.\n"
                                                          "- **Search remembers your filters**: keep them on the way back from a product.\n\n"
                                                          "Each opens a draft pull request; nothing merges without you."}});
    const auto start = [&](const char *id, const char *title, const char *model, const char *task) {
        add("subagent_started", {{"child", id}, {"role", "implementer"}, {"title", title}, {"model", model}, {"task", task}});
    };
    start("h1", "Apple Pay on the cart page", "pv/claude-opus-5-5", "Add Apple Pay to the cart page: the button, the sheet with the cart's total, merchant validation. Open a draft PR.");
    start("h4", "Rounding on split shipments", "pv/claude-opus-5-5", "A two-parcel order is one cent off. Find where, fix it, add a test, open a draft PR.");
    start("h3", "Search remembers your filters", "lab/qwen3-coder-30b", "Filters are lost on the way back from a product. Keep them, with a test. Open a draft PR.");
    add("subagent_finished", {{"child", "h1"}, {"role", "implementer"}, {"title", "Apple Pay on the cart page"}}, 600);
    add("pull_request", {{"repo", "storefront"}, {"number", 412}, {"title", "Add Apple Pay to the cart page"}, {"from", "h1"},
                         {"kind", "pull_request"}, {"draft", false}, {"branch", "sb/h1"}, {"base", "main"}});
    add("assistant_text", {{"message_id", "a2"}, {"text", "Apple Pay is ready: **#412** passed its checks, a tester and a reviewer on another model. "
                                                          "The search filters are still being worked on, and the rounding fix needs a decision "
                                                          "from you: once per order, or for each parcel?"}});
    WorkSeed work;
    const QJsonObject question{{"id", "ib_round"}, {"kind", "question"}, {"project_id", pid}, {"thread_id", "h4"}, {"created", now - 9 * min},
                               {"body", "Tax rounding on split shipments\nA two-parcel order is one cent off. Should tax be rounded once for the whole order, or for each parcel as the invoice shows it?"},
                               {"ask", QJsonObject{{"kind", "choice"}, {"allow_other", true},
                                                   {"options", QJsonArray{QJsonObject{{"label", "Once per order"}, {"recommended", true}}, QJsonObject{{"label", "For each parcel"}}}}}}};
    const QJsonObject push{{"id", "ib_push"}, {"kind", "approval"}, {"project_id", pid}, {"thread_id", "h5"}, {"created", now - 2 * min},
                           {"body", R"({"action":"push_branch","repo":"storefront","chat_branch":"sb/tsf6mail01","commit":"38909ca83d2e"})"}};
    QJsonObject rounding = work.card("h4", "Rounding on split shipments", "needs", "", "", 40, 9);
    rounding["asks"] = QJsonArray{question};
    QJsonObject mail = work.card("h5", "Order confirmation in dark mode", "needs", "", "", 41, 2);
    mail["asks"] = QJsonArray{push};
    QJsonObject pay = work.card("h1", "Apple Pay on the cart page", "ready", "", "Shoppers can pay with Apple Pay straight from the cart", 42, 36);
    pay["pulls"] = QJsonArray{work.pull("storefront", 412, "Add Apple Pay to the cart page", false, "passing")};
    QJsonObject search = work.card("h3", "Search remembers your filters", "working", "", "", 43, 1);
    search["steps"] = QJsonObject{{"done", 2}, {"total", 5}, {"now", "Restore them on the way back"}};
    work.cards = {mail, rounding, pay, work.card("h6", "Zoom on product pictures", "new", "report", "Product pictures zoom in on a click or a pinch", 44, 70), search,
                  work.card("h7", "Show delivery dates in the cart", "earlier", "", "Merged: the cart shows a delivery date", 9, 300),
                  work.card("h8", "Gift wrap at checkout", "earlier", "", "Merged: shoppers can add gift wrap and a note", 8, 1500),
                  work.card("h9", "Faster product search", "earlier", "", "Merged: results come back in 90 ms", 7, 2900)};
    work.counts = {{"needs", 2}, {"ready", 1}, {"new", 1}, {"working", 1}};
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
    FakeOperator op;
    op.settings["model_id"] = "lab/qwen3-coder-30b";
    op.settings["proposable"] = QJsonArray{"send_message"};
    op.convs["op_day"] = FakeOperator::conv("op_day", "", "Health check", 1, false, 5);
    mw.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        const auto json = [&](const QJsonDocument &d) { body = d.toJson(); return true; };
        if (req.method == "GET" && req.path == "/inbox")
            return json(QJsonDocument(QJsonArray{push, question}));
        if (req.method == "GET" && req.path == "/projects/" + pid + "/pulls")
            return json(QJsonDocument(QJsonArray{work.pull("storefront", 412, "Add Apple Pay to the cart page", false, "passing"),
                                                 work.pull("storefront", 409, "Fix the coupon field on Safari", true, "passing")}));
        if (req.method == "GET" && req.path == "/projects/" + pid + "/artifacts")
            return json(QJsonDocument(artifactRows));
        if (req.method == "GET" && req.path == "/artifacts/ar_canvas")
            return json(QJsonDocument(QJsonObject{{"id", "ar_canvas"}, {"title", "Fernwood: autumn storefront"}, {"kind", "html"},
                                                  {"version", 3}, {"latest", 3}, {"author", "agent"}, {"content", canvas}, {"canvas", 2}}));
        if (req.method == "GET" && req.path == "/threads/h3")
            return json(QJsonDocument(QJsonObject{{"todos", QJsonArray{QJsonObject{{"content", "Reproduce it"}, {"status", "completed"}}, QJsonObject{{"content", "Keep them in the address"}, {"status", "completed"}},
                                                                       QJsonObject{{"content", "Restore them on the way back"}, {"status", "in_progress"}}, QJsonObject{{"content", "Test it"}, {"status", "pending"}},
                                                                       QJsonObject{{"content", "Open the draft PR"}, {"status", "pending"}}}}}));
        return op.handle(req, status, body);
    };
    work.serve(mw);
    b.m_automations = {QVariantMap{{"id", "au_1"}, {"project_id", "pj_api"}, {"name", "Nightly ledger check"}, {"enabled", true}, {"failing", true}}};
    b.m_inbox = {push.toVariantMap(), question.toVariantMap()};
    b.m_server = {{"version", "1.99.0"}, {"api", 4}, {"api_min", 1}, {"work", true}, {"operator", true}, {"operator_global", true}};
    b.rebuildTree();
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 1000);
    b.loadPulls();
    b.loadWork();
    QTRY_COMPARE(b.m_pulls.size(), 2);
    QTRY_VERIFY(!b.work().value("cards").toList().isEmpty());
    QTest::qWait(400);
    QTest::mouseMove(w, QPoint(1300, 900));
    const auto noCaret = [&] {
        if (QQuickItem *f = w->activeFocusItem())
            f->setFocus(false);
    };
    noCaret();
    mw.shot(w, "readme-chat");

    // the design canvas, large: a comment written above one part, a pin on one sent before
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
    mw.type(w, "One button: Shop the roast");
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
                                                          "WebKit. Draft PR **#409** is open."}});
    b.m_chat.endStreaming();
    QTest::qWait(800);
    w->resize(1320, 640);
    QTest::qWait(400);
    QTest::mouseMove(w, QPoint(1310, 630));
    noCaret();
    mw.shot(w, "readme-advisor");
    w->resize(1480, 1140);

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
    QTRY_VERIFY(!settings->property("visible").toBool());

    // Operator: a health check, and the message it proposes to an agent as a card
    const auto area = [](const char *name, const char *level, const char *text) { return QJsonObject{{"area", name}, {"level", level}, {"text", text}}; };
    op.push("user_message", "op_day", {{"text", "Run a health check"}});
    op.push("op_health", "op_day", {{"areas", QJsonArray{area("server", "ok", "Version 1.99.0"), area("machines", "ok", "2 machines, 5 active chats"), area("models", "ok", "7 models"),
                                                         area("agents", "ok", "2 running"), area("automations", "warn", "5 on; failing: Nightly ledger check"),
                                                         area("backups", "ok", "Last one 03:10")}}, {"took_ms", 212}});
    op.push("assistant_text", "op_day", {{"message_id", "o1"}, {"text", "One thing: **Nightly ledger check** in Billing API failed, because the bank's export for 26 December wasn't there yet. "
                                                                         "It has arrived since. Shall I ask the coordinator to run the check again?"}});
    op.push("user_message", "op_day", {{"text", "Yes, and have it look at the refunds that are stuck."}});
    QJsonObject send = FakeOperator::proposal("pr_send", "op_day");
    send["kind"] = "send_message";
    send["title"] = "Send a message · Billing API";
    send["target"] = QJsonObject{{"type", "chat"}, {"id", "tbill4main"}, {"name", "Billing API"}};
    send["changes"] = QJsonArray{QJsonObject{{"field", "text"}, {"label", "Message"}, {"before", ""}, {"text", true},
                                             {"after", "The bank export for 26 December is there now: run the ledger check again.\nThen find out why refunds over €500 are stuck, and tell me before you change anything."}}};
    send["effects"] = QJsonArray{"The agent acts on it with Billing API's permissions, and reads it as Operator's, approved by you", "It starts the chat's next turn",
                                 "Operator hears back when it finishes, asks you something or fails"};
    send["note"] = "The export landed at 04:20, after the check ran.";
    op.putProposal(send);
    w->resize(1320, 860);
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    QTRY_COMPARE(w->property("view").toString(), QString("operator"));
    b.openOperatorConversation("op_day");
    QTRY_VERIFY_WITH_TIMEOUT(!itemsNamed(w->contentItem(), "operatorChange").isEmpty(), 6000);
    QTest::qWait(800);
    QTest::mouseMove(w, QPoint(1300, 850));
    noCaret();
    mw.shot(w, "readme-operator");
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
        QVERIFY2(h.load("import QtQuick\nRectangle { width: 1400; height: 900; color: Ui.bg; AutomationsBrowser { objectName: \"ab\" } }"), qPrintable(h.warnings.join("\n")));
        h.backend.setEngine(h.view.engine());
        h.backend.m_projects = {QVariantMap{{"id", "pj_shop"}, {"name", "Storefront"}}, QVariantMap{{"id", "pj_mobile"}, {"name", "Mobile app"}},
                                QVariantMap{{"id", "pj_api"}, {"name", "Billing API"}}};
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
            mk("a5", "pj_api", "Certificate check", "0 7 * * 1", nextRuns(7, 0, {1}, 1), "Check every certificate and token expiry on the servers and report anything due within 30 days.", "pv/claude-haiku-5-5"),
            mk("a6", "pj_api", "Nightly ledger check", "0 4 * * *", nextRuns(4, 0, daily, 1), "Compare the ledger with the bank's export and report every difference.", "pv/claude-opus-5-5"),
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
