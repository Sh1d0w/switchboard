#include "switchboard_tests.h"

void SwitchboardTests::tap(QQuickWindow *w, QQuickItem *i) {
    if (!i) { QTest::qFail("tap: no such item", __FILE__, __LINE__); return; }
    QTest::qWait(50);
    const QPoint at = i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint();
    QTest::mouseMove(w, at);
    QTest::mouseClick(w, Qt::LeftButton, {}, at);
}

QQuickItem *SwitchboardTests::cardNamed(QQuickItem *root, const QString &title) {
    for (QQuickItem *c : rowsNamed(root, "workCard"))
        if (c->property("card").toMap().value("title") == title) return c;
    return nullptr;
}

// The Overview has the Work section in place of Agents and Pull requests; the view groups the
// cards; a question is answered on its card; a card opened is marked through what it showed,
// Mark all marks the rest, and a live event brings the list again.
void SwitchboardTests::workCardsAreReadAnsweredAndMarked() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    OverviewSeed s;
    seedOverview(mw, s);
    WorkSeed work;
    work.serve(mw);
    Backend &b = mw.backend;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    b.loadWork();
    auto *panel = w->findChild<QQuickItem *>("overviewPanel");
    QTRY_VERIFY(panel && panel->isVisible());

    // ---- the Overview's section
    QTRY_COMPARE(rowsNamed(panel, "overviewWorkRow").size(), 3); // (what needs you has its own section above)
    QVERIFY(rowsNamed(panel, "overviewAgentRow").isEmpty() && rowsNamed(panel, "overviewPullRow").isEmpty());
    const QString section = textsIn(named(panel, "overviewWork"));
    QVERIFY2(section.contains("3 new") && section.contains("2 to merge") && section.contains("Product page on a phone") && section.contains("1 earlier, already seen"), qPrintable(section));
    const QString counts = textsIn(named(panel, "overviewCounts"));
    QVERIFY2(counts.contains("2 to merge") && counts.contains("1 working"), qPrintable(counts));

    // ---- the view
    QMetaObject::invokeMethod(w, "inspect", Q_ARG(QVariant, "work"));
    auto *dialog = w->findChild<QObject *>("workDialog");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *list = w->findChild<QQuickItem *>("workPanel");
    QVERIFY(list);
    QTRY_COMPARE(rowsNamed(list, "workCard").size(), 4);
    QStringList groups;
    for (const char *g : {"needs", "ready", "new", "working"})
        groups << QString::number(rowsNamed(named(list, QString("workGroup_") + g), "workCard").size());
    QCOMPARE(groups.join(","), QString("1,1,1,1"));
    QVERIFY(work.marks.isEmpty()); // (showing the list marks nothing)
    mw.shot(w, "work-list");
    QQuickItem *scroll = named(list, "workList");
    scroll->setProperty("contentY", scroll->property("contentHeight").toReal() - scroll->height());
    tap(w, named(list, "workEarlier"));
    QTRY_COMPARE(rowsNamed(list, "workEarlierRow").size(), 1);
    scroll->setProperty("contentY", 0);
    m_opened.clear();

    // ---- the question, on its card
    QQuickItem *coupon = cardNamed(list, "Fix the coupon field on Safari");
    QVERIFY(coupon && textsIn(coupon).contains("Should coupon codes ignore case?"));
    {
        QQuickItem *pick = rowsNamed(coupon, "workPick").value(0);
        const QPoint at = pick->mapToScene(QPointF(pick->width() / 2, pick->height() / 2)).toPoint();
        QTest::mouseClick(w, Qt::LeftButton, {}, at);
        QTRY_COMPARE(work.answers, QStringList{"Ignore case"});
        // a double click's second one, once the cards under it have moved up: opens nothing
        b.loadWork();
        QTRY_VERIFY(!named(list, "workGroup_needs")->isVisible());
        QTest::mouseClick(w, Qt::LeftButton, {}, at);
    }
    QTest::qWait(150);
    QCOMPARE(work.answers.size(), 1);
    QVERIFY(dialog->property("opened").toBool() && !list->property("detailed").toBool() && m_opened.isEmpty());
    QTRY_VERIFY(!named(list, "workSettle")->isVisible());
    b.handleEvent(streamEvent(60, "inbox_resolved", "h1", {{"id", "ib_case"}}));
    QTRY_COMPARE(rowsNamed(named(list, "workGroup_working"), "workCard").size(), 2);
    QVERIFY(work.marks.isEmpty()); // (nor does an answer)

    // ---- one card: marked through what it shows; what comes meanwhile stays "new since" and
    // is marked as it is left
    tap(w, cardNamed(list, "Fix the coupon field on Safari"));
    QQuickItem *detail = nullptr;
    QTRY_VERIFY((detail = named(list, "workDetail")));
    QTRY_COMPARE(work.marks.size(), 1);
    QCOMPARE(work.marks[0]["chat"].toString(), QString("main"));
    QCOMPARE(QJsonDocument(work.marks[0]["cards"].toArray()).toJson(QJsonDocument::Compact), QByteArray(R"([{"id":"h1","through":40}])"));
    QTRY_VERIFY(!b.work().value("cards").toList()[0].toMap()["new"].toBool());
    QVERIFY(textsIn(detail).contains("New since"));
    QCOMPARE(rowsNamed(detail, "workNews").size(), 2); // (not what was seen before)
    QVERIFY(textsIn(detail).contains("passed") && textsIn(detail).contains("not run yet"));
    mw.shot(w, "work-card");
    {
        QJsonObject c = work.cards[0].toObject();
        QJsonArray news = c["news"].toArray();
        news.prepend(WorkSeed::news(70, "pull_ready", "storefront #215 is ready for review", work.now));
        c["news"] = news; c["through"] = 70; c["new"] = true; c["new_kind"] = "pull_ready";
        work.cards[0] = c;
        work.counts["new"] = 3;
    }
    const int reads = work.reads;
    for (int i = 0; i < 5; ++i)
        b.handleEvent(streamEvent(61 + i, "work", "", {{"project", mw.pid}}));
    QTRY_COMPARE(rowsNamed(detail, "workNews").size(), 3);
    QCOMPARE(work.reads, reads + 1); // (one read for a burst)
    b.handleEvent(streamEvent(70, "work", "", {{"project", "pj_two"}}));
    QTest::qWait(250);
    QCOMPARE(work.reads, reads + 1); // (another project's)
    tap(w, named(detail, "workBack"));
    QTRY_COMPARE(work.marks.size(), 2);
    QCOMPARE(work.marks[1]["cards"].toArray()[0].toObject()["through"].toInt(), 70);

    // ---- Mark all seen: what is still new, no more
    QQuickItem *all = named(list, "workMarkAll");
    QTRY_VERIFY(all->isVisible() && all->isEnabled());
    QTRY_VERIFY(textsIn(named(list, "workCounts")).contains("2 new"));
    tap(w, all);
    QTRY_COMPARE(work.marks.size(), 3);
    QCOMPARE(work.marks[2]["cards"].toArray().size(), 2);
    QTRY_VERIFY(!all->isEnabled());
    QTRY_VERIFY(named(list, "workSeenAt")->property("text").toString().startsWith("Nothing new since"));

    // ---- Esc: the card, then the view
    {
        const QPoint title = cardNamed(list, "Speed up the checkout API")->mapToScene(QPointF(80, 20)).toPoint(); // (its middle is a request)
        QTest::mouseClick(w, Qt::LeftButton, {}, title);
    }
    QTRY_VERIFY(named(list, "workDetail"));
    QTest::qWait(100);
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!named(list, "workDetail"));
    QVERIFY(dialog->property("opened").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());

    // ---- a row of the Overview opens its card; Open chat closes the view
    tap(w, rowsNamed(panel, "overviewWorkRow").value(0));
    QTRY_VERIFY((detail = named(list, "workDetail")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(textsIn(detail).contains("Speed up the checkout API"));
    tap(w, named(detail, "workOpenChat"));
    QTRY_COMPARE(b.threadId(), QString("h2"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    for (const QString &x : std::as_const(mw.warnings))
        QVERIFY2(!x.contains("Work") && !x.contains("OverviewPanel"), qPrintable(x));
}

// The Work view by keyboard: Tab reaches every control of the list and of a card, Enter opens
// one, Esc goes back to where it was opened from. Up and Down go from card to card, and a card
// that goes or moves leaves the keyboard in its place.
void SwitchboardTests::workByKeyboard() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    OverviewSeed s;
    seedOverview(mw, s);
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
    w->resize(1440, 900);
    mw.backend.loadWork();
    QMetaObject::invokeMethod(w, "inspect", Q_ARG(QVariant, "work"));
    auto *dialog = w->findChild<QObject *>("workDialog");
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *list = w->findChild<QQuickItem *>("workPanel");
    QTRY_COMPARE(rowsNamed(list, "workCard").size(), 4);
    auto *body = dialog->property("contentItem").value<QQuickItem *>();
    QVERIFY(still(w, body));
    winDo(w, "workPanel.showEarlier = true");
    QTRY_COMPARE(rowsNamed(list, "workEarlierRow").size(), 1);
    QTRY_VERIFY(rowsNamed(list, "workEarlierRow")[0]->width() > 0);
    QCOMPARE(tabMisses(w, body), QString());

    QQuickItem *card = cardNamed(list, "Speed up the checkout API"), *at = nullptr;
    for (int i = 0; i < 60 && !(at && at->parentItem() == card); ++i) {
        QTest::keyClick(w, Qt::Key_Tab);
        at = w->activeFocusItem();
    }
    QVERIFY(at && at->parentItem() == card);
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_VERIFY(named(list, "workDetail"));
    QTRY_VERIFY(named(list, "workDetail")->isAncestorOf(w->activeFocusItem()) || w->activeFocusItem() == named(list, "workDetail"));
    QVERIFY(still(w, body));
    QCOMPARE(tabMisses(w, body), QString());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!named(list, "workDetail"));
    QTRY_COMPARE(w->activeFocusItem(), at);
    QVERIFY(dialog->property("opened").toBool());

    // ---- the arrows, past a card's own buttons and requests
    auto on = [&] {
        QQuickItem *f = w->activeFocusItem();
        QQuickItem *row = f ? f->parentItem() : nullptr;
        return row && f->property("beside").toBool() ? row->property("rowId").toString() : QString("nothing");
    };
    auto walk = [&](Qt::Key key, int n) {
        QStringList out;
        for (int i = 0; i < n; ++i) {
            QTest::keyClick(w, key);
            out << on();
        }
        return out.join(" ");
    };
    QCOMPARE(on(), QString("h2"));
    QCOMPARE(walk(Qt::Key_Up, 2), QString("h1 h1"));
    QCOMPARE(walk(Qt::Key_Down, 6), QString("h2 h5 h4 earlier h7 h7"));
    QCOMPARE(walk(Qt::Key_Up, 3), QString("earlier h4 h5"));

    // ---- a new result read moves to Earlier, folded: the keyboard is on what took its place
    winDo(w, "workPanel.showEarlier = false");
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_VERIFY(named(list, "workDetail"));
    QTRY_VERIFY(!named(list, "workGroup_new")->property("rows").toList().size());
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
    QTRY_COMPARE(rowsNamed(named(list, "workGroup_working"), "workCard").size(), 2);
    QTRY_COMPARE(on(), QString("h2"));
    // ---- a picture over the list keeps the keyboard while the list changes behind it
    auto onA = [&] { QQuickItem *f = w->activeFocusItem(); return f && f->parentItem() ? f->parentItem()->objectName() : QString(); };
    for (int i = 0; i < 60 && onA() != "workPic"; ++i)
        QTest::keyClick(w, Qt::Key_Tab);
    QCOMPARE(onA(), QString("workPic"));
    QTest::keyClick(w, Qt::Key_Return);
    auto *viewer = w->findChild<QObject *>("workViewer");
    QTRY_VERIFY(viewer->property("opened").toBool());
    QTest::qWait(100);
    QQuickItem *inViewer = w->activeFocusItem();
    QVERIFY(!body->isAncestorOf(inViewer));
    moving["group"] = "ready";
    work.cards[0] = moving;
    mw.backend.loadWork();
    QTRY_COMPARE(rowsNamed(named(list, "workGroup_ready"), "workCard").size(), 1);
    QTest::qWait(100);
    QCOMPARE(w->activeFocusItem(), inViewer);
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QVERIFY(dialog->property("opened").toBool() && !named(list, "workDetail"));
    QTRY_COMPARE(on(), QString("h2"));
    // ---- the keyboard elsewhere stays there
    for (int i = 0; i < 60 && w->activeFocusItem()->objectName() != "modalClose"; ++i)
        QTest::keyClick(w, Qt::Key_Tab);
    QQuickItem *close = w->activeFocusItem();
    QCOMPARE(close->objectName(), QString("modalClose"));
    work.cards.removeAt(0);
    mw.backend.loadWork();
    QTRY_COMPARE(rowsNamed(list, "workCard").size(), 1);
    QTest::qWait(50);
    QCOMPARE(w->activeFocusItem(), close);
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Enter twice on an answer answers once and opens nothing; the keyboard then goes on from its card.
void SwitchboardTests::workAnsweredByKeyboard() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    WorkSeed work;
    work.serve(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    mw.backend.loadWork();
    QMetaObject::invokeMethod(w, "inspect", Q_ARG(QVariant, "work"));
    QTRY_VERIFY(w->findChild<QObject *>("workDialog")->property("opened").toBool());
    auto *list = w->findChild<QQuickItem *>("workPanel");
    QTRY_COMPARE(rowsNamed(list, "workCard").size(), 4);
    for (int i = 0; i < 20 && w->activeFocusItem()->objectName() != "workPick"; ++i)
        QTest::keyClick(w, Qt::Key_Tab);
    QCOMPARE(w->activeFocusItem()->objectName(), QString("workPick"));
    QVERIFY(list->setProperty("settleMs", 600000));
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_COMPARE(work.answers.size(), 1);
    mw.backend.loadWork();
    QTRY_VERIFY(!named(list, "workGroup_needs")->isVisible());
    QTest::qWait(200); // (past several ticks: only the clock ends it)
    QTest::keyClick(w, Qt::Key_Return);
    QTest::qWait(50);
    QVERIFY(!named(list, "workDetail") && work.marks.isEmpty());
    QCOMPARE(work.answers.size(), 1);
    QVERIFY(named(list, "workSettle")->isVisible());
    list->setProperty("answeredAt", list->property("answeredAt").toDouble() - 600000); // (that long ago)
    QTRY_VERIFY(!named(list, "workSettle")->isVisible());
    auto on = [&] {
        QQuickItem *row = w->activeFocusItem() ? w->activeFocusItem()->parentItem() : nullptr;
        return row ? row->property("rowId").toString() : QString();
    };
    QTRY_COMPARE(on(), QString("h1"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Review and merge opens the request in the app's preview and merges nothing; without a
// preview, or on a device that isn't an Owner's, its page opens in the browser.
void SwitchboardTests::workReviewOpensTheRequest() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    OverviewSeed s;
    seedOverview(mw, s);
    WorkSeed work;
    work.serve(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    mw.backend.loadWork();
    QTRY_VERIFY(mw.backend.workLoaded());
    auto *dialog = w->findChild<QObject *>("workDialog");
    auto *pulls = w->findChild<QObject *>("pullsDialog");
    QVERIFY(dialog && pulls);
    QMetaObject::invokeMethod(w, "inspect", Q_ARG(QVariant, "work"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *list = w->findChild<QQuickItem *>("workPanel");
    QTRY_VERIFY(cardNamed(list, "Speed up the checkout API"));
    auto review = [&] { return rowsNamed(cardNamed(list, "Speed up the checkout API"), "workReview").value(0); };
    m_opened.clear();
    tap(w, review());
    QTRY_COMPARE(m_opened, QList<QUrl>{QUrl("https://example.invalid/storefront/pull/214")});
    QVERIFY(!pulls->property("visible").toBool());

    mw.backend.m_server.insert("pull_preview", true);
    m_opened.clear();
    mw.host.log.clear();
    tap(w, review());
    QTRY_VERIFY(pulls->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    auto asked = [&] {
        for (const auto &r : mw.host.log)
            if (r.path == "/projects/" + mw.pid + "/pulls/storefront/214/preview") return true;
        return false;
    };
    QTRY_VERIFY(asked());
    QVERIFY(m_opened.isEmpty());
    for (const auto &r : mw.host.log)
        QVERIFY2(!r.path.endsWith("/merge"), qPrintable(r.path));

    // ---- what opens in the view's place has the keyboard: Esc goes back to the list, then closes
    auto *pullsPanel = w->findChild<QQuickItem *>("pullsPanel");
    QTRY_VERIFY(!dialog->property("visible").toBool() && pullsPanel->property("detailed").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!pullsPanel->property("detailed").toBool());
    QVERIFY(pulls->property("opened").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!pulls->property("visible").toBool());

    // another view by its key
    auto *artifacts = w->findChild<QObject *>("artifactViewer");
    QMetaObject::invokeMethod(w, "inspect", Q_ARG(QVariant, "work"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QMetaObject::invokeMethod(w, "inspect", Q_ARG(QVariant, "artifacts"));
    QTRY_VERIFY(artifacts->property("opened").toBool() && !dialog->property("visible").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!artifacts->property("visible").toBool());

    // an approval, in Needs you
    QJsonObject c = work.cards[0].toObject();
    c["asks"] = QJsonArray{QJsonObject{{"id", "ib_push"}, {"kind", "approval"}, {"body", "Open a pull request"}, {"created", work.now}}};
    work.cards[0] = c;
    mw.backend.loadWork();
    QMetaObject::invokeMethod(w, "inspect", Q_ARG(QVariant, "work"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto answer = [&] { return rowsNamed(cardNamed(list, "Fix the coupon field on Safari"), "workAnswer").value(0); };
    QTRY_VERIFY(answer() && answer()->property("text").toString() == "Review");
    auto *inbox = w->findChild<QObject *>("inbox");
    tap(w, answer());
    QTRY_VERIFY(inbox->property("opened").toBool() && !dialog->property("visible").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!inbox->property("visible").toBool());

    // ---- changes are read again soon while the view shows, later for the Overview alone, and
    // not while neither does
    auto moved = [&] { mw.backend.handleEvent(streamEvent(90, "work", "", {{"project", mw.pid}})); };
    QTRY_VERIFY(w->findChild<QQuickItem *>("overviewPanel")->isVisible());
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

    // another project's request, from the Dashboard: its chat opens under the preview, and its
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
    QCOMPARE(w->property("view").toString(), QString("chat"));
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

// A server without Work cards is asked for none, and the Overview keeps its old sections.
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
    mw.backend.loadWork();
    auto *panel = w->findChild<QQuickItem *>("overviewPanel");
    QTRY_VERIFY(!rowsNamed(panel, "overviewAgentRow").isEmpty());
    QVERIFY(!named(panel, "overviewWork") || !named(panel, "overviewWork")->isVisible());
    QTest::qWait(200);
    for (const auto &r : mw.host.log)
        QVERIFY2(!r.path.contains("/work"), qPrintable(r.path));
}
