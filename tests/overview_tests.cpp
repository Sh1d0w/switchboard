#include "switchboard_tests.h"

// The coordinator's chat has the Overview panel at its right: what needs you (the project's),
// its agents and their open pull requests (its tree's), the project's latest artifacts, in
// that order, with the counts, caps and sort rules of the spec; rows open what they show,
// and live events change rows in place. An agent's chat, a consult agent's, the Dashboard
// and no chat have no panel.
void SwitchboardTests::overviewPanelShowsTheCoordinatorsWork() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    OverviewSeed s;
    seedOverview(mw, s);
    Backend &b = mw.backend;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    auto *panel = w->findChild<QQuickItem *>("overviewPanel");
    QVERIFY(panel);
    QTRY_VERIFY(panel->isVisible());
    QTRY_COMPARE(panel->width(), 320.0); // (1440 with the sidebar: the transcript's column stays whole)
    QTRY_VERIFY(columnOf(w) >= 808);
    QVERIFY(panel->mapToScene({0, 0}).x() > w->findChild<QQuickItem *>("chatPane")->mapToScene({0, 0}).x()); // (at its right)

    // ---- sections, in order ----
    QQuickItem *needs = named(panel, "overviewNeeds"), *agents = named(panel, "overviewAgents");
    QQuickItem *pulls = named(panel, "overviewPulls"), *arts = named(panel, "overviewArtifacts");
    QVERIFY(needs && agents && pulls && arts);
    QVERIFY(needs->y() < agents->y() && agents->y() < pulls->y() && pulls->y() < arts->y());
    QTRY_VERIFY(textsIn(named(panel, "overviewCounts")).contains("4 need you"));
    const QString counts = textsIn(named(panel, "overviewCounts"));
    // (working: h1, h4 starting, h7 archived but working; queued: h2; the other tree's top1 isn't counted)
    QVERIFY2(counts.contains("3 working") && counts.contains("1 queued"), qPrintable(counts));

    // ---- Needs you: the project's, newest first, 3 at most; the badge counts them all ----
    QList<QQuickItem *> needRows = rowsNamed(needs, "overviewNeedRow");
    QCOMPARE(needRows.size(), 3);
    QVERIFY(textsIn(needRows[0]).contains("Which store should sessions use?"));
    QVERIFY(!textsIn(needRows[0]).contains("Redis or Postgres")); // (the first line)
    QVERIFY(textsIn(needRows[0]).contains("Coordinator"));
    QVERIFY(textsIn(needRows[0]).contains("Answer"));
    QVERIFY(textsIn(needRows[1]).contains("Approval · push sb/rate-limit"));
    QVERIFY(textsIn(needRows[1]).contains("Check the edge cases"));
    QVERIFY(textsIn(needRows[1]).contains("Review"));
    QVERIFY(textsIn(needRows[2]).contains("Tracker needs you to sign in again"));
    QVERIFY(textsIn(needRows[2]).contains("Connected tools")); // (no chat: the project's)
    QVERIFY(textsIn(needRows[2]).contains("Sign in"));
    QVERIFY(!textsIn(panel).contains("Another project's question"));
    QCOMPARE(textsIn(named(needs, "glanceBadge")), QString("4"));

    // ---- Agents: the sidebar's order, 5 until Show all; pending spawns of the tree ----
    auto agentRows = [&]() {
        QList<QQuickItem *> rows = rowsNamed(agents, "overviewAgentRow") + rowsNamed(agents, "overviewPendingRow");
        std::sort(rows.begin(), rows.end(), [](QQuickItem *a, QQuickItem *b) { return a->mapToScene({0, 0}).y() < b->mapToScene({0, 0}).y(); });
        QStringList out;
        for (QQuickItem *r : rows) out << r->property("title").toString();
        return out;
    };
    QTRY_COMPARE(agentRows(), (QStringList{"Check the edge cases", "Fix the login form", "Review the gateway change", "Archived but working", "Write the release notes"}));
    QCOMPARE(textsIn(named(agents, "glanceBadge")), QString("8")); // (h3, h1, h4, h7, h2, the docs spawn, h8, h5; not h6, not the other tree's)
    QQuickItem *more = named(agents, "overviewAgentsMore");
    QVERIFY(more && more->isVisible());
    QVERIFY(textsIn(more).contains("Show all"));
    mw.shot(w, "overview-busy-1440");
    QTest::mouseClick(w, Qt::LeftButton, {}, more->mapToScene(QPointF(more->width() / 2, more->height() / 2)).toPoint());
    QTRY_COMPARE(agentRows(), (QStringList{"Check the edge cases", "Fix the login form", "Review the gateway change", "Archived but working",
                                           "Write the release notes", "docs", "Ask the second opinion", "Audit the dependencies"}));
    QVERIFY(textsIn(more).contains("Show fewer"));
    // a row's words: the step of its plan, its state, its meter's figures
    QQuickItem *h1Row = rowsNamed(agents, "overviewAgentRow").value(1);
    QVERIFY(h1Row && h1Row->property("title").toString() == "Fix the login form");
    QTRY_VERIFY(textsIn(h1Row).contains("Fix the redirect"));
    QVERIFY(textsIn(h1Row).contains("working") && textsIn(h1Row).contains("1/3"));
    QVERIFY(textsIn(rowsNamed(agents, "overviewAgentRow").value(2)).contains("starting"));
    QVERIFY(textsIn(rowsNamed(agents, "overviewAgentRow").value(4)).contains("2 messages waiting"));
    QVERIFY(textsIn(rowsNamed(agents, "overviewPendingRow").value(0)).contains("Update the API reference"));
    QVERIFY(!textsIn(rowsNamed(agents, "overviewPendingRow").value(0)).contains("with the new headers")); // (the task's first line)
    // a todo_update repaints the step and the meter in place: the row is the same item
    b.handleEvent(streamEvent(50, "todo_update", "h1", {{"items", QVariantList{QVariantMap{{"content", "Reproduce it"}, {"status", "completed"}},
                                                                                 QVariantMap{{"content", "Fix the redirect"}, {"status", "completed"}},
                                                                                 QVariantMap{{"content", "Add a test"}, {"status", "in_progress"}}}}}));
    QTRY_VERIFY(textsIn(h1Row).contains("Add a test"));
    QVERIFY(textsIn(h1Row).contains("2/3"));
    QCOMPARE(rowsNamed(agents, "overviewAgentRow").value(1), h1Row);
    for (QQuickItem *r : rowsNamed(agents, "overviewAgentRow"))
        QCOMPARE(readOnce(r), QString());

    // ---- Pull requests: the tree's open ones (the dock pill's number), worst first ----
    QList<QQuickItem *> prRows = rowsNamed(pulls, "overviewPullRow");
    QCOMPARE(prRows.size(), 3);
    QVERIFY(textsIn(prRows[0]).contains("gateway #214") && textsIn(prRows[0]).contains("conflicts") && textsIn(prRows[0]).contains("Draft"));
    QVERIFY(textsIn(prRows[1]).contains("shop-web #212") && textsIn(prRows[1]).contains("failing"));
    QVERIFY(textsIn(prRows[2]).contains("gateway #205") && textsIn(prRows[2]).contains("passing"));
    QVERIFY(!textsIn(pulls).contains("Spike a search adapter") && !textsIn(pulls).contains("Release notes"));
    QCOMPARE(textsIn(named(pulls, "glanceBadge")), QString("3"));
    QQuickItem *dockPulls = w->findChild<QQuickItem *>("dockPulls");
    QVERIFY(dockPulls);
    QVERIFY2(dockParts(dockPulls).contains("3"), qPrintable(dockParts(dockPulls).join(",")));
    QVERIFY(named(pulls, "glanceLink")->property("visible").toBool());
    // a pr_status: the list is read again; the row changes its glyph and word, not its item
    s.pulls[1] = [&] { QJsonObject o = s.pulls[1].toObject(); o["checks"] = "passing"; return o; }();
    QVariantMap prEv = streamEvent(51, "pr_status", "h1", s.pulls[1].toObject().toVariantMap());
    prEv["project_id"] = mw.pid; // (the server's envelope names the project)
    b.handleEvent(prEv);
    QTRY_VERIFY(!textsIn(prRows[1]).contains("failing"));
    QList<QQuickItem *> prRows2 = rowsNamed(pulls, "overviewPullRow");
    QVERIFY(prRows2.contains(prRows[1]));
    QVERIFY(textsIn(prRows[1]).contains("passing"));
    QCOMPARE(prRows2.value(1), prRows[1]); // (both passing now: the higher number first)
    QCOMPARE(prRows2.value(2), prRows[2]);
    // an agent with a long title: its tip wraps beside the row, not across the window (SB_SHOTS)
    {
        const QVariantMap was = b.m_threads.value("h1").toMap();
        QVariantMap t = was;
        t["title"] = "Fix the login form: the redirect loop after a password reset, the remember-me checkbox that forgets, and the error text that overflows on narrow screens";
        b.handleEvent(streamEvent(52, "thread", "h1", t));
        QQuickItem *row = nullptr;
        QTRY_VERIFY((row = [&]() -> QQuickItem * {
            for (QQuickItem *r : rowsNamed(agents, "overviewAgentRow"))
                if (r->property("title") == t["title"])
                    return r;
            return nullptr;
        }()));
        const QPoint at = row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint();
        QTest::mouseMove(w, at + QPoint(1, 0));
        QTest::mouseMove(w, at);
        QTRY_VERIFY([&] {
            for (QObject *o : w->findChildren<QObject *>() + engine->findChildren<QObject *>()) // (the attached tip is the engine's)
                if (o->inherits("QQuickToolTip") && o->property("opened").toBool())
                    return true;
            return false;
        }());
        mw.shot(w, "overview-agent-tip");
        QTest::mouseMove(w, QPoint(5, 5));
        b.handleEvent(streamEvent(53, "thread", "h1", was));
        QTRY_VERIFY(rowsNamed(agents, "overviewAgentRow").value(1)->property("title").toString() == "Fix the login form");
    }

    // ---- Artifacts: the 10 changed last, newest first; the badge is the project's total ----
    QList<QQuickItem *> artRows = rowsNamed(arts, "overviewArtifactRow");
    QCOMPARE(artRows.size(), 10);
    QCOMPARE(textsIn(named(arts, "glanceBadge")), QString("37"));
    QVERIFY(textsIn(arts).contains("All 37"));
    {
        QVariantList sorted = s.artifacts.toVariantList();
        std::sort(sorted.begin(), sorted.end(), [](const QVariant &a, const QVariant &b) { return a.toMap().value("updated").toLongLong() > b.toMap().value("updated").toLongLong(); });
        for (int i = 0; i < 10; ++i)
            QVERIFY2(textsIn(artRows[i]).contains(sorted[i].toMap().value("title").toString()), qPrintable(QString::number(i)));
        QVERIFY(!textsIn(arts).contains(sorted[10].toMap().value("title").toString()));
    }
    // an 11th artifact changes: it comes to the top, the last goes
    s.artifacts.append(QJsonObject{{"id", "ar_new"}, {"title", "Brand new plan"}, {"kind", "plan"}, {"version", 1},
                                   {"updated", QDateTime::currentMSecsSinceEpoch()}, {"thread_id", "main"}});
    s.artifactsTotal = 38;
    QVariantMap artEv = streamEvent(52, "artifact", "main", {{"id", "ar_new"}, {"title", "Brand new plan"}, {"kind", "plan"}, {"version", 1}});
    artEv["project_id"] = mw.pid;
    b.handleEvent(artEv);
    QTRY_VERIFY(textsIn(rowsNamed(arts, "overviewArtifactRow").value(0)).contains("Brand new plan"));
    QCOMPARE(rowsNamed(arts, "overviewArtifactRow").size(), 10);
    QTRY_COMPARE(textsIn(named(arts, "glanceBadge")), QString("38"));

    // ---- clicks ----
    auto click = [&](QQuickItem *i) {
        if (!i) { QTest::qFail("click: no such item", __FILE__, __LINE__); return; }
        QTest::qWait(50);
        const QPoint at = i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint();
        QTest::mouseMove(w, at);
        QTest::mouseClick(w, Qt::LeftButton, {}, at);
    };
    // a pull request: its address, in the browser
    m_opened.clear();
    click(rowsNamed(pulls, "overviewPullRow").value(0));
    QTRY_COMPARE(m_opened, QList<QUrl>{QUrl("https://example.invalid/gateway/pull/214")});
    // its chat button, on hover: the agent's chat
    QQuickItem *prChat = nullptr;
    QTRY_VERIFY((prChat = rowsNamed(pulls, "overviewPullChat").value(0)));
    click(prChat);
    QTRY_COMPARE(b.threadId(), QString("h3"));
    QTRY_VERIFY(!panel->isVisible()); // (an agent's chat: no panel)
    b.selectThread("main");
    QTRY_VERIFY(panel->isVisible());
    // a pending spawn: nothing (another chat and back: Show all starts closed again)
    QTRY_VERIFY(rowsNamed(agents, "overviewPendingRow").isEmpty());
    click(named(agents, "overviewAgentsMore"));
    QTRY_VERIFY(!rowsNamed(agents, "overviewPendingRow").isEmpty());
    click(rowsNamed(agents, "overviewPendingRow").value(0));
    QTest::qWait(100);
    QCOMPARE(b.threadId(), QString("main"));
    // a Needs you row: the Dashboard's Needs you, with that item in view and marked
    QQuickItem *inbox = w->findChild<QQuickItem *>("needsYou");
    QVERIFY(inbox);
    click(rowsNamed(needs, "overviewNeedRow").value(1));
    QTRY_VERIFY(inbox->isVisible());
    QCOMPARE(inbox->property("markId").toString(), QString("ib_push"));
    mw.shot(w, "overview-needs-you-sheet");
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!inbox->isVisible());
    // an artifact: the Artifacts view, with it picked; the panel takes no clicks under it
    const quint64 clicks = b.m_artifactClicks;
    w->findChild<QObject *>("overviewScroll")->setProperty("contentY", 100); // (the section ends below the window)
    click(rowsNamed(arts, "overviewArtifactRow").value(0));
    QTRY_VERIFY(b.m_artifactClicks == clicks + 1);
    QObject *viewer = w->findChild<QObject *>("artifactViewer");
    QTRY_VERIFY(viewer->property("visible").toBool());
    QTRY_VERIFY(!panel->isEnabled());
    QMetaObject::invokeMethod(viewer, "close");
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QTRY_VERIFY(panel->isEnabled());
    // an agent: its chat
    click(rowsNamed(agents, "overviewAgentRow").value(0));
    QTRY_COMPARE(b.threadId(), QString("h3"));
    QTRY_VERIFY(!panel->isVisible());

    // ---- no panel: a consult agent, the Dashboard, no chat ----
    b.selectThread("h8");
    QTRY_COMPARE(b.threadId(), QString("h8"));
    QVERIFY(!panel->isVisible());
    b.selectThread("main");
    QTRY_VERIFY(panel->isVisible());
    w->setProperty("view", "dashboard");
    QTRY_VERIFY(!panel->isVisible());
    w->setProperty("view", "chat");
    QTRY_VERIFY(panel->isVisible());
    b.selectThread("top"); // (another top-level coordinator made through the API: its own tree)
    QTRY_COMPARE(b.threadId(), QString("top"));
    QTRY_VERIFY(panel->isVisible());
    QTRY_VERIFY(textsIn(named(panel, "overviewAgents")).contains("Spike: search"));
    QVERIFY(textsIn(named(panel, "overviewAgents")).contains("Not this tree's")); // (its pending spawn)
    QVERIFY(!textsIn(named(panel, "overviewAgents")).contains("Fix the login form"));
    QTRY_VERIFY(textsIn(named(panel, "overviewPulls")).contains("portal #45"));
    QVERIFY(!textsIn(named(panel, "overviewPulls")).contains("gateway #214"));
    b.m_threadId.clear();
    emit b.threadSelected();
    emit b.threadChanged();
    QTRY_VERIFY(!panel->isVisible());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    for (const QString &x : std::as_const(mw.warnings))
        QVERIFY2(!x.contains("OverviewPanel") && !x.contains("Glance"), qPrintable(x));
}

// The plan's ribbon sits between the transcript and the composer, as wide as the composer's
// card, at every width, in the coordinator's chat and an agent's; its stepper opens over
// the transcript, under the dock, and never covers the composer.
void SwitchboardTests::planRibbonSitsAboveTheComposer() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_todos = {QVariantMap{{"id", "1"}, {"content", "Read the gateway's middleware"}, {"status", "completed"}},
                 QVariantMap{{"id", "2"}, {"content", "Add rate limiting to the public gateway, per route"}, {"status", "in_progress"}},
                 QVariantMap{{"id", "3"}, {"content", "Report back"}, {"status", "pending"}}};
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->setMinimumWidth(600);
    auto *chat = w->findChild<QQuickItem *>("chatPane");
    auto *plan = w->findChild<QQuickItem *>("chatPlan");
    auto *dock = w->findChild<QQuickItem *>("chatDock");
    QVERIFY(chat && plan && dock);
    QQuickItem *ribbon = named(plan, "planRibbon"), *card = named(plan, "planCard");
    QVERIFY(ribbon && card);
    auto in = [&](QQuickItem *i) { return i->mapRectToItem(chat, QRectF(0, 0, i->width(), i->height())); };
    auto input = [&] { return named(chat, "composerInput"); };
    auto check = [&](int width, const char *step, const char *status) {
        w->resize(width, 860);
        QTRY_COMPARE(w->width(), width);
        const QByteArray at = QByteArray::number(width);
        QTRY_VERIFY2(plan->isVisible() && plan->opacity() > 0.99, at.constData());
        QTest::qWait(250); // (the layout settles)
        const QRectF r = in(ribbon);
        QVERIFY2(qAbs(r.width() - qMin(800.0, columnOf(w) - 40)) < 1, at.constData());
        QVERIFY2(qAbs(r.center().x() - columnOf(w) / 2) < 1, at.constData());
        QVERIFY2(r.bottom() <= in(input()).top(), at.constData());
        QVERIFY2(r.top() >= in(dock).bottom(), at.constData());
        QCOMPARE(textsIn(ribbon).contains(step), true);
        QVERIFY2(textsIn(ribbon).contains(status), qPrintable(textsIn(ribbon)));
    };
    for (int width : {2300, 1440, 1100, 900})
        check(width, "Add rate limiting", "Step 2 of 3 · 1 done");
    QTRY_VERIFY(overviewTabsFit(w)); // (the last tab never clips beside a narrow chat)
    mw.shot(w, "plan-ribbon-900");
    QTest::mouseClick(w, Qt::LeftButton, {}, ribbon->mapToScene(QPointF(ribbon->width() / 2, ribbon->height() / 2)).toPoint());
    QTRY_VERIFY(plan->property("expanded").toBool());
    QTRY_VERIFY(card->opacity() > 0.99);
    QVERIFY(in(card).top() >= in(dock).bottom());
    QVERIFY(in(card).bottom() <= in(ribbon).top());
    mw.shot(w, "plan-stepper-900");
    QTest::mouseClick(w, Qt::LeftButton, {}, ribbon->mapToScene(QPointF(ribbon->width() / 2, ribbon->height() / 2)).toPoint());
    QTRY_VERIFY(!plan->property("expanded").toBool());
    // an agent's chat (no Overview panel; Changes in its dock)
    b.selectThread("h1");
    QCOMPARE(b.threadId(), QString("h1"));
    QSignalSpy ownRead(&b, &Backend::statsChanged);
    QTRY_VERIFY(!ownRead.isEmpty()); // (the chat's own read comes first: its list is empty)
    b.handleEvent(streamEvent(60, "todo_update", "h1", {{"items", QVariantList{QVariantMap{{"content", "Reproduce the redirect loop on the login form"}, {"status", "in_progress"}},
                                                                                 QVariantMap{{"content", "Fix it"}, {"status", "pending"}}}}}));
    QTRY_COMPARE(b.m_todos.size(), 2);
    for (int width : {900, 1440})
        check(width, "Reproduce the redirect loop", "Step 1 of 2");
    // no plan: no ribbon, the composer moves down to the transcript
    b.handleEvent(streamEvent(61, "todo_update", "h1", {{"items", QVariantList{}}}));
    QTRY_VERIFY(!plan->isVisible() && plan->implicitHeight() == 0); // (hidden, its layout no longer sets its height)
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Empty: each section says why it has nothing, with no badge and no link; nothing at work
// reads "All quiet".
void SwitchboardTests::overviewPanelEmpty() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    for (const char *id : {"h1", "h2"})
        b.m_threads.remove(id);
    b.m_inbox = {QVariantMap{{"id", "ib_other"}, {"kind", "question"}, {"project_id", "pj_two"}, {"thread_id", "x"}, {"body", "Elsewhere"}}};
    b.rebuildTree();
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    auto *panel = w->findChild<QQuickItem *>("overviewPanel");
    QTRY_VERIFY(panel && panel->isVisible());
    QTRY_COMPARE(textsIn(named(panel, "overviewCounts")), QString("All quiet"));
    for (auto [sec, words] : std::initializer_list<std::pair<const char *, const char *>>{
             {"overviewNeeds", "Nothing waiting on you."},
             {"overviewAgents", "No agents yet. The coordinator starts them when work can run side by side."},
             {"overviewPulls", "No open pull requests. Agents open a draft when their work is ready."},
             {"overviewArtifacts", "No artifacts yet. Plans, documents and designs the agents write show here, newest first."}}) {
        QQuickItem *s = named(panel, sec);
        QVERIFY(s);
        QVERIFY2(textsIn(s).contains(words), sec);
        QQuickItem *badge = named(s, "glanceBadge"), *link = named(s, "glanceLink");
        if (!link) link = named(s, "overviewAgentsMore"); // (the Agents link's own name)
        QVERIFY2(badge && link, sec);
        QVERIFY2(!badge->isVisible() && !link->isVisible(), sec);
    }
    mw.shot(w, "overview-empty-1440");
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Narrow windows: the panel is 320 wide while the transcript's column stays whole, 264
// below; under 1164 the sidebar yields (drawn hidden, its preference untouched) and comes
// back by itself; while it has yielded, its button shows it over the chat and Esc closes
// it; at 900 the chat keeps 636; under 744 the panel goes. Then the keyboard: focusFirst,
// the arrows, Enter, Esc.
void SwitchboardTests::overviewPanelNarrowAndKeys() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    OverviewSeed s;
    seedOverview(mw, s);
    Backend &b = mw.backend;
    { // a long model name: the header must still fit 636 px with the sidebar's button
        QVariantMap t = b.m_threads["main"].toMap();
        t["model_id"] = "local/qwen3-coder-30b-a3b-instruct";
        b.m_threads["main"] = t;
    }
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    auto *panel = w->findChild<QQuickItem *>("overviewPanel");
    auto *chat = w->findChild<QQuickItem *>("chatPane");
    auto *slot = w->findChild<QQuickItem *>("sidebarSlot");
    auto *peek = w->findChild<QQuickItem *>("sidebarPeek");
    QVERIFY(panel && chat && slot && peek);
    auto pref = []() { return QSettings().value("ui/layout/sidebarOpen", true).toString(); };
    const QString before = pref();
    w->setMinimumWidth(600);
    auto at = [&](int width) { w->resize(width, 860); QTRY_COMPARE(w->width(), width); };

    at(1280);
    QTRY_COMPARE(panel->width(), 264.0);
    QTRY_COMPARE(slot->width(), 264.0);
    mw.shot(w, "overview-1280");
    at(1100);
    QTRY_VERIFY(!slot->isVisible()); // (yielded)
    QVERIFY(panel->isVisible());
    QTRY_VERIFY(columnOf(w) >= 636);
    QCOMPARE(pref(), before);
    mw.shot(w, "overview-1100");
    // shown over the chat while yielded, then Esc
    winDo(w, "win.toggleSidebar()");
    QTRY_VERIFY(peek->isVisible());
    QVERIFY(!slot->isVisible());
    QTRY_COMPARE(peek->childItems().last()->objectName(), QString("sidebar"));
    mw.shot(w, "overview-1100-peek");
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!peek->isVisible());
    QCOMPARE(pref(), before);
    // an agent's chat at 1100: the sidebar shows
    b.selectThread("h1");
    QTRY_COMPARE(slot->width(), 264.0);
    QVERIFY(!panel->isVisible());
    b.selectThread("main");
    QTRY_VERIFY(!slot->isVisible());
    at(1164); // room again: back by itself
    QTRY_COMPARE(slot->width(), 264.0);
    QCOMPARE(panel->width(), 264.0);
    at(900);
    QTRY_VERIFY(!slot->isVisible());
    QTRY_COMPARE(panel->width(), 264.0);
    QTRY_COMPARE(columnOf(w), 636.0);
    { // the header fits: the model's name elides, the project's settings stay in the chat
        auto *gear = w->findChild<QQuickItem *>("chatProjectSettings");
        auto *model = w->findChild<QQuickItem *>("modelChipText");
        QVERIFY(gear && gear->isVisible() && model);
        QTRY_VERIFY(gear->mapRectToItem(chat, QRectF(0, 0, gear->width(), gear->height())).right() <= chat->width());
        QVERIFY(!model->property("truncated").toBool()); // (the slim header leaves the name its room at the floor)
    }
    mw.shot(w, "overview-900");
    at(743);
    QTRY_VERIFY(!panel->isVisible());
    at(744);
    QTRY_VERIFY(panel->isVisible());
    { // the pane is squeezed for real here: the composer's model chip still fits, nothing clips
        auto *model = w->findChild<QQuickItem *>("modelChip");
        QVERIFY(model && model->isVisible());
        QTRY_VERIFY(model->mapRectToItem(chat, QRectF(0, 0, model->width(), model->height())).right() <= columnOf(w));
    }
    at(1440);
    QTRY_COMPARE(panel->width(), 320.0);
    QTRY_VERIFY(!w->findChild<QQuickItem *>("modelChipText")->property("truncated").toBool()); // (room: the whole name)
    QCOMPARE(pref(), before);

    // ---- the keyboard ----
    QTRY_VERIFY(!rowsNamed(panel, "overviewNeedRow").isEmpty());
    winDo(w, "overview.activeFocus ? chat.composer.forceActiveFocus() : overview.focusFirst()");
    QTRY_VERIFY(rowsNamed(panel, "overviewNeedRow").value(0)->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_Down);
    QTRY_VERIFY(rowsNamed(panel, "overviewNeedRow").value(1)->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_Down);
    QTest::keyClick(w, Qt::Key_Down); // (the Agents link)
    QTRY_VERIFY(named(named(panel, "overviewAgents"), "overviewAgentsMore")->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_Down);
    QQuickItem *first = rowsNamed(named(panel, "overviewAgents"), "overviewAgentRow").value(0);
    QTRY_VERIFY(first->hasActiveFocus());
    mw.shot(w, "overview-keyboard-focus");
    QTest::keyClick(w, Qt::Key_End);
    QTRY_VERIFY(rowsNamed(panel, "overviewArtifactRow").last()->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_Home);
    QTRY_VERIFY(named(named(panel, "overviewNeeds"), "glanceLink")->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_Escape); // back to the composer
    QObject *composer = qvariant_cast<QObject *>(chat->property("composer"));
    QTRY_VERIFY(composer->property("activeFocus").toBool());
    winDo(w, "overview.activeFocus ? chat.composer.forceActiveFocus() : overview.focusFirst()");
    QTRY_VERIFY(rowsNamed(panel, "overviewNeedRow").value(0)->hasActiveFocus());
    winDo(w, "overview.activeFocus ? chat.composer.forceActiveFocus() : overview.focusFirst()"); // again: the composer
    QTRY_VERIFY(composer->property("activeFocus").toBool());
    winDo(w, "overview.activeFocus ? chat.composer.forceActiveFocus() : overview.focusFirst()");
    for (int i = 0; i < 4; ++i)
        QTest::keyClick(w, Qt::Key_Down);
    QTRY_VERIFY(first->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_Return); // the row's click
    QTRY_COMPARE(b.threadId(), QString("h3"));
    QTRY_VERIFY(!panel->isVisible());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}
