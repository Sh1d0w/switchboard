#include "switchboard_tests.h"

void SwitchboardTests::tap(QQuickWindow *w, QQuickItem *i) {
    if (!i) { QTest::qFail("tap: no such item", __FILE__, __LINE__); return; }
    QTest::qWait(50);
    const QPoint at = i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint();
    QTest::mouseMove(w, at);
    QTest::mouseClick(w, Qt::LeftButton, {}, at);
}

QQuickItem *SwitchboardTests::workNamed(QQuickItem *root, const QString &title) {
    for (QQuickItem *r : rowsNamed(root, "workRow"))
        if (r->isVisible() && r->property("row").toMap().value("title") == title) return r;
    return nullptr;
}

QQuickItem *SwitchboardTests::workTab(QQuickWindow *w) {
    winDo(w, "win.pickTab('work')");
    return w->findChild<QQuickItem *>("workPage");
}

QString SwitchboardTests::groupsOf(QQuickItem *list) {
    QStringList out;
    for (const char *g : {"needs", "ready", "new", "working", "earlier"})
        out << QString("%1 %2").arg(g).arg(rowsNamed(named(list, QString("workGroup_") + g), "workRow").size());
    return out.join(", ");
}

int SwitchboardTests::dotsOn(QQuickWindow *w) { // (the Work tab's label, of the tab that shows)
    int n = 0;
    for (const char *owner : {"workPage", "chatPane"})
        for (QQuickItem *d : itemsNamed(w->findChild<QQuickItem *>(owner), "segmentDot"))
            n += d->isVisible();
    return n;
}

QString SwitchboardTests::keyRow(QQuickItem *item) {
    for (QQuickItem *p = item; p; p = p->parentItem())
        if (p->property("rowId").isValid()) return p->property("rowId").toString();
    return "nothing";
}

// The Work tab: its list groups the work, and a piece shows beside it. One the user opens is
// marked through what it showed and stays in its place; one that only shows isn't; Mark all
// marks the rest, and a live event brings the list again.
void SwitchboardTests::workTabListsAndOpens() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    work.serve(mw);
    Backend &b = mw.backend;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    QQuickItem *page = workTab(w);
    QTRY_VERIFY(page->isVisible());
    QTRY_COMPARE(groupsOf(page), QString("needs 1, ready 1, new 1, working 1, earlier 0"));
    QQuickItem *list = named(page, "workList");
    QCOMPARE(list->width(), 372.0);
    QVERIFY2(textsIn(workNamed(page, "Fix the coupon field on Safari")).contains("Should coupon codes ignore case?"), qPrintable(textsIn(list)));
    QVERIFY(textsIn(workNamed(page, "Autumn storefront homepage")).contains("3 of 5"));
    QVERIFY(textsIn(workNamed(page, "Speed up the checkout API")).contains("Checkout answers in 240 ms instead of 1.8 s"));

    // ---- the first shows beside the list; showing marks nothing
    QQuickItem *detail = nullptr;
    QTRY_VERIFY((detail = named(page, "workDetail")));
    QCOMPARE(named(detail, "workDetailTitle")->property("text").toString(), QString("Fix the coupon field on Safari"));
    QVERIFY(!named(detail, "workBack")->isVisible());
    QTest::qWait(100);
    QVERIFY(work.marks.isEmpty());
    QCOMPARE(dotsOn(w), 1);
    mw.shot(w, "work-tab");

    // ---- one the user opens: marked, and it keeps its place until another opens
    tap(w, workNamed(page, "Cut the autumn-drop promo"));
    QTRY_COMPARE(work.marks.size(), 1);
    QCOMPARE(work.marks[0]["chat"].toString(), QString("main"));
    QCOMPARE(QJsonDocument(work.marks[0]["cards"].toArray()).toJson(QJsonDocument::Compact), QByteArray(R"([{"id":"h5","through":44}])"));
    QTRY_VERIFY(!workNamed(page, "Cut the autumn-drop promo")->property("row").toMap()["new"].toBool());
    QCOMPARE(groupsOf(page), QString("needs 1, ready 1, new 1, working 1, earlier 0"));
    tap(w, workNamed(page, "Fix the coupon field on Safari"));
    QTRY_COMPARE(groupsOf(page), QString("needs 1, ready 1, new 0, working 1, earlier 0"));
    QTRY_COMPARE(work.marks.size(), 2);
    QTRY_VERIFY(textsIn(detail).contains("New since"));
    QCOMPARE(rowsNamed(detail, "workNews").size(), 2); // (not what was seen before)
    QCOMPARE(rowsNamed(detail, "workCheck").size(), 2);
    QVERIFY(textsIn(detail).contains("Tester passed") && textsIn(detail).contains("not run yet"));
    tap(w, named(list, "workEarlier"));
    QTRY_COMPARE(groupsOf(page), QString("needs 1, ready 1, new 0, working 1, earlier 2"));

    // ---- what comes while it is open stays "new since", and is marked as it is left
    {
        QJsonObject c = work.cards[0].toObject();
        QJsonArray news = c["news"].toArray();
        news.prepend(WorkSeed::news(70, "pull_ready", "storefront #215 is ready for review", work.now));
        c["news"] = news; c["through"] = 70; c["new"] = true; c["new_kind"] = "pull_ready";
        work.cards[0] = c;
        work.counts["new"] = 2;
    }
    auto newOnes = [&] { int n = 0; for (const QVariant &c : b.m_workView.value("cards").toList()) n += c.toMap()["new"].toBool(); return n; };
    QTRY_VERIFY(!b.m_workLoading);
    const int reads = work.reads;
    for (int i = 0; i < 5; ++i)
        b.handleEvent(streamEvent(61 + i, "work", "", {{"project", mw.pid}}));
    QTRY_COMPARE(rowsNamed(detail, "workNews").size(), 3);
    QCOMPARE(work.reads, reads + 1); // (one read for a burst)
    b.handleEvent(streamEvent(70, "work", "", {{"project", "pj_two"}}));
    QTest::qWait(250);
    QCOMPARE(work.reads, reads + 1); // (another project's)
    tap(w, workNamed(page, "Autumn storefront homepage"));
    QTRY_COMPARE(work.marks.size(), 4); // (the one left, and the one opened)
    QTRY_COMPARE(newOnes(), 1); // (the list read again: Mark all takes what it still shows as new)
    QCOMPARE(work.marks[2]["cards"].toArray()[0].toObject()["through"].toInt(), 70);

    // ---- Mark all seen: what is still new, no more
    QObject *menu = w->findChild<QObject *>("workMenu");
    auto keys = [&] { QStringList k; for (const QVariant &i : asVariant(menu->property("items")).toList()) k << i.toMap()["key"].toString(); return k.join(" "); };
    QTRY_COMPARE(keys(), QString("seen memory skills tools archived"));
    QMetaObject::invokeMethod(menu, "picked", Q_ARG(QString, "seen"));
    QTRY_COMPARE(work.marks.size(), 5);
    QCOMPARE(work.marks[4]["cards"].toArray().size(), 1);
    QTRY_COMPARE(keys(), QString("memory skills tools archived"));
    QTRY_COMPARE(dotsOn(w), 0);

    // ---- an agent's chat, and back to the tab
    tap(w, workNamed(page, "Speed up the checkout API"));
    QTRY_COMPARE(named(detail, "workDetailTitle")->property("text").toString(), QString("Speed up the checkout API"));
    tap(w, named(detail, "workOpenChat"));
    QTRY_COMPARE(b.threadId(), QString("h2"));
    QCOMPARE(w->property("view").toString(), QString("chat"));
    b.openMain();
    QCOMPARE(w->property("view").toString(), QString("work"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// A project opens on the tab last picked there, on Work the first time and on Chat while it has
// no work; a chat asked for by itself, a draft link and the timers always open Chat.
void SwitchboardTests::projectOpensOnItsTab() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    work.serve(mw);
    mw.custom = [before = mw.custom](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path != "/projects/pj_two/work") return before(r, status, body);
        body = R"({"chat":"w_main","counts":{"needs":0,"ready":0,"new":0,"working":0},"cards":[]})";
        return true;
    };
    Backend &b = mw.backend;
    b.m_threads.insert("w_main", QVariantMap{{"id", "w_main"}, {"project_id", "pj_two"}, {"parent_id", ""}, {"kind", "orchestrator"}, {"title", "Website chat"}, {"status", "idle"}, {"created", 1}});
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    auto view = [&] { return w->property("view").toString(); };
    auto pick = [&](const char *owner, int at) {
        QQuickItem *tabs = named(w->findChild<QQuickItem *>(owner), "projectTabs");
        // (their cells are made again when the work comes, and lie on each other until the next frame)
        auto laidOut = [&] {
            const auto rows = tabs->childItems();
            return std::any_of(rows.begin(), rows.end(), [](QQuickItem *row) { return row->childItems().size() > 1 && row->childItems()[1]->x() > 0; });
        };
        QTRY_VERIFY(laidOut());
        QTest::mouseClick(w, Qt::LeftButton, {}, tabs->mapToScene(QPointF(tabs->width() * (at ? 0.75 : 0.25), tabs->height() / 2)).toPoint());
    };

    // ---- the project the app opened by itself, its page not shown yet: from the Dashboard to its own tab
    for (const char *kept : {"chat", "work", ""}) {
        b.setPref("project/" + mw.pid + "/tab", kept);
        winDo(w, "win.view = 'dashboard'");
        const QScopedValueRollback opening(b.m_autoSelecting, true);
        winDo(w, "win.shownProject = ''");
        emit b.projectChanged();
        QCOMPARE(view(), QString("dashboard"));
        QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
        QCOMPARE(view(), QString(*kept ? kept : "work"));
    }

    // ---- one with no work: Chat, though it was looked for
    b.selectProject("pj_two");
    QTRY_VERIFY(b.workLoaded());
    QTRY_COMPARE(view(), QString("chat"));
    // ---- picked, the tab stays though nothing is there
    pick("chatPane", 0);
    QCOMPARE(view(), QString("work"));
    b.loadWork();
    QTest::qWait(100);
    QCOMPARE(view(), QString("work"));
    QTRY_VERIFY(textsIn(named(w->findChild<QQuickItem *>("workPage"), "workList")).contains("No work yet"));

    // ---- one with work: Work the first time; then as it was picked
    b.selectProject(mw.pid);
    QCOMPARE(view(), QString("work"));
    QTRY_VERIFY(b.workLoaded());
    QCOMPARE(view(), QString("work"));
    pick("workPage", 1);
    QCOMPARE(view(), QString("chat"));
    b.selectProject("pj_two");
    b.selectProject(mw.pid);
    QCOMPARE(view(), QString("chat"));
    QTRY_VERIFY(named(w->findChild<QQuickItem *>("chatPane"), "projectTabs")->isVisible());
    // the list beside the chat is this project's, from the other one's page and from the Dashboard
    auto *side = w->findChild<QQuickItem *>("slimWork");
    QTRY_VERIFY(side->isVisible() && workNamed(side, "Speed up the checkout API"));
    for (const bool dashboard : {false, true}) {
        winDo(w, "win.openProject('pj_two')");
        QCOMPARE(view(), QString("work"));
        QTRY_COMPARE(b.m_workView.value("chat").toString(), QString("w_main"));
        if (dashboard) QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
        winDo(w, qPrintable("win.openProject('" + mw.pid + "')"));
        QCOMPARE(view(), QString("chat"));
        QTRY_VERIFY(workNamed(side, "Speed up the checkout API"));
        QCOMPARE(b.m_workChat, QString("main"));
    }
    pick("chatPane", 0);
    QCOMPARE(view(), QString("work"));
    // ---- a piece left open is open on the way back
    auto *page = w->findChild<QQuickItem *>("workPage");
    tap(w, workNamed(page, "Speed up the checkout API"));
    QTRY_COMPARE(b.m_workView.value("cards").toList().value(1).toMap().value("seen").toInt(), 56);
    for (const char *there : {"win.view = 'operator'", "win.pickTab('chat')"}) {
        winDo(w, there);
        QCOMPARE(page->property("openId").toString(), QString());
        winDo(w, "win.pickTab('work')");
        QCOMPARE(named(page, "workDetailTitle")->property("text").toString(), QString("Speed up the checkout API"));
        QVERIFY(page->property("picked").toBool());
    }
    // ---- news of it that came meanwhile was seen, though another project is picked
    QTRY_COMPARE(work.marks.size(), 1);
    QJsonObject api = work.cards[1].toObject();
    api["through"] = 70;
    work.cards[1] = api;
    const int reads = work.reads;
    b.loadWork();
    QTRY_VERIFY(work.reads > reads && !b.m_workLoading);
    b.selectProject("pj_two");
    QTRY_COMPARE(work.marks.size(), 2);
    QCOMPARE(work.marks[1]["chat"].toString(), QString("main"));
    QCOMPARE(work.marks[1]["cards"].toArray()[0].toObject()["through"].toInt(), 70);
    b.selectProject(mw.pid);
    QCOMPARE(view(), QString("work"));
    // ---- the Dashboard and back
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QCOMPARE(view(), QString("dashboard"));
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QCOMPARE(view(), QString("work"));
    QTest::keyClick(w, Qt::Key_Escape); // (a tab, not a page over the chat)
    QCOMPARE(view(), QString("work"));

    // ---- an agent's chat has no tabs; its project's name leads back to the tab
    b.selectThread("h1");
    QCOMPARE(view(), QString("chat"));
    QTRY_VERIFY(!named(w->findChild<QQuickItem *>("chatPane"), "projectTabs")->isVisible());
    b.openMain();
    QCOMPARE(view(), QString("work"));
    // ---- a chat by itself, a draft link, the timers
    b.selectThread("main");
    QCOMPARE(view(), QString("chat"));
    winDo(w, "win.pickTab('work')");
    emit b.draftRequested("main", "Ship it on Friday");
    QCOMPARE(view(), QString("chat"));
    QTRY_COMPARE(w->findChild<QQuickItem *>("chatPane")->property("composer").value<QObject *>()->property("text").toString(), QString("Ship it on Friday"));
    winDo(w, "win.pickTab('work')");
    winDo(w, "win.runAction('timers')");
    QCOMPARE(view(), QString("chat"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Beside the chat: the same work, what waits answered in place (once: a double click's second
// one opens nothing), and what runs in a line. A row opens in the Work tab.
void SwitchboardTests::workBesideTheChat() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    work.serve(mw);
    Backend &b = mw.backend;
    mw.custom = [&, before = mw.custom](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method != "GET" || r.path != "/inbox") return before(r, status, body);
        QVariantList open = b.m_inbox;
        open.removeIf([&](const QVariant &i) { return !work.answers.isEmpty() && i.toMap().value("id") == "ib_case"; });
        body = QJsonDocument(QJsonArray::fromVariantList(open)).toJson();
        return true;
    };
    b.m_inbox = {QVariantMap{{"id", "ib_case"}, {"kind", "question"}, {"project_id", mw.pid}, {"thread_id", "h1"}, {"body", "Should coupon codes ignore case?"}, {"created", work.now},
                             {"ask", work.cards[0].toObject()["asks"].toArray()[0].toObject()["ask"].toObject().toVariantMap()}},
                 QVariantMap{{"id", "ib_own"}, {"kind", "question"}, {"project_id", mw.pid}, {"thread_id", "main"}, {"body", "Which week do we launch?"}, {"created", work.now - 1}},
                 QVariantMap{{"id", "ib_other"}, {"kind", "question"}, {"project_id", "pj_two"}, {"thread_id", "x"}, {"body", "Elsewhere"}}};
    b.m_pendingSpawns = {QVariantMap{{"id", "ps_1"}, {"project_id", mw.pid}, {"thread_id", "main"}, {"role", "reviewer"}, {"task", "Read the diff\nthen say"}, {"created", work.now}}};
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    auto *side = w->findChild<QQuickItem *>("slimWork"), *chat = w->findChild<QQuickItem *>("chatPane");
    QVERIFY(side && chat);
    QTRY_VERIFY(side->isVisible());
    b.loadWork();
    QTRY_COMPARE(side->width(), 316.0);
    QVERIFY(!w->findChild<QQuickItem *>("overviewPanel")->isVisible());
    QTRY_COMPARE(groupsOf(side), QString("needs 0, ready 1, new 1, working 2, earlier 0"));
    QTRY_COMPARE(rowsNamed(side, "workAsk").size(), 2);
    const QString waits = textsIn(named(side, "workGroup_needs"));
    QVERIFY2(waits.contains("Should coupon codes ignore case?") && waits.contains("Which week do we launch?") && waits.contains("Coordinator") && !waits.contains("Elsewhere"), qPrintable(waits));
    QVERIFY(textsIn(workNamed(side, "reviewer")).contains("Read the diff"));
    // the header goes over both: its menu stays at the window's end, the tabs in its middle
    auto across = [&](const char *name) { QQuickItem *i = named(chat, name); return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); };
    QCOMPARE(across("chatOverflow").right(), 1440.0 - 16);
    QVERIFY(qAbs(across("projectTabs").center().x() - (264 + 1440) / 2.0) <= 1);
    QVERIFY(side->mapToScene(QPointF(0, 0)).y() >= across("chatOverflow").bottom());
    QCOMPARE(dotsOn(w), 1);
    mw.shot(w, "work-beside-chat");

    // ---- the question, in place
    QQuickItem *ask = rowsNamed(side, "workAsk").value(0);
    const QPoint at = [&] { QQuickItem *p = rowsNamed(ask, "workPick").value(0); return p->mapToScene(QPointF(p->width() / 2, p->height() / 2)).toPoint(); }();
    QTest::mouseClick(w, Qt::LeftButton, {}, at);
    QTRY_COMPARE(work.answers, QStringList{"Ignore case"});
    b.handleEvent(streamEvent(60, "inbox_resolved", "h1", {{"id", "ib_case"}}));
    QTRY_COMPARE(rowsNamed(side, "workAsk").size(), 1);
    QTest::mouseClick(w, Qt::LeftButton, {}, at);
    QTest::qWait(100);
    QCOMPARE(work.answers.size(), 1);
    QCOMPARE(w->property("view").toString(), QString("chat"));
    QVERIFY(work.marks.isEmpty()); // (nor does an answer mark)
    QTRY_VERIFY(!named(side, "workSettle")->isVisible());

    // ---- what runs beside the agents
    QQuickItem *line = named(side, "workResources");
    QVERIFY(!line->isVisible());
    b.m_machines = {QVariantMap{{"id", "m1"}, {"name", "This machine"}, {"local", true}, {"capability", QVariantMap{{"state", "ready"}}}}};
    emit b.machinesChanged();
    b.m_resources = {{"r1", QVariantMap{{"id", "r1"}, {"project_id", mw.pid}, {"thread_id", "h1"}, {"kind", "docker"}, {"state", "running"}}},
                     {"r2", QVariantMap{{"id", "r2"}, {"project_id", mw.pid}, {"thread_id", "h2"}, {"kind", "docker"}, {"state", "running"}}}};
    emit b.resourcesChanged();
    QTRY_VERIFY(line->isVisible());
    QCOMPARE(line->property("line").toString(), QString("Docker runs in 2 chats"));

    // ---- a menu over it keeps its taps
    QQuickItem *menu = named(chat, "chatOverflow");
    tap(w, menu);
    QTRY_VERIFY(w->findChild<QObject *>("overflowMenu")->property("opened").toBool());
    QVERIFY(!side->isEnabled());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(side->isEnabled());

    // ---- a row opens in the Work tab, marked as opened there
    tap(w, workNamed(side, "Speed up the checkout API"));
    QCOMPARE(w->property("view").toString(), QString("work"));
    QQuickItem *page = w->findChild<QQuickItem *>("workPage");
    QTRY_VERIFY(named(page, "workDetail"));
    QCOMPARE(named(page, "workDetailTitle")->property("text").toString(), QString("Speed up the checkout API"));
    QTRY_COMPARE(work.marks.size(), 1);
    // the coordinator's own question is in the list there too, and opens in Needs you
    tap(w, workNamed(page, "Which week do we launch?"));
    QTRY_VERIFY(w->findChild<QQuickItem *>("needsYou")->isVisible());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_COMPARE(w->property("view").toString(), QString("work"));

    // ---- who asks, under a question beside the chat, opens that agent's row
    winDo(w, "win.pickTab('chat')");
    b.m_inbox << QVariantMap{{"id", "ib_again"}, {"kind", "question"}, {"project_id", mw.pid}, {"thread_id", "h1"}, {"body", "And upper case?"}, {"created", work.now}};
    emit b.inboxChanged();
    auto who = [&]() -> QQuickItem * {
        for (QQuickItem *a : rowsNamed(side, "workAsk"))
            if (textsIn(a).contains("And upper case?")) return named(a, "workAskNote");
        return nullptr;
    };
    QTRY_VERIFY(who() && who()->isVisible());
    tap(w, who());
    QTRY_COMPARE(w->property("view").toString(), QString("work"));
    QTRY_COMPARE(named(page, "workDetailTitle")->property("text").toString(), QString("Fix the coupon field on Safari")); // (h1's)
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// In a narrow window the list and what is open take turns, and nothing is cut off.
void SwitchboardTests::workNarrowTakesTurns() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    work.serve(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->setMinimumWidth(600);
    w->resize(1000, 800);
    QQuickItem *page = workTab(w);
    QQuickItem *list = named(page, "workList");
    QTRY_VERIFY(workNamed(page, "Speed up the checkout API"));
    QVERIFY(list->isVisible() && !named(page, "workDetail"));
    QCOMPARE(list->width(), page->width());
    tap(w, workNamed(page, "Speed up the checkout API"));
    QTRY_VERIFY(named(page, "workDetail"));
    QVERIFY(!list->isVisible());
    tap(w, named(page, "workBack"));
    QTRY_VERIFY(list->isVisible() && !named(page, "workDetail"));
    tap(w, workNamed(page, "Fix the coupon field on Safari"));
    QTRY_VERIFY(named(page, "workDetail"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(list->isVisible());
    QCOMPARE(w->property("view").toString(), QString("work"));
    // wide again: beside each other
    w->resize(1440, 900);
    QTRY_VERIFY(named(page, "workDetail") && list->isVisible());
    for (const int width : {1000, 700}) {
        w->resize(width, 800);
        QTRY_COMPARE(w->width(), width);
        for (const char *tab : {"work", "chat"}) {
            winDo(w, qPrintable(QString("win.pickTab('%1')").arg(tab)));
            QQuickItem *owner = w->findChild<QQuickItem *>(QByteArray(tab) == "work" ? "workPage" : "chatPane");
            QTRY_VERIFY(owner->isVisible());
            QQuickItem *tabs = named(owner, "projectTabs"), *menu = named(owner, QByteArray(tab) == "work" ? "workMenu" : "chatOverflow");
            auto box = [](QQuickItem *i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); };
            QTRY_VERIFY2(box(menu).right() <= width && box(tabs).right() < box(menu).left(), qPrintable(QString("%1 at %2").arg(tab).arg(width)));
            if (QQuickItem *dock = named(owner, "chatDock"); dock && dock->isVisible())
                QTRY_VERIFY(box(tabs).right() <= box(dock).left());
        }
    }
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// By keyboard: Up and Down go from row to row, Tab reaches every control of the page, Enter
// opens a piece and Esc goes back to its row; a row that goes or moves leaves the keyboard in
// its place, and a picture over the page keeps it.
void SwitchboardTests::workByKeyboard() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    QJsonObject api = work.cards[1].toObject();
    api["artifacts"] = QJsonArray{QJsonObject{{"id", "ar_0000000001"}, {"title", "Load test: checkout"}, {"kind", "plan"}, {"version", 1}, {"updated", work.now}}};
    api["proof"] = QJsonArray{QJsonObject{{"sha", QString(64, 'a')}, {"mime", "image/png"}, {"name", "load.png"}}, QJsonObject{{"sha", QString(64, 'b')}, {"mime", "application/pdf"}, {"name", "before.pdf"}}};
    api["proof_total"] = 4;
    api["report"] = "Checkout answers in 240 ms.";
    api["report_cut"] = true;
    work.cards[1] = api;
    work.serve(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1000, 800);
    QQuickItem *page = workTab(w);
    QQuickItem *list = named(page, "workList");
    QTRY_VERIFY(workNamed(page, "Speed up the checkout API"));
    QTRY_VERIFY(list->hasActiveFocus());
    auto on = [&] {
        QQuickItem *f = w->activeFocusItem();
        return f && f->property("beside").toBool() && f->parentItem() ? keyRow(f) : QString("nothing");
    };
    auto walk = [&](Qt::Key key, int n) {
        QStringList out;
        for (int i = 0; i < n; ++i) {
            QTest::keyClick(w, key);
            out << on();
        }
        return out.join(" ");
    };
    QVERIFY(still(w, page)); // (the keys go by where the rows are)
    QCOMPARE(walk(Qt::Key_Down, 6), QString("h1 h2 h5 h4 earlier earlier"));
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_COMPARE(walk(Qt::Key_Down, 1), QString("h7"));
    QCOMPARE(walk(Qt::Key_Up, 4), QString("earlier h4 h5 h2"));

    // ---- one opened: Tab goes through what it has
    QTest::keyClick(w, Qt::Key_Return);
    QQuickItem *detail = nullptr;
    QTRY_VERIFY((detail = named(page, "workDetail")));
    QVERIFY(still(w, page));
    QSet<QString> reached;
    for (int i = 0; i < 60; ++i) {
        QTest::keyClick(w, Qt::Key_Tab);
        for (QQuickItem *p = w->activeFocusItem(); p && p != page; p = p->parentItem())
            if (!p->objectName().isEmpty()) { reached << p->objectName(); break; }
    }
    for (const char *name : {"projectTabs", "workBack", "workOpenChat", "workPic", "workDetailPull", "workDetailReview", "workDetailArtifact"})
        QVERIFY2(reached.contains(name), qPrintable(QString("%1 not in: %2").arg(name, QStringList(reached.values()).join(" "))));
    auto ringShows = [w] { return QQmlExpression(qmlContext(w), w, "Ui.keyFocus").evaluate().toBool(); };
    QVERIFY(ringShows());
    tap(w, named(page, "workDetailOutcome"));
    QVERIFY(!ringShows()); // (a click hides the ring)
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!named(page, "workDetail"));
    QTRY_COMPARE(on(), QString("h2"));

    // ---- a new result read moves to Earlier: the keyboard is on what took its place
    winDo(w, "workPage.forceActiveFocus()");
    list->setProperty("showEarlier", false);
    QCOMPARE(walk(Qt::Key_Down, 1), QString("h5"));
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_VERIFY(named(page, "workDetail"));
    QTRY_VERIFY(!work.cards[2].toObject()["new"].toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_COMPARE(on(), QString("h4"));
    // ---- one that goes from the list
    QCOMPARE(walk(Qt::Key_Up, 2), QString("h2 h1"));
    work.cards.removeAt(0);
    mw.backend.loadWork();
    QTRY_COMPARE(on(), QString("h2"));
    // ---- one that moves to another group is followed
    QJsonObject moving = work.cards[0].toObject();
    moving["group"] = "working";
    work.cards[0] = moving;
    mw.backend.loadWork();
    QTRY_COMPARE(groupsOf(page), QString("needs 0, ready 0, new 0, working 2, earlier 0"));
    QTRY_COMPARE(on(), QString("h2"));

    // ---- a picture over the page keeps the keyboard while the page changes behind it
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_VERIFY((detail = named(page, "workDetail")));
    auto onA = [&] { QQuickItem *f = w->activeFocusItem(); return f && f->parentItem() ? f->parentItem()->objectName() : QString(); };
    for (int i = 0; i < 60 && onA() != "workPic"; ++i)
        QTest::keyClick(w, Qt::Key_Tab);
    QCOMPARE(onA(), QString("workPic"));
    QTest::keyClick(w, Qt::Key_Return);
    auto *viewer = w->findChild<QObject *>("workViewer");
    QTRY_VERIFY(viewer->property("opened").toBool());
    QQuickItem *inViewer = w->activeFocusItem();
    QVERIFY(!page->isAncestorOf(inViewer));
    moving["group"] = "ready";
    work.cards[0] = moving;
    mw.backend.loadWork();
    QTRY_COMPARE(mw.backend.work().value("cards").toList()[0].toMap()["group"].toString(), QString("ready"));
    QTest::qWait(50);
    QCOMPARE(w->activeFocusItem(), inViewer);
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QVERIFY(named(page, "workDetail"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Review and merge opens the request in the app's preview and merges nothing; without a
// preview, or on a device that isn't an Owner's, its page opens in the browser.
void SwitchboardTests::workReviewOpensTheRequest() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    work.serve(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    auto *pulls = w->findChild<QObject *>("pullsDialog");
    QVERIFY(pulls);
    QQuickItem *page = workTab(w);
    QTRY_VERIFY(workNamed(page, "Speed up the checkout API"));
    tap(w, workNamed(page, "Speed up the checkout API"));
    auto review = [&] { return rowsNamed(page, "workDetailReview").value(0); };
    QTRY_VERIFY(review() && rowsNamed(page, "workDetailReview").size() == 2);
    m_opened.clear();
    tap(w, review());
    QTRY_COMPARE(m_opened, QList<QUrl>{QUrl("https://example.invalid/storefront/pull/214")});
    QVERIFY(!pulls->property("visible").toBool());

    mw.backend.m_server.insert("pull_preview", true);
    m_opened.clear();
    mw.host.log.clear();
    tap(w, review());
    QTRY_VERIFY(pulls->property("opened").toBool());
    auto asked = [&] {
        for (const auto &r : mw.host.log)
            if (r.path == "/projects/" + mw.pid + "/pulls/storefront/214/preview") return true;
        return false;
    };
    QTRY_VERIFY(asked());
    QVERIFY(m_opened.isEmpty());
    for (const auto &r : mw.host.log)
        QVERIFY2(!r.path.endsWith("/merge"), qPrintable(r.path));

    // ---- Esc goes back to the requests, then to the work
    auto *pullsPanel = w->findChild<QQuickItem *>("pullsPanel");
    QTRY_VERIFY(pullsPanel->property("detailed").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!pullsPanel->property("detailed").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!pulls->property("visible").toBool());
    QCOMPARE(w->property("view").toString(), QString("work"));

    // ---- the project's views open over the tab
    auto *artifacts = w->findChild<QObject *>("artifactViewer");
    winDo(w, "win.runAction('artifacts')");
    QTRY_VERIFY(artifacts->property("opened").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!artifacts->property("visible").toBool());
    QCOMPARE(w->property("view").toString(), QString("work"));

    // an approval, in Needs you
    QJsonObject c = work.cards[0].toObject();
    c["asks"] = QJsonArray{QJsonObject{{"id", "ib_push"}, {"kind", "approval"}, {"body", "Open a pull request"}, {"created", work.now}}};
    work.cards[0] = c;
    mw.backend.loadWork();
    tap(w, workNamed(page, "Fix the coupon field on Safari"));
    QTRY_VERIFY(!rowsNamed(page, "workDetailAsk").isEmpty() && textsIn(rowsNamed(page, "workDetailAsk").value(0)).contains("Review"));
    QTRY_VERIFY(!mw.backend.m_workLoading);
    auto *inbox = w->findChild<QQuickItem *>("needsYou");
    QMetaObject::invokeMethod(named(page, "workDetail"), "openInboxAt", Q_ARG(QString, "ib_push"));
    QTRY_VERIFY(inbox->isVisible());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!inbox->isVisible() && page->isVisible());

    // ---- changes are read again soon while the tab shows, later beside the chat, and not
    // while neither does
    auto moved = [&] { mw.backend.handleEvent(streamEvent(90, "work", "", {{"project", mw.pid}})); };
    QCOMPARE(mw.backend.property("workReadAfter").toInt(), 150);
    winDo(w, "win.pickTab('chat')");
    QTRY_VERIFY(w->findChild<QQuickItem *>("slimWork")->isVisible());
    QCOMPARE(mw.backend.property("workReadAfter").toInt(), 1500);
    QTRY_VERIFY(!mw.backend.m_workLoading);
    int reads = work.reads;
    moved();
    QTest::qWait(500);
    QCOMPARE(work.reads, reads);
    QTRY_COMPARE(work.reads, reads + 1);
    w->setProperty("view", "dashboard");
    QTRY_COMPARE(mw.backend.property("workReadAfter").toInt(), -1);
    QTRY_VERIFY(!mw.backend.m_workLoading);
    reads = work.reads;
    moved();
    QVERIFY(!mw.backend.m_workTimer.isActive());
    w->setProperty("view", "chat");
    QTRY_COMPARE(work.reads, reads + 1); // (shown again)

    // another project's request, from the Dashboard: its page opens under the preview, and its
    // row comes when that project's requests do
    mw.custom = [before = mw.custom](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path != "/projects/pj_two/pulls") return before(r, status, body);
        body = R"([{"thread_id":"w_main","repo":"website","project_id":"pj_two","kind":"pull_request","number":7,"title":"New landing page","state":"open"}])";
        return true;
    };
    mw.backend.m_threads.insert("w_main", QVariantMap{{"id", "w_main"}, {"project_id", "pj_two"}, {"parent_id", ""}, {"kind", "orchestrator"},
                                                      {"title", "Website chat"}, {"status", "idle"}, {"created", 1}});
    w->setProperty("view", "dashboard");
    QTest::qWait(100);
    QMetaObject::invokeMethod(w, "openPull", Q_ARG(QVariant, (QVariantMap{{"project_id", "pj_two"}, {"repo", "website"}, {"number", 7}})));
    QTRY_VERIFY(pulls->property("opened").toBool() && pullsPanel->property("detailed").toBool());
    QCOMPARE(mw.backend.projectId(), QString("pj_two"));
    QVERIFY(w->property("onProject").toBool());
    QTRY_COMPARE(w->findChild<QQuickItem *>("pullDetail")->property("row").toMap().value("title").toString(), QString("New landing page"));
    for (const auto &r : mw.host.log) // (the chat left isn't asked for in the project it isn't of)
        QVERIFY2(!(r.path.startsWith("/projects/pj_two/work") && r.query.contains("chat=main")), qPrintable(r.path));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!pullsPanel->property("detailed").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!pulls->property("visible").toBool());

    // the open project's, from the Dashboard: over it, with the project's list behind, and back
    w->setProperty("view", "dashboard");
    QTest::qWait(100);
    QMetaObject::invokeMethod(w, "openPull", Q_ARG(QVariant, (QVariantMap{{"project_id", "pj_two"}, {"repo", "website"}, {"number", 7}})));
    QTRY_VERIFY(pulls->property("opened").toBool() && pullsPanel->property("detailed").toBool());
    QCOMPARE(w->property("view").toString(), QString("dashboard"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!pullsPanel->property("detailed").toBool());
    QCOMPARE(pullsPanel->property("scope").toString(), QString("project"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!pulls->property("visible").toBool());
    QCOMPARE(w->property("view").toString(), QString("dashboard"));
    QTRY_COMPARE(pullsPanel->property("scope").toString(), QString("chat")); // (as it was, for the chat's own view)
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// A piece of work opened from the Dashboard is over it: the open project and its page stay as they
// were, and Back finds the Dashboard as it was left. One the project has no card for opens its
// chat, the coordinator's own question the project's chat.
void SwitchboardTests::workOpensFromTheDashboard() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    work.serve(mw);
    Backend &b = mw.backend;
    b.m_server.insert("work_all", true);
    b.m_server.insert("pull_preview", true);
    b.m_threads.insert("w_main", QVariantMap{{"id", "w_main"}, {"project_id", "pj_two"}, {"parent_id", ""}, {"kind", "orchestrator"}, {"title", "Website chat"}, {"status", "idle"}, {"created", 1}});
    b.m_threads.insert("h9", QVariantMap{{"id", "h9"}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"title", "No card"}, {"status", "idle"}});
    bool broken = false;
    mw.custom = [&, before = mw.custom](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/projects/" + mw.pid + "/work" && broken) {
            status = 500;
            body = R"({"error":"disk full"})";
            return true;
        }
        if (r.path != "/work") return before(r, status, body);
        auto row = [&](const char *kind, const char *id, const char *title) {
            return QJsonObject{{"kind", kind}, {"id", id}, {"group", "new"}, {"title", title}, {"updated", work.now}, {"new", true}, {"asks", QJsonArray{}}, {"pulls", QJsonArray{}}};
        };
        const QJsonArray mine{row("agent", "h5", "Cut the autumn-drop promo"), row("agent", "h1", "One to answer"), row("agent", "h9", "No card"), row("coordinator", "main", "The coordinator asks")};
        body = QJsonDocument(QJsonObject{{"projects", QJsonArray{QJsonObject{{"project_id", "pj_two"}, {"chat", "w_main"}, {"rows", QJsonArray{row("chat", "w1", "One"), row("chat", "w2", "Two"), row("chat", "w3", "Three"), row("chat", "w4", "Four"), row("chat", "w5", "Five"), row("chat", "w6", "Six")}}},
                                                                 QJsonObject{{"project_id", mw.pid}, {"chat", "main"}, {"rows", mine}}}}}).toJson();
        return true;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 420);
    b.selectProject("pj_two");
    auto view = [&] { return w->property("view").toString(); };
    const QString tab = view();
    winDo(w, "win.view = 'dashboard'");
    auto *page = w->findChild<QQuickItem *>("dashboardPage");
    auto *piece = named(page, "dashPiece");
    auto *scroll = named(page, "dashScroll");
    auto row = [&](const char *id) -> QQuickItem * {
        for (QQuickItem *r : itemsNamed(page, "dashWork"))
            if (r->property("rowId").toString() == id) return named(r, "dashRow");
        return nullptr;
    };
    QTRY_VERIFY(row("h5"));
    QTRY_VERIFY2(scroll->property("contentHeight").toReal() > scroll->height() + 40, qPrintable(QString("%1 in %2").arg(scroll->property("contentHeight").toReal()).arg(scroll->height())));
    QVERIFY(still(w, page));
    const qreal at = scroll->property("contentHeight").toReal() - scroll->height();
    scroll->setProperty("contentY", at);
    QSignalSpy views(w, SIGNAL(viewChanged()));
    QStringList switched; // (projectChanged also tells of its data refreshing)
    connect(&b, &Backend::projectChanged, w, [&] { if (b.projectId() != "pj_two") switched << b.projectId(); });

    // ---- its own page, with no project's in between; marked as it opens
    tap(w, row("h5"));
    QVERIFY(piece->isVisible());
    QTRY_VERIFY(named(piece, "workDetailTitle"));
    QCOMPARE(named(piece, "workDetailTitle")->property("text").toString(), QString("Cut the autumn-drop promo"));
    QTRY_COMPARE(work.marks.size(), 1);
    QCOMPARE(work.marks[0]["chat"].toString(), QString("main"));
    QVERIFY(!scroll->isVisible());
    mw.shot(w, "dashboard-piece");
    // ---- a change to it is read; another project's isn't
    QTRY_VERIFY(!piece->property("reading").toBool() && !named(piece, "workDetail")->property("card").toMap()["new"].toBool());
    auto readsSoon = [&] { // (its timer starts with the event)
        for (QObject *t : piece->findChildren<QObject *>(Qt::FindDirectChildrenOnly))
            if (t->inherits("QQmlTimer") && t->property("running").toBool()) return true;
        return false;
    };
    QVERIFY(!readsSoon());
    b.handleEvent(streamEvent(90, "work", "", {{"project", "pj_two"}}));
    QVERIFY(!readsSoon());
    QJsonObject promo = work.cards[2].toObject();
    promo["outcome"] = "Ten seconds, silent"; promo["through"] = 91;
    promo["proof"] = QJsonArray{QJsonObject{{"sha", QString(64, 'a')}, {"mime", "image/png"}, {"name", "promo.png"}}};
    work.cards[2] = promo;
    b.handleEvent(streamEvent(91, "work", "", {{"project", mw.pid}}));
    QVERIFY(readsSoon());
    QTRY_COMPARE(named(piece, "workDetailOutcome")->property("text").toString(), QString("Ten seconds, silent"));
    // ---- Tab goes through what it has, with the ring, and never to the Dashboard under it
    QSet<QString> reached;
    for (int i = 0; i < 60; ++i) {
        QTest::keyClick(w, Qt::Key_Tab);
        QVERIFY(w->activeFocusItem()->isVisible());
        for (QQuickItem *p = w->activeFocusItem(); p && p != page; p = p->parentItem())
            if (!p->objectName().isEmpty()) { reached << p->objectName(); break; }
    }
    for (const char *name : {"workBack", "workOpenChat", "workPic"})
        QVERIFY2(reached.contains(name), qPrintable(QString("%1 not in: %2").arg(name, QStringList(reached.values()).join(" "))));
    auto ringShows = [w] { return QQmlExpression(qmlContext(w), w, "Ui.keyFocus").evaluate().toBool(); };
    for (const char *on : {"workDetailTitle", "workDetailOutcome"}) {
        piece->forceActiveFocus();
        QTest::keyClick(w, Qt::Key_Tab);
        QVERIFY(ringShows());
        tap(w, named(piece, on));
        QVERIFY2(!ringShows(), on); // (a click hides the ring)
    }
    // ---- its picture shows over it, and closes back to it
    auto *viewer = w->findChild<QObject *>("workViewer");
    QMetaObject::invokeMethod(named(piece, "workDetail"), "openMedia", Q_ARG(int, 0));
    QTRY_VERIFY(viewer->property("opened").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QVERIFY(piece->isVisible());
    // ---- Back: the button, Esc, and the Dashboard's own key; what came meanwhile was seen
    tap(w, named(piece, "workBack"));
    QVERIFY(!piece->isVisible());
    QTRY_COMPARE(work.marks.size(), 2);
    QCOMPARE(work.marks[1]["cards"].toArray()[0].toObject()["through"].toInt(), 91);
    QCOMPARE(scroll->property("contentY").toReal(), at);
    for (const bool esc : {true, false}) {
        tap(w, row("h5"));
        QVERIFY(piece->isVisible());
        QTest::keyClick(w, esc ? Qt::Key_Escape : Qt::Key_D, esc ? Qt::NoModifier : Qt::ControlModifier);
        QVERIFY(!piece->isVisible() && scroll->isVisible());
        QCOMPARE(scroll->property("contentY").toReal(), at);
    }
    // ---- an approval of it opens in Needs you, and Esc goes back to it
    tap(w, row("h5"));
    QTRY_VERIFY(named(piece, "workDetail"));
    QMetaObject::invokeMethod(named(piece, "workDetail"), "openInboxAt", Q_ARG(QString, "ib_push"));
    QCOMPARE(page->property("mode").toString(), QString("needs"));
    QVERIFY(!piece->isVisible());
    QTest::keyClick(w, Qt::Key_Escape);
    QVERIFY(piece->isVisible());
    QVERIFY(piece->isAncestorOf(w->activeFocusItem())); // (the keyboard is back in it)
    QTest::keyClick(w, Qt::Key_Tab);
    QVERIFY(ringShows());
    QTest::keyClick(w, Qt::Key_Escape);
    QVERIFY(!piece->isVisible());
    // ---- another opened while the first is still being read: the late answer isn't taken for it
    QTRY_VERIFY(!piece->property("reading").toBool());
    QCOMPARE(work.marks.size(), 2); // (each change marked once)
    const QVariantMap project{{"project_id", mw.pid}, {"chat", "main"}};
    auto open = [&](const char *id) { QMetaObject::invokeMethod(page, "openPiece", Q_ARG(QVariant, project), Q_ARG(QVariant, QString(id))); };
    open("h5"); // (no event between the three, so its answer is still to come)
    QMetaObject::invokeMethod(page, "closePiece");
    open("h1");
    QVERIFY(piece->property("reading").toBool() && !named(piece, "workDetail"));
    QTRY_VERIFY(named(piece, "workDetail"));
    QCOMPARE(named(piece, "workDetail")->property("cardId").toString(), QString("h1"));
    QTest::keyClick(w, Qt::Key_Escape);
    // ---- one that can't be read says so, and tries again
    broken = true;
    tap(w, row("h5"));
    auto *failed = named(piece, "dashPieceError");
    QTRY_VERIFY(failed->isVisible());
    QVERIFY(textsIn(failed).contains("disk full"));
    broken = false;
    QMetaObject::invokeMethod(failed, "action");
    QTRY_VERIFY(named(piece, "workDetail"));
    QTest::keyClick(w, Qt::Key_Escape);
    QCOMPARE(view(), QString("dashboard"));
    QCOMPARE(views.size(), 0);
    QCOMPARE(switched, QStringList());
    QCOMPARE(b.projectId(), QString("pj_two"));
    // ---- and from the Dashboard, back to where the project was left
    QTest::keyClick(w, Qt::Key_Escape);
    QCOMPARE(view(), tab);

    // ---- its request and its artifact open in its own project, and close back to it
    winDo(w, "win.view = 'dashboard'");
    for (const char *what : {"openPull", "openArtifact"}) {
        const bool pull = what == QByteArray("openPull");
        b.selectProjectBehind("pj_two");
        scroll->setProperty("contentY", at);
        tap(w, row("h5"));
        QTRY_VERIFY(named(piece, "workDetail"));
        auto *over = w->findChild<QObject *>(pull ? "pullsDialog" : "artifactViewer");
        if (pull) QMetaObject::invokeMethod(named(piece, "workDetail"), what, Q_ARG(QVariant, (QVariantMap{{"repo", "website"}, {"number", 7}})));
        else QMetaObject::invokeMethod(named(piece, "workDetail"), what, Q_ARG(QString, "ar_0123456789"));
        QTRY_VERIFY(over->property("visible").toBool());
        QCOMPARE(b.projectId(), mw.pid);
        QMetaObject::invokeMethod(over, "close");
        QTRY_VERIFY(!over->property("visible").toBool());
        QVERIFY(view() == "dashboard" && piece->isVisible());
        QTest::keyClick(w, Qt::Key_Escape);
        QVERIFY(!piece->isVisible() && scroll->isVisible());
    }

    // ---- a server without the one read of every project: the same page
    b.m_server.remove("work_all");
    b.m_projectsLoaded = true;
    b.m_threads.insert("h1", QVariantMap{{"id", "h1"}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"title", "One to answer"}, {"status", "running"}});
    emit b.serverChanged();
    emit b.threadsChanged();
    QTRY_VERIFY(row("h1") && !row("h5"));
    scroll->setProperty("contentY", 0);
    QVERIFY(still(w, page));
    tap(w, row("h1"));
    QTRY_VERIFY(named(piece, "workDetail"));
    QCOMPARE(view(), QString("dashboard"));
    QTest::keyClick(w, Qt::Key_Escape);
    b.m_server.insert("work_all", true);
    emit b.serverChanged();
    QTRY_VERIFY(row("h9") && row("h5"));
    QVERIFY(still(w, page));

    // ---- no card for it: its chat; the coordinator's own: the project's
    scroll->setProperty("contentY", at);
    tap(w, row("h9"));
    QTRY_COMPARE(b.threadId(), QString("h9"));
    QCOMPARE(view(), QString("chat"));
    winDo(w, "win.view = 'dashboard'");
    QVERIFY(!piece->isVisible());
    scroll->setProperty("contentY", at);
    tap(w, row("main"));
    QCOMPARE(b.threadId(), QString("main"));
    QCOMPARE(view(), QString("chat"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Ask Operator about a chat: the one conversation, the chat named in its message box, nothing
// sent; what was being written stays. An older server starts a conversation about it.
void SwitchboardTests::askOperatorNamesTheChat() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    const QString project = b.m_project.value("name").toString();
    b.m_threads.insert("h1", QVariantMap{{"id", "h1"}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"title", "Fix the login form"}, {"status", "idle"}});
    FakeOperator op;
    QJsonObject legacy = FakeOperator::conv("op_legacy", mw.pid, "Why is Demo stuck", 0, false, 500);
    legacy["read_only"] = true;
    op.convs["op_legacy"] = legacy;
    op.convs["op_all"] = FakeOperator::conv("op_all", "", "Get both launches moving", 0, false, 100);
    mw.custom = [&op, &b](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "GET" && r.path == "/whoami") {
            body = QJsonDocument(QJsonObject::fromVariantMap(b.m_server)).toJson(QJsonDocument::Compact);
            return true;
        }
        return op.handle(r, status, body);
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    b.m_server = QVariantMap{{"version", "1.20.0"}, {"api", 4}, {"api_min", 1}, {"operator", true}, {"operator_global", true}};
    emit b.serverChanged();
    QTRY_COMPARE(b.operatorConversations().size(), 2);
    auto *page = w->findChild<QQuickItem *>("operatorPage");
    QObject *box = qvariant_cast<QObject *>(page->property("composer"));
    b.askOperatorAbout("h1");
    QCOMPARE(w->property("view").toString(), QString("operator"));
    QCOMPARE(b.operatorConversationId(), QString("op_all"));
    QCOMPARE(box->property("text").toString(), QString("About “Fix the login form” in %1: ").arg(project));
    QTRY_VERIFY(box->property("activeFocus").toBool());
    box->setProperty("text", "Is it stuck?");
    b.askOperatorAbout("main");
    QCOMPARE(box->property("text").toString(), QString("Is it stuck?\n\nAbout %1's coordinator: ").arg(project));
    QTest::qWait(100);
    for (const auto &r : mw.host.log)
        QVERIFY2(r.method != "POST" || !r.path.startsWith("/operator"), qPrintable(r.path));

    // ---- from the Work page's menu, its message box keeps the keyboard once the menu is gone
    box->setProperty("text", "");
    w->setProperty("view", "work");
    auto *menu = w->findChild<QQuickItem *>("workMenu");
    tap(w, menu);
    QTRY_VERIFY(menu->property("menuOpen").toBool());
    QTRY_VERIFY(named(w->contentItem(), "rowMenu_operator"));
    tap(w, named(w->contentItem(), "rowMenu_operator"));
    QTRY_COMPARE(w->property("view").toString(), QString("operator"));
    QTRY_VERIFY(!menu->property("menuOpen").toBool());
    QTRY_VERIFY(box->property("activeFocus").toBool());

    // ---- from the chat's own menu, and from Ctrl+P: the same
    auto *input = qobject_cast<QQuickItem *>(box);
    const QString about = QString("About “Fix the login form” in %1: ").arg(project);
    auto openChat = [&] {
        box->setProperty("text", "");
        b.selectThread("h1");
        QTRY_COMPARE(w->property("view").toString(), QString("chat"));
        QTRY_VERIFY(w->findChild<QQuickItem *>("composerInput")->hasActiveFocus());
    };
    openChat();
    QObject *overflow = w->findChild<QObject *>("overflowMenu");
    tap(w, w->findChild<QQuickItem *>("chatOverflow"));
    QTRY_VERIFY(overflow->property("opened").toBool());
    tap(w, named(w->contentItem(), "ovOperator"));
    QTRY_COMPARE(w->property("view").toString(), QString("operator"));
    QTRY_VERIFY(!overflow->property("visible").toBool());
    QTRY_VERIFY(input->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_H);
    QCOMPARE(box->property("text").toString(), about + "h");
    mw.shot(w, "operator-asked-from-chat");

    openChat();
    QObject *actions = w->findChild<QObject *>("projectActions");
    QTest::keyClick(w, Qt::Key_P, Qt::ControlModifier);
    QTRY_VERIFY(actions->property("opened").toBool());
    for (const char c : QByteArray("operator"))
        QTest::keyClick(w, c);
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_COMPARE(w->property("view").toString(), QString("operator"));
    QTRY_VERIFY(!actions->property("visible").toBool());
    QTRY_VERIFY(input->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_H);
    QCOMPARE(box->property("text").toString(), about + "h");

    // ---- a click anywhere on its line takes the keyboard back
    for (const double x : {4.0, input->width() / 2, input->width() - 4})
        for (const double at : {0.1, 0.5, 0.9}) {
            w->findChild<QQuickItem *>("operatorMenu")->forceActiveFocus();
            QVERIFY(!input->hasActiveFocus());
            QTest::mouseClick(w, Qt::LeftButton, {}, input->mapToScene(QPointF(x, input->height() * at)).toPoint());
            QVERIFY2(input->hasActiveFocus(), qPrintable(QString("clicked at %1 px, %2 of its height").arg(x).arg(at)));
        }

    // ---- its scroll bar is there once the text needs it
    QQuickItem *view = input->parentItem();
    while (view && !view->inherits("QQuickScrollView"))
        view = view->parentItem();
    QVERIFY(view);
    auto *bar = qvariant_cast<QQuickItem *>(QQmlProperty(view, "ScrollBar.vertical", qmlContext(view)).read());
    QVERIFY(bar);
    QVERIFY(!bar->isVisible());
    box->setProperty("text", QStringList(30, "one more line").join('\n'));
    QTRY_VERIFY(bar->isVisible() && bar->property("size").toDouble() < 1);
    box->setProperty("text", "");
    QTRY_VERIFY(!bar->isVisible());

    // ---- in a narrow window the menu lies over an empty chat's suggestions: they don't get its click
    w->setMinimumWidth(600);
    box->setProperty("text", "");
    b.selectThread("main");
    QTRY_COMPARE(w->property("view").toString(), QString("chat"));
    QTRY_VERIFY(!b.historyLoading());
    auto *chat = w->findChild<QQuickItem *>("composerInput");
    chat->setProperty("text", "");
    QQuickItem *row = nullptr;
    QPointF both;
    auto *more = w->findChild<QQuickItem *>("chatOverflow");
    for (int height = 860; both.isNull() && height >= 560; height -= 20) {
        w->resize(700, height);
        QTRY_COMPARE(w->size(), QSize(700, height));
        QTRY_VERIFY(more->mapToScene(QPointF(more->width(), 0)).x() <= 700);
        tap(w, more);
        QTRY_VERIFY(overflow->property("opened").toBool());
        row = named(w->contentItem(), "ovOperator");
        const QRectF at = row->mapRectToScene(row->boundingRect()).adjusted(4, 4, -4, -4);
        for (QQuickItem *chip : itemsNamed(w->contentItem(), "chatSuggestion"))
            if (const QRectF r = chip->mapRectToScene(chip->boundingRect()).adjusted(4, 4, -4, -4) & at; chip->isVisible() && !r.isEmpty())
                both = r.center();
        if (both.isNull()) {
            QTest::keyClick(w, Qt::Key_Escape);
            QTRY_VERIFY(!overflow->property("visible").toBool());
        }
    }
    QVERIFY(!both.isNull());
    QTest::mouseClick(w, Qt::LeftButton, {}, both.toPoint());
    QTRY_COMPARE(w->property("view").toString(), QString("operator"));
    QTRY_VERIFY(input->hasActiveFocus());
    QCOMPARE(chat->property("text").toString(), QString());
    QTest::keyClick(w, Qt::Key_H);
    QCOMPARE(box->property("text").toString(), QString("About %1's coordinator: h").arg(project));

    // ---- only conversations of before, which take no messages: a new one
    b.openOperatorConversation("op_legacy");
    b.m_opConvs.remove("op_all");
    b.askOperatorAbout("h1");
    QCOMPARE(b.operatorConversationId(), QString());

    b.m_server.remove("operator_global");
    emit b.serverChanged();
    b.askOperatorAbout("h1");
    QTRY_COMPARE(asked(mw.host, "POST", "/operator/conversations").size(), 1);
    QCOMPARE(asked(mw.host, "POST", "/operator/conversations")[0], (QJsonObject{{"scope", mw.pid}, {"chat", "h1"}}));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// A check that runs turns, one that waits fades, one that's done holds still; all on one line.
void SwitchboardTests::workChecksMoveWhileUnderWay() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    auto stand = [&](const char *tester, const char *reviewer) {
        QJsonObject c = work.cards[0].toObject();
        c["checked_by"] = QJsonArray{QJsonObject{{"stage", "tester"}, {"thread_id", "t1"}, {"state", tester}}, QJsonObject{{"stage", "reviewer"}, {"state", reviewer}}};
        work.cards[0] = c;
    };
    stand("running", "waiting");
    work.serve(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    auto says = [&](const char *words) { // (looked up afresh: the piece is made again as its tab or its card changes)
        QQuickItem *detail = named(w->findChild<QQuickItem *>("workPage"), "workDetail");
        return detail && textsIn(detail).contains(words) && itemsNamed(detail, "workCheckIcon").size() == 2;
    };
    workTab(w);
    QTRY_VERIFY(says("Reviewer waiting"));
    auto icon = [&](int i) { return itemsNamed(w->findChild<QQuickItem *>("workPage"), "workCheckIcon").value(i); };
    auto moving = [&](int i) {
        int n = 0;
        if (!icon(i)) return -1;
        for (QObject *o : icon(i)->children())
            n += o->inherits("QQuickAbstractAnimation") && o->property("running").toBool();
        return n;
    };
    auto middle = [&](int i) { return icon(i)->mapToScene(QPointF(icon(i)->width() / 2, icon(i)->height() / 2)).y(); }; // (a corner turns with it)
    auto level = [&] { return qAbs(middle(0) - middle(1)) < 0.01; };
    QCOMPARE(icon(0)->property("name").toString(), QString("loader"));
    QCOMPARE(icon(1)->property("name").toString(), QString("clock"));
    QTRY_VERIFY(icon(0)->rotation() > 0 && icon(1)->opacity() < 1);
    QCOMPARE(icon(0)->opacity(), 1.0);
    QCOMPARE(icon(1)->rotation(), 0.0);
    QVERIFY(level());
    mw.shot(w, "work-checks");

    winDo(w, "win.pickTab('chat')"); // (out of sight the piece is gone, and asks for no frames)
    QTRY_VERIFY(!icon(0) && !icon(1));
    workTab(w);
    QTRY_VERIFY(moving(0) == 1 && moving(1) == 1);

    stand("passed", "failed");
    mw.backend.handleEvent(streamEvent(61, "work", "", {{"project", mw.pid}}));
    QTRY_VERIFY(says("Reviewer failed"));
    QVERIFY(moving(0) == 0 && moving(1) == 0);
    QVERIFY(icon(0)->rotation() == 0 && icon(1)->opacity() == 1);
    QVERIFY(level());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// What waits for a review comes first, then the proof, whole and picked by its caption, then the
// report with the activity beside it; under it, and the title under the buttons, in a narrow pane.
void SwitchboardTests::workDetailLeadsWithReview() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    QJsonObject c = work.cards[1].toObject();
    auto shot = [](char sha, const char *caption, int w, int h) { return QJsonObject{{"sha", QString(64, sha)}, {"mime", "image/png"}, {"name", "shot.png"}, {"caption", caption}, {"w", w}, {"h", h}}; };
    QJsonArray proof{shot('a', "Autumn landing page", 1440, 700), shot('b', "Grind selector", 1440, 700), shot('c', "Mobile checkout", 390, 692)};
    c["proof"] = proof; c["proof_total"] = 3;
    c["report"] = "The cart keeps each bag's grind."; c["report_at"] = work.now;
    c["checked_by"] = QJsonArray{QJsonObject{{"stage", "reviewer"}, {"thread_id", "t2"}, {"state", "passed"}}, QJsonObject{{"stage", "tester"}, {"thread_id", "t1"}, {"state", "passed"}}};
    c["artifacts"] = QJsonArray{QJsonObject{{"id", "ar_0000000001"}, {"title", "Autumn storefront test notes"}, {"kind", "markdown"}, {"version", 2}, {"updated", work.now}}};
    c["news"] = QJsonArray{WorkSeed::news(56, "report", "Reported its result", work.now), WorkSeed::news(50, "check", "Tester passed the work", work.now - work.min)};
    c["steps"] = QJsonObject{{"done", 5}, {"total", 5}};
    work.cards[1] = c;
    work.serve(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1400, 860);
    QQuickItem *page = workTab(w);
    QTRY_VERIFY(workNamed(page, "Speed up the checkout API"));
    tap(w, workNamed(page, "Speed up the checkout API"));
    QQuickItem *detail = nullptr;
    QTRY_VERIFY((detail = named(page, "workDetail")) && textsIn(detail).contains("5 of 5 steps"));
    auto box = [&](const char *name) { QQuickItem *i = named(detail, name); return i->mapRectToItem(detail, i->boundingRect()); };

    QTRY_VERIFY(box("workReview").bottom() < box("workProof").top() && box("workProof").bottom() < box("workSays").top());
    QVERIFY(box("workDetailOutcome").bottom() < box("workReview").top());
    QTRY_COMPARE(box("workActivity").top(), box("workSays").top());
    QVERIFY(box("workActivity").left() > box("workSays").right());
    QVERIFY(qAbs(box("workDetailState").center().y() - box("workDetailTitle").center().y()) < 4);
    const QString review = textsIn(named(detail, "workReview"));
    for (const char *words : {"Checks passing", "storefront #214", "Review and merge", "Reviewer passed", "Tester passed"})
        QVERIFY2(review.contains(words), qPrintable(review));

    // ---- the picture is whole; one picked stays through a refresh with newer proof before it
    auto *large = named(detail, "workPic");
    auto fits = [](const QObject *o) { return o->property("fillMode").isValid() && o->property("fillMode").toInt() == 1; }; // (PreserveAspectFit)
    const auto parts = large->childItems();
    QVERIFY(std::any_of(parts.begin(), parts.end(), fits));
    auto shown = [&] { return large->property("media").toMap()["caption"].toString(); };
    QCOMPARE(shown(), QString("Autumn landing page"));
    QCOMPARE(rowsNamed(detail, "workProofChoice").size(), 3);
    QVERIFY(textsIn(rowsNamed(detail, "workProofChoice")[2]).contains("390 × 692"));
    tap(w, rowsNamed(detail, "workProofChoice")[2]);
    QCOMPARE(shown(), QString("Mobile checkout"));
    proof.prepend(shot('d', "Order total", 1440, 700));
    c["proof"] = proof; c["proof_total"] = 14;
    work.cards[1] = c;
    mw.backend.loadWork();
    QTRY_COMPARE(rowsNamed(detail, "workProofChoice").size(), 4);
    QCOMPARE(shown(), QString("Mobile checkout"));
    QVERIFY(textsIn(named(detail, "workProof")).contains("The latest 4 of 14"));
    QSignalSpy opened(detail, SIGNAL(openMedia(int)));
    QMetaObject::invokeMethod(large, "tapped");
    QCOMPARE(opened.size(), 1);
    QCOMPARE(opened[0][0].toInt(), 3);
    QTest::keyClick(w, Qt::Key_Escape);

    // ---- narrow
    w->resize(1070, 860);
    QTRY_VERIFY(detail->property("slim").toBool());
    QTRY_VERIFY(box("workActivity").top() > box("workSays").bottom());
    QVERIFY(box("workReview").bottom() < box("workProof").top());
    QVERIFY(box("workDetailTitle").top() >= box("workOpenChat").bottom());
    for (const char *name : {"workReview", "workProof", "workSays", "workActivity", "workOpenChat"})
        QVERIFY2(box(name).left() >= 0 && box(name).right() <= detail->width(), name);
    mw.shot(w, "work-detail-narrow");
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The agent's model by its name, wherever the piece says one, and no account's id on screen.
void SwitchboardTests::workDetailNamesModels() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    work.serve(mw);
    Backend &b = mw.backend;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1400, 860);
    b.m_providers = {QVariantMap{{"id", "pv_408b73b73f"}, {"name", "Anthropic"}, {"kind", "anthropic"}}};
    b.m_models = {QVariantMap{{"id", "pv_408b73b73f/claude-opus-5-5"}, {"name", "claude-opus-5-5"}, {"provider_id", "pv_408b73b73f"}, {"caps", QVariantMap{}}}};
    emit b.modelsChanged();
    QQuickItem *page = workTab(w);
    auto says = [&](const QString &id) {
        QJsonObject c = work.cards[0].toObject();
        c["model_id"] = id;
        c["error"] = "No answer from " + id;
        c["outcome"] = "Stopped early, with no answer from " + QString(id).remove('_'); // (the server takes markup out)
        c["news"] = QJsonArray{WorkSeed::news(40, "stopped", qPrintable("Stopped: " + id + " is overloaded"), work.now)};
        c["checked_by"] = QJsonArray{QJsonObject{{"stage", "tester"}, {"state", "failed"}, {"detail", id + " failed"}}};
        work.cards[0] = c;
        b.loadWork();
        if (!QTest::qWaitFor([&] { return b.work().value("cards").toList().value(0).toMap().value("model_id") == id; })) return QString("not read");
        return named(page, "workDetail") ? textsIn(page) : QString("no piece"); // (its row in the list too)
    };
    QTRY_VERIFY(named(page, "workDetail"));
    QTRY_VERIFY(!b.m_workLoading);
    const QString known = says("pv_408b73b73f/claude-opus-5-5");
    for (const char *words : {"Implementer · Anthropic · Opus 5.5", "No answer from Anthropic · Opus 5.5", "Stopped: Anthropic · Opus 5.5 is overloaded", "Stopped early, with no answer from Anthropic · Opus 5.5"})
        QVERIFY2(known.contains(words), qPrintable(known));
    QVERIFY2(!known.contains("pv") && !known.contains("claude-opus"), qPrintable(known));
    const QString gone = says("pv_0123456789/gpt-5.5-codex");
    QVERIFY2(gone.contains("Implementer · GPT 5.5 Codex") && !gone.contains("pv"), qPrintable(gone));
    const QString bare = says("pv_0123456789");
    QVERIFY2(bare.contains("Implementer · Unknown model") && !bare.contains("pv"), qPrintable(bare));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// A seen piece that New results keeps for its open request looks as read as one in Earlier.
void SwitchboardTests::workKeptByItsRequestLooksSeen() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    QJsonObject seen = work.card("k1", "Gift wrap at checkout", "new", "", "", 9, 30), fresh = work.card("k2", "Faster product search", "new", "report", "Results in 90 ms", 9, 20);
    seen["status"] = "stopped";
    seen["pulls"] = QJsonArray{work.pull("storefront", 219, "Gift wrap at checkout", true, "pending")};
    work.cards = QJsonArray{seen, fresh};
    work.serve(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    QQuickItem *page = workTab(w);
    QTRY_COMPARE(groupsOf(page), QString("needs 0, ready 0, new 2, working 0, earlier 0"));
    auto tint = [&](const char *title) {
        for (QQuickItem *p = workNamed(page, title); p; p = p->parentItem())
            if (const QVariant g = p->property("glyph"); g.isValid()) return g.value<QJSValue>().property("tint").toVariant().value<QColor>();
        return QColor();
    };
    QVERIFY(tint("Gift wrap at checkout").isValid());
    QVERIFY(tint("Gift wrap at checkout") != tint("Faster product search"));
    QVERIFY2(textsIn(workNamed(page, "Gift wrap at checkout")).contains("Stopped"), qPrintable(textsIn(page)));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The chat page too, but for what the agent wrote as a message and the user's answer.
void SwitchboardTests::chatNamesModels() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_providers = {QVariantMap{{"id", "pv_408b73b73f"}, {"name", "Anthropic"}, {"kind", "anthropic"}}};
    b.m_models = {QVariantMap{{"id", "pv_408b73b73f/claude-opus-5-5"}, {"name", "claude-opus-5-5"}, {"provider_id", "pv_408b73b73f"}, {"caps", QVariantMap{}}}};
    b.m_modelsLoaded = true;
    b.m_todos = {QVariantMap{{"id", "1"}, {"content", "Read the importer"}, {"status", "completed"}},
                 QVariantMap{{"id", "2"}, {"content", "Import the catalogue with pv_408b73b73f/claude-opus-5-5"}, {"status", "in_progress"}},
                 QVariantMap{{"id", "3"}, {"content", "Compare it with pv_0123456789/gpt-5.5-codex"}, {"status", "pending"}}};
    const QVariantMap start = ev(1, "user_message", {{"text", "Import the autumn catalogue."}});
    b.m_chat.load({start,
                   ev(2, "warning", {{"message", "pv_0123456789/gpt-5.5-codex is slow to answer"}}),
                   ev(3, "error", {{"kind", "model_unreachable"}, {"message", "The model couldn't be reached (pv_408b73b73f/claude-opus-5-5: overloaded)."}}),
                   ev(4, "error", {{"message", "Import failed: pv_0123456789/gpt-5.5-codex gave no answer"}}),
                   ev(5, "answer", {{"id", "ib_gone"}, {"text", "Use pv_0123456789/gpt-5.5-codex"}}),
                   ev(6, "assistant_text", {{"message_id", "m1"}, {"text", "I ran it on `pv_0123456789/gpt-5.5-codex`."}}),
                   ev(7, "subagent_started", {{"child", "h1"}, {"role", "implementer"}, {"title", "Fix the login form"}}),
                   ev(8, "consult", {{"child", "tc1"}, {"state", "working"}, {"handover", "record"}, {"why", "pv_0123456789/gpt-5.5-codex is over its limit"}}),
                   ev(9, "consult_freed", {{"outcome", "failed"}, {"why", "no usable model (\"pv_0123456789/gpt-5.5-codex\")"}, {"left", 0}})});
    QVariantMap h1 = b.m_threads.value("h1").toMap();
    h1["status"] = "running";
    b.m_threads["h1"] = h1;
    b.handleEvent(streamEvent(50, "todo_update", "h1", {{"items", QVariantList{QVariantMap{{"content", "Ask pv_0123456789/gpt-5.5-codex"}, {"status", "in_progress"}}}}}));
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1100, 860);
    auto *chat = w->findChild<QQuickItem *>("chatPane");
    QVERIFY(chat);
    QTRY_VERIFY2(textsIn(chat).contains("Import failed: GPT 5.5 Codex gave no answer"), qPrintable(textsIn(chat)));
    const QString page = textsIn(chat);
    for (const char *words : {"GPT 5.5 Codex is slow to answer", "The model couldn't be reached (Anthropic · Opus 5.5: overloaded).",
                              "Import the catalogue with Anthropic · Opus 5.5", "0/1 · Ask GPT 5.5 Codex",
                              "Started on Switchboard's record of this chat: GPT 5.5 Codex is over its limit",
                              "Consult ended (no usable model (\"GPT 5.5 Codex\")): its runner", "You answered: Use pv_0123456789/gpt-5.5-codex"})
        QVERIFY2(page.contains(words), qPrintable(page));
    QCOMPARE(page.count("pv_"), 1); // (the answer; the agent's message is no QQuickText)
    QCOMPARE(b.m_chat.items().at(5).text, QString("I ran it on `pv_0123456789/gpt-5.5-codex`."));
    mw.shot(w, "chat-names-models");

    auto *plan = w->findChild<QQuickItem *>("chatPlan");
    QVERIFY(plan);
    plan->setProperty("expanded", true);
    QTRY_VERIFY2(textsIn(plan).contains("Compare it with GPT 5.5 Codex"), qPrintable(textsIn(plan)));
    QVERIFY(!textsIn(plan).contains("pv_"));
    plan->setProperty("expanded", false);

    auto *toast = w->findChild<QObject *>("toast");
    QVERIFY(toast);
    emit b.messageFailed("Hi", "the mentioned model \"pv_0123456789/gpt-5.5-codex\" is no longer available; pick another", {}, {}, "main");
    QCOMPARE(toast->property("message").toString(), QString("Not sent: the mentioned model \"GPT 5.5 Codex\" is no longer available; pick another"));
    emit b.toast("pv_408b73b73f/claude-opus-5-5 can't call tools");
    QCOMPARE(toast->property("message").toString(), QString("Anthropic · Opus 5.5 can't call tools"));

    // a line said between steps is the row's caption, by name; opened, it is the agent's own words
    QVERIFY(mw.ownWarnings().isEmpty());
    b.m_chat.load({start,
                   ev(2, "assistant_text", {{"message_id", "m1"}, {"text", "Asking pv_0123456789/gpt-5.5-codex next."}}),
                   ev(3, "tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "calc.py"}, {"status", "completed"}}),
                   ev(4, "tool_call", {{"id", "c2"}, {"kind", "read"}, {"title", "abs.py"}, {"status", "completed"}})});
    b.m_chat.endStreaming();
    QTRY_VERIFY2(textsIn(chat).contains("Asking GPT 5.5 Codex next."), qPrintable(textsIn(chat)));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The list scrolled away from the row the keyboard is on stays there when the focus comes back,
// from another window or a dialog; the arrows bring their row into view.
void SwitchboardTests::workListKeepsItsPlace() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed s;
    for (int i = 0; i < 40; ++i)
        s.cards << s.card(qPrintable(QString("n%1").arg(i)), "Tidy the cart", "new", "report", "Tidied", 20, 30 + i);
    s.serve(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    auto *view = named(workTab(w), "workListScroll");
    QVERIFY(view);
    QTRY_VERIFY(view->property("contentHeight").toReal() > 2 * view->height());
    QVERIFY(QTest::qWaitForWindowActive(w));
    QVERIFY(still(w, view));
    named(workTab(w), "workList")->forceActiveFocus();
    QTest::keyClick(w, Qt::Key_Down);
    QTest::keyClick(w, Qt::Key_Down);
    QQuickItem *row = w->activeFocusItem();
    QVERIFY(keyRow(row) != "nothing");
    QVERIFY(still(w, view));
    const qreal place = view->property("contentHeight").toReal() - view->height();
    auto settled = [&] { return still(w, view) ? view->property("contentY").toReal() : -1; };

    view->setProperty("contentY", place);
    QWindow other;
    other.resize(100, 100);
    other.show();
    other.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&other));
    QTRY_VERIFY(!w->activeFocusItem());
    w->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(w));
    QTRY_COMPARE(w->activeFocusItem(), row);
    QCOMPARE(settled(), place);

    auto *dialog = w->findChild<QObject *>("projectDlg");
    QVERIFY(QMetaObject::invokeMethod(dialog, "openFor", Q_ARG(QVariant, true)));
    QTRY_VERIFY(dialog->property("opened").toBool() && w->activeFocusItem() != row);
    QTest::keyClick(w, Qt::Key_Tab);
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_COMPARE(w->activeFocusItem(), row);
    QCOMPARE(settled(), place);

    QTest::keyClick(w, Qt::Key_Down);
    QVERIFY(w->activeFocusItem() != row);
    QVERIFY(settled() < place / 2);

    // (narrow, a card takes the list's place: back from it, its row is in view)
    w->resize(1000, 800);
    QVERIFY(still(w, view));
    row = w->activeFocusItem();
    const QString id = keyRow(row);
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_VERIFY(!view->isVisible());
    view->setProperty("contentY", view->property("contentHeight").toReal() - view->height());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(view->isVisible());
    QTRY_COMPARE(keyRow(w->activeFocusItem()), id);
    QVERIFY(still(w, view));
    const qreal y = w->activeFocusItem()->mapToItem(view, QPointF()).y();
    QVERIFY2(y >= 0 && y < view->height(), qPrintable(QString::number(y)));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// A server without Work cards is asked for none: no tabs, and the Overview beside the chat.
void SwitchboardTests::workNeedsTheServersFlag() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    OverviewSeed s;
    seedOverview(mw, s);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    mw.backend.openMain();
    QCOMPARE(w->property("view").toString(), QString("chat"));
    auto *panel = w->findChild<QQuickItem *>("overviewPanel");
    QTRY_VERIFY(!rowsNamed(panel, "overviewAgentRow").isEmpty());
    QVERIFY(!w->findChild<QQuickItem *>("slimWork")->isVisible());
    QVERIFY(!named(w->findChild<QQuickItem *>("chatPane"), "projectTabs")->isVisible());
    QTest::qWait(200);
    for (const auto &r : mw.host.log)
        QVERIFY2(!r.path.contains("/work"), qPrintable(r.path));
}
