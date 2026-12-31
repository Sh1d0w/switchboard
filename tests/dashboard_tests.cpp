#include "switchboard_tests.h"

// The app opens on the Dashboard. Opening the last project and its main chat at start
// doesn't leave it, and neither does the project's data refreshing; picking a chat or
// switching projects does.
void SwitchboardTests::appOpensOnTheDashboard() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    mw.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/projects")
            out = R"([{"id":"pa","name":"Demo","created":2},{"id":"pb","name":"Website","created":1}])";
        else if (r.method == "POST" && r.path == "/projects/pa/main")
            out = R"({"id":"ma","project_id":"pa","kind":"orchestrator","created":1})";
        else if (r.method == "POST" && r.path == "/projects/pb/main")
            out = R"({"id":"mb","project_id":"pb","kind":"orchestrator","created":1})";
        else if (r.path.startsWith("/projects/") || r.path.startsWith("/threads/"))
            out = r.path.endsWith("/events") || r.path.endsWith("/pulls") || r.path.endsWith("/artifacts") ? "[]" : "{}";
        else
            out = "[]";
        return true;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine, true);
    QVERIFY(w);
    Backend &b = mw.backend;
    b.m_baseChecked = true;
    b.refresh(); // as at start: the newest project, then its main chat, open by themselves
    QTRY_COMPARE(b.m_threadId, QString("ma"));
    QTest::qWait(50);
    QCOMPARE(w->property("view").toString(), QString("dashboard"));
    emit b.projectChanged(); // the project's data refreshing
    QCOMPARE(w->property("view").toString(), QString("dashboard"));
    b.selectThread("ma"); // the user picks the chat: it shows
    QCOMPARE(w->property("view").toString(), QString("chat"));
    w->setProperty("view", "dashboard");
    b.selectProject("pb"); // another project: its chat shows
    QCOMPARE(w->property("view").toString(), QString("chat"));
    QTRY_COMPARE(b.m_threadId, QString("mb"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The laid-out item with this objectName, the largest when there are several.
QQuickItem *SwitchboardTests::shownItem(QQuickWindow *win, const QString &name) {
    QQuickItem *best = nullptr;
    std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (c->objectName() == name && c->width() > 0 && c->height() > 0 &&
                (!best || c->width() * c->height() > best->width() * best->height()))
                best = c;
            walk(c);
        }
    };
    walk(win->contentItem());
    return best;
}

QQuickItem *SwitchboardTests::dashCard(QQuickWindow *w, const QString &name) {
    for (QQuickItem *p : itemsNamed(w->contentItem(), "dashProject"))
        if (p->isVisible() && p->property("name").toString() == name) return p;
    return nullptr;
}

void SwitchboardTests::openNeeds(QQuickWindow *w, const QString &id) { QMetaObject::invokeMethod(w, "openNeeds", Q_ARG(QVariant, id)); }

// (the laid-out button with this objectName on the row that shows this title: rows share their
//  buttons' objectNames, and a read item changes group, so the title anchors the row. The hover
//  buttons are visible only on hover — as in shownItem, size is what counts here)
QQuickItem *SwitchboardTests::buttonOnRow(QQuickWindow *win, const QString &title, const QString &btnName) {
    QList<QQuickItem *> btns, txts;
    std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (c->width() > 0 && c->height() > 0) {
                if (c->objectName() == btnName)
                    btns << c;
                if (c->inherits("QQuickText") && c->property("text").toString() == title)
                    txts << c;
            }
            walk(c);
        }
    };
    walk(win->contentItem());
    for (QQuickItem *b : btns) {
        QQuickItem *loader = nullptr; // (each row's Loader is its boundary: no other row is inside it)
        for (QQuickItem *p = b->parentItem(); p; p = p->parentItem())
            if (QLatin1String(p->metaObject()->className()) == QLatin1String("QQuickLoader")) {
                loader = p;
                break;
            }
        if (!loader)
            continue;
        for (QQuickItem *t : txts)
            for (QQuickItem *p = t->parentItem(); p; p = p->parentItem())
                if (p == loader)
                    return b;
    }
    return nullptr;
}

// (wait until the item's on-screen place stops changing: the list re-lays out a moment after a
//  row changes shape, and a place read once is not safe to click)
bool SwitchboardTests::stillHeld(QQuickItem *it) {
    QPoint last(-1, -1), now;
    for (int i = 0; i < 30; ++i) {
        QTest::qWait(100);
        now = it->mapToScene(QPointF(0, 0)).toPoint();
        if (now == last)
            return true;
        last = now;
    }
    return false;
}

// The Dashboard's Server card: what waits on the server itself (another Owner device's change,
// counted down; a tool's sign-in, once however many projects use it; a machine's notice) shows
// there, only while there is something, and a row opens where it's settled.
void SwitchboardTests::dashboardServerCard() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QMetaObject::invokeMethod(w, "openDashboard");
    QQuickItem *page = w->findChild<QQuickItem *>("dashboardPage"), *card = w->findChild<QQuickItem *>("dashServer");
    QVERIFY(page && card);
    QTRY_VERIFY(page->isVisible());
    QVERIFY(!card->isVisible());
    const auto signIn = [&](const char *id, const QString &project) {
        return QVariantMap{{"id", id}, {"kind", "mcp_auth"}, {"project_id", project}, {"thread_id", ""}, {"created", now - 60000},
                           {"body", R"({"server_id":"ms_jira","server_name":"Jira"})"}};
    };
    b.m_inbox = {QVariantMap{{"id", "ib_q"}, {"kind", "question"}, {"project_id", mw.pid}, {"thread_id", "h1"}, {"created", now - 120000},
                             {"body", "Should coupon codes ignore case?"}},
                 signIn("ib_s1", mw.pid), signIn("ib_s2", "pj_other"),
                 QVariantMap{{"id", "ib_m"}, {"kind", "resource"}, {"project_id", ""}, {"thread_id", ""}, {"created", now - 60000},
                             {"body", R"({"machine_id":"m1","cause":"limit","title":"Agents wait for a browser on nas","text":"It runs 2 at once, and both are busy"})"}},
                 QVariantMap{{"id", "ib_t"}, {"kind", "resource"}, {"project_id", ""}, {"thread_id", ""}, {"created", now - 60000},
                             {"body", R"({"machine_id":"m1","cause":"token","title":"Someone else may hold the token of studio","text":"Rotate it"})"}}};
    b.m_secDevices = {QVariantMap{{"id", "dev_p"}, {"name", "Pixel 9"}}};
    b.m_approvals = {QVariantMap{{"id", "cf_1"}, {"device_id", "dev_p"}, {"method", "POST"}, {"path", "/api/v1/machines"}, {"purpose", "Add the machine nas"},
                                 {"expires_at", now + b.clockOffset() + 252000}}};
    b.m_approvalsLater = {"cf_1"}; // (the dialog that pops up for it was put off)
    emit b.inboxChanged();
    emit b.approvalsChanged();
    QTRY_VERIFY(card->isVisible());
    const QString t = textsIn(card);
    for (const char *x : {"Server", "Pixel 9 asks: “Add the machine nas”", "left to approve or deny", "Review", "Jira needs you to sign in again", "Sign in", "Someone else may hold the token of studio"})
        QVERIFY2(t.contains(x), qPrintable(QString("missing: %1 in %2").arg(x, t)));
    QVERIFY(!textsIn(page).contains("Agents wait for a browser")); // (a machine's notice shows with the machine, and isn't counted)
    QCOMPARE(itemsNamed(card, "dashServerRow").size(), 3);
    QCOMPARE(page->property("needCount").toInt(), 4);
    QQuickItem *entry = w->findChild<QQuickItem *>("dashboardEntry");
    QCOMPARE(entry->property("needs").toInt(), 4);
    b.m_inbox.append(QVariantMap{{"id", "ib_q2"}, {"kind", "question"}, {"project_id", mw.pid}, {"thread_id", "h1"}, {"created", now - 90000}, {"body", "And in emails?"}});
    emit b.inboxChanged(); // (the same chat's second question: one more everywhere)
    QTRY_COMPARE(page->property("needCount").toInt(), 5);
    QCOMPARE(entry->property("needs").toInt(), 5);
    QCOMPARE(w->findChild<QQuickItem *>("showSidebar")->property("tip").toString(), QString("Show the sidebar: 5 waiting for you"));
    const auto left = [&] { return QRegularExpression("4:\\d\\d").match(textsIn(card)).captured(); };
    const QString first = left();
    QVERIFY(!first.isEmpty());
    QTRY_VERIFY2(left() < first, "it counts down");
    mw.shot(w, "dash-server");

    QSignalSpy review(&b, &Backend::approvalReview), settings(&b, &Backend::settingsRequested), machine(&b, &Backend::machineRequested);
    const auto tap = [&](int row) { QMetaObject::invokeMethod(itemsNamed(card, "dashServerRow").at(row), "tapped"); };
    tap(1);
    QCOMPARE(settings.size(), 1);
    tap(2);
    QCOMPARE(settings.size(), 2);
    tap(0);
    QCOMPARE(review.size(), 1);
    emit mw.notifier->openItem(b.m_inbox.at(3).toMap()); // (a machine's notice opens that machine, not Needs you)
    QTRY_COMPARE(machine.size(), 1);
    QCOMPARE(machine.at(0).at(0).toString(), QString("m1"));
    QCOMPARE(page->property("mode").toString(), QString("all"));

    b.m_approvals.clear();
    b.m_inbox = {b.m_inbox.first()};
    emit b.approvalsChanged();
    emit b.inboxChanged();
    QTRY_VERIFY(!card->isVisible());
}

// A card per project in the server's order: at most three pieces of work and how many more, a
// failed read said on its card, a quiet project as a line. What waits is answered in place, or
// opens in full (an approval always does); a row opens its place.
void SwitchboardTests::dashboardShowsEachProjectsWork() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    DashSeed seed;
    seed.apply(mw);
    Backend &b = mw.backend;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QQuickItem *page = w->findChild<QQuickItem *>("dashboardPage"), *chat = w->findChild<QQuickItem *>("chatPane");
    QTRY_VERIFY(page->isVisible() && !chat->isVisible());
    QTRY_COMPARE(itemsNamed(page, "dashProject").size(), 5);
    QStringList names;
    for (QQuickItem *p : itemsNamed(page, "dashProject")) names << p->property("name").toString();
    QCOMPARE(names, QStringList({"Storefront", "Website", "Payments API", "Mobile app", "Handbook"}));
    QTRY_VERIFY(textsIn(page).contains("$11.84 today"));
    const auto has = [&](const char *card, std::initializer_list<const char *> words) {
        const QString t = textsIn(dashCard(w, card));
        for (const char *x : words)
            if (!t.contains(QString::fromUtf8(x))) { qWarning() << card << "lacks" << x << "in" << t; return false; }
        return true;
    };
    // (a row is made before it has its width, and says only "Review" while it's narrow)
    QTRY_VERIFY(textsIn(dashCard(w, "Website")).contains("Review and merge"));
    QVERIFY(has("Storefront", {"Should coupon codes ignore upper and lower case?", "Fix the login form", "Ignore case", "Exact match", "Something else…", "Write the release notes", "Review",
                               "Move the cart to the new API", "3 of 7", "4 more"}));
    QVERIFY(has("Website", {"Staging deploy failed", "Read", "Faster checkout", "Checkout answers in 240 ms instead of 1.8 s", "Review and merge"}));
    QVERIFY(has("Payments API", {"Nightly dependency audit", "The registry didn't answer"}));
    QVERIFY(has("Mobile app", {"Its work couldn't be read: its data is damaged", "Try again"}));
    QVERIFY(has("Handbook", {"Nothing since"}));
    QCOMPARE(int(dashCard(w, "Handbook")->height()), 40);
    // the urgent alert is its project's row, so not said again in the feed
    QQuickItem *feed = w->findChild<QQuickItem *>("dashFeed");
    QTRY_VERIFY(textsIn(feed).contains("This morning"));
    QVERIFY(!textsIn(feed).contains("Staging deploy failed"));
    mw.shot(w, "dashboard");

    // ---- a stream of changes remakes no row: the one under the pointer keeps its light
    QList<QPointer<QQuickItem>> kept;
    for (QQuickItem *r : itemsNamed(page, "dashRow")) kept << r;
    QQuickItem *cart = nullptr;
    for (QQuickItem *r : itemsNamed(page, "dashRow")) {
        QCOMPARE(readOnce(r), QString());
        if (textsIn(r).contains("Move the cart")) cart = r;
    }
    QVERIFY(cart);
    QTest::mouseMove(w, middleOf(cart) - QPoint(0, 3));
    QTest::mouseMove(w, middleOf(cart));
    QTRY_VERIFY(cart->property("lit").toBool());
    QSignalSpy flicker(cart, SIGNAL(litChanged()));
    for (int i = 0; i < 6; ++i) {
        QJsonObject p = seed.projects[0].toObject();
        QJsonArray rows = p["rows"].toArray();
        QJsonObject r = rows[2].toObject();
        r["steps"] = QJsonObject{{"done", i + 1}, {"total", 7}, {"now", QString("Step %1").arg(i)}};
        rows[2] = r;
        p["rows"] = rows;
        seed.projects[0] = p;
        b.loadWorkAll();
        QTRY_VERIFY(textsIn(cart).contains(QString("%1 of 7").arg(i + 1)));
    }
    QCOMPARE(flicker.count(), 0);
    for (const auto &r : std::as_const(kept)) QVERIFY2(r, "a row that stayed was remade");

    // ---- a pick answers in place; until the row goes, a second click reaches nothing
    QQuickItem *pick = nullptr;
    for (QQuickItem *p : itemsNamed(page, "workPick")) if (textsIn(p).contains("Ignore case")) pick = p;
    QVERIFY(pick);
    QTest::mouseClick(w, Qt::LeftButton, {}, middleOf(pick));
    QTRY_COMPARE(mw.host.count("POST", "/inbox/ib_q/answer"), 1);
    QVERIFY(w->findChild<QQuickItem *>("dashSettle")->isVisible());
    QTRY_VERIFY(!w->findChild<QQuickItem *>("dashSettle")->isVisible());
    QVERIFY(page->isVisible());

    // ---- an approval is never answered from its row: it opens in full, marked, its change shown
    QQuickItem *review = nullptr;
    for (QQuickItem *p : itemsNamed(page, "workAnswer")) if (p->isVisible() && p->property("text") == "Review") review = p;
    QVERIFY(review);
    QTest::mouseClick(w, Qt::LeftButton, {}, middleOf(review));
    QTRY_COMPARE(page->property("mode").toString(), QString("needs"));
    QQuickItem *needs = w->findChild<QQuickItem *>("needsYou");
    QTRY_VERIFY(needs->isVisible());
    QCOMPARE(needs->property("markId").toString(), QString("ib_p"));
    QCOMPARE(mw.host.count("POST", "/inbox/ib_p/answer"), 0);
    QTRY_VERIFY(textsIn(needs).contains("sb/release-notes"));
    QTRY_COMPARE(itemsNamed(needs, "inboxStagedDiff").size(), 1); // (the answered question is gone)
    QTRY_VERIFY(itemsNamed(needs, "inboxStagedDiff").first()->isVisible()); // (the change itself, without another click)
    mw.shot(w, "dashboard-needs-approval");
    page->setProperty("mode", "all");

    // ---- "Something else…" writes the answer here
    const auto inWords = [&]() -> QQuickItem * {
        for (QQuickItem *p : itemsNamed(page, "workAnswer")) if (p->isVisible() && p->property("text").toString() == QString::fromUtf8("Something else…")) return p;
        return nullptr;
    };
    QVERIFY(!inWords()); // (answered above)
    b.loadWorkAll(); // (this server still has it: its word, read after the answer)
    QTRY_VERIFY(inWords());
    QQuickItem *other = inWords();
    QTest::mouseClick(w, Qt::LeftButton, {}, middleOf(other));
    QTRY_VERIFY(!itemsNamed(page, "workAskWhole").isEmpty());
    for (const char c : QByteArray("trim")) QTest::keyClick(w, c); // (the field has the keyboard)
    QTRY_COMPARE(w->activeFocusItem()->property("text").toString(), QString("trim"));
    mw.shot(w, "dashboard-answer-in-words");

    // ---- an alert is read in place, then marked read: the row goes with the server's answer
    QQuickItem *read = itemsNamed(dashCard(w, "Website"), "dashRead").value(0);
    QVERIFY(stillHeld(read));
    QTest::mouseClick(w, Qt::LeftButton, {}, middleOf(read));
    QTRY_VERIFY(itemsNamed(dashCard(w, "Website"), "dashAlertBody").value(0)->isVisible());
    QVERIFY(itemsNamed(dashCard(w, "Website"), "dashAlertBody").value(0)->property("text").toString().contains("no space left"));
    mw.shot(w, "dashboard-alert-read");
    QCOMPARE(read->property("text").toString(), QString("Mark read"));
    QTest::mouseClick(w, Qt::LeftButton, {}, middleOf(read));
    QTRY_COMPARE(mw.patchedFeed.value("id").toString(), QString("fi_urgent"));
    QVERIFY(mw.patchedFeed.value("read").toBool());

    // ---- where rows lead
    const auto tapRow = [&](const char *card, const char *words) {
        for (QQuickItem *r : itemsNamed(dashCard(w, card), "dashRow"))
            if (textsIn(r).contains(words)) { QMetaObject::invokeMethod(r, "tapped"); return true; }
        return false;
    };
    QSignalSpy automation(&b, &Backend::automationRequested);
    QVERIFY(tapRow("Payments API", "Nightly"));
    QTRY_COMPARE(automation.size(), 1);
    QObject *automations = w->findChild<QObject *>("automations");
    QTRY_VERIFY(automations->property("opened").toBool());
    QMetaObject::invokeMethod(automations, "close");
    QTRY_VERIFY(!automations->property("visible").toBool());
    QVERIFY(tapRow("Storefront", "Move the cart"));
    QTRY_VERIFY(!page->isVisible() && chat->isVisible());
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QTRY_VERIFY(page->isVisible());
    QMetaObject::invokeMethod(itemsNamed(dashCard(w, "Handbook"), "dashProjectHead").value(0), "tapped");
    QTRY_COMPARE(b.projectId(), QString("pj_docs"));
    QTRY_VERIFY(!page->isVisible());

    // Esc goes back to the chat, and the composer takes the keyboard
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QTRY_VERIFY(page->isVisible());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!page->isVisible());
    QTRY_COMPARE(w->activeFocusItem() ? w->activeFocusItem()->objectName() : QString(), QString("composerInput"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Needs you holds everything that waits, in full; its number is the sidebar's; a notification
// opens it at its item and Esc goes back to where the user was.
void SwitchboardTests::dashboardNeedsYou() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    DashSeed seed;
    seed.apply(mw);
    Backend &b = mw.backend;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    QQuickItem *page = w->findChild<QQuickItem *>("dashboardPage"), *needs = w->findChild<QQuickItem *>("needsYou"), *entry = w->findChild<QQuickItem *>("dashboardEntry");
    QMetaObject::invokeMethod(w->findChild<QObject *>("chatSwitcher"), "open");
    emit mw.notifier->openItem(b.m_inbox.at(1).toMap()); // (over a window: it closes)
    QTRY_VERIFY(needs->isVisible());
    QTRY_VERIFY(!w->findChild<QObject *>("chatSwitcher")->property("visible").toBool());
    QCOMPARE(needs->property("markId").toString(), QString("ib_p"));
    QCOMPARE(itemsNamed(needs, "inboxCard").size(), 2);
    QTRY_VERIFY(textsIn(page).contains("Needs you 2"));
    QCOMPARE(entry->property("needs").toInt(), 2);
    QVERIFY(itemsNamed(page, "dashProject").value(0) == nullptr || !itemsNamed(page, "dashProject").first()->isVisible());
    b.m_inbox.append(QVariantMap{{"id", "ib_q2"}, {"kind", "question"}, {"project_id", mw.pid}, {"thread_id", "h1"}, {"created", seed.now}, {"body", "And in emails?"}});
    emit b.inboxChanged();
    QTRY_COMPARE(itemsNamed(needs, "inboxCard").size(), 3);
    QTRY_VERIFY(textsIn(page).contains("Needs you 3"));
    QCOMPARE(entry->property("needs").toInt(), 3);
    QCOMPARE(w->findChild<QQuickItem *>("showSidebar")->property("tip").toString(), QString("Show the sidebar: 3 waiting for you"));
    mw.shot(w, "dashboard-needs");
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!page->isVisible());
    QCOMPARE(b.threadId(), QString("main"));
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier); // (opened anew: All)
    QTRY_COMPARE(page->property("mode").toString(), QString("all"));
    // from a card's Review, Esc goes back to the cards first
    QMetaObject::invokeMethod(page, "openNeeds", Q_ARG(QVariant, "ib_p"));
    QTRY_VERIFY(needs->isVisible());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_COMPARE(page->property("mode").toString(), QString("all"));
    QVERIFY(page->isVisible());
    b.m_inbox.clear();
    emit b.inboxChanged();
    QMetaObject::invokeMethod(page, "openNeeds", Q_ARG(QVariant, ""));
    QTRY_VERIFY(textsIn(needs).contains("Nothing is waiting for you."));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// An answer shows on its card from the click, goes once, and the server's word settles it: the
// card doesn't wait for the inbox's next read, and a read sent before doesn't bring it back. A
// refused one gives the card back.
void SwitchboardTests::answersSettleTheirCards() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    DashSeed seed;
    seed.apply(mw);
    Backend &b = mw.backend;
    QVariantList open = b.m_inbox; // the server's
    int refuse = 0;
    mw.custom = [&, before = mw.custom](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/inbox") {
            body = QJsonDocument(QJsonArray::fromVariantList(open)).toJson();
        } else if (r.path.startsWith("/inbox/") && r.path.endsWith("/answer")) {
            const QString id = r.path.section('/', 2, 2);
            status = refuse ? refuse : 200;
            body = refuse ? R"({"error":"the database is locked"})" : R"({"ok":true})";
            if (!refuse)
                open.removeIf([&](const QVariant &i) { return i.toMap().value("id") == id; });
        } else {
            return before(r, status, body);
        }
        return true;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    QQuickItem *page = w->findChild<QQuickItem *>("dashboardPage"), *needs = w->findChild<QQuickItem *>("needsYou");
    QMetaObject::invokeMethod(w, "openNeeds", Q_ARG(QVariant, "ib_p"));
    QTRY_VERIFY(needs->isVisible());
    const auto card = [&](const QString &id) -> QQuickItem * {
        for (QQuickItem *c : itemsNamed(needs, "inboxCard"))
            if (c->property("modelData").toMap().value("id") == id) return c;
        return nullptr;
    };
    const auto button = [&](const QString &id, const QString &answer) -> QQuickItem * {
        QQuickItem *found = nullptr;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
            if (i->isVisible() && i->property("answer").toString() == answer && i->property("itemId").toString() == id) found = i;
            for (QQuickItem *k : i->childItems()) walk(k);
        };
        if (QQuickItem *c = card(id)) walk(c);
        return found;
    };
    const QString post = "/inbox/ib_p/answer";
    QTRY_VERIFY(button("ib_p", "approve"));
    QTRY_VERIFY(b.m_workAll.value("projects").toList().size() > 0);
    QTRY_VERIFY(!b.m_loads["/inbox"].busy);
    QTRY_VERIFY(!b.m_workAllLoading);
    mw.host.held = [](const MockGitHost::Req &r) { return r.path.startsWith("/inbox") || r.path == "/work"; };

    b.loadInbox(); // (on its way before the answer: it still has the item)
    b.loadWorkAll();
    QTRY_COMPARE(mw.host.holding("GET", "/inbox"), 1);
    QTRY_COMPARE(mw.host.holding("GET", "/work"), 1);
    QMetaObject::invokeMethod(button("ib_p", "approve"), "clicked");
    QVERIFY(button("ib_p", "approve")->property("busy").toBool()); // at once
    QVERIFY(!button("ib_p", "deny")->isEnabled());
    b.answer("ib_p", "approve");
    b.answer("ib_p", "deny");
    QTRY_COMPARE(mw.host.holding("POST", post), 1);
    QVERIFY(button("ib_p", "approve")->property("busy").toBool());
    mw.host.release("POST", post);
    QTRY_VERIFY(!card("ib_p")); // (both reads still out)
    QVERIFY(card("ib_q"));
    QVERIFY(b.answering().isEmpty());
    const auto asks = [&] { return QJsonDocument::fromVariant(b.workAll()).toJson().contains("\"ib_p\""); };
    QVERIFY(!asks());
    QCOMPARE(mw.host.count("POST", post), 1);

    QSignalSpy read(&b, &Backend::inboxChanged), work(&b, &Backend::workAllChanged);
    mw.host.release("GET", "/inbox");
    mw.host.release("GET", "/work");
    QTRY_VERIFY(read.count() > 0 && work.count() > 0);
    QVERIFY(!card("ib_p"));
    QVERIFY(!asks());
    mw.host.held = nullptr;
    for (const char *path : {"/inbox", "/work"}) mw.host.release("GET", path);
    QTRY_VERIFY(!b.m_loads["/inbox"].busy);
    QCOMPARE(itemsNamed(needs, "inboxCard").size(), 1);

    // refused: said, and answerable again
    refuse = 500;
    QSignalSpy toasts(&b, &Backend::toast);
    b.answer("ib_q", "Ignore case");
    QCOMPARE(b.answering().value("ib_q").toString(), QString("Ignore case"));
    QTRY_COMPARE(toasts.count(), 1);
    QCOMPARE(toasts[0][0].toString(), QString("Not answered: the database is locked"));
    QVERIFY(b.answering().isEmpty());
    QVERIFY(card("ib_q"));
    refuse = 0;
    b.answer("ib_q", "Ignore case");
    QTRY_VERIFY(!card("ib_q"));
    QCOMPARE(mw.host.count("POST", "/inbox/ib_q/answer"), 2);

    // answered elsewhere: the event settles it
    b.m_inbox = {QVariantMap{{"id", "ib_e"}, {"kind", "question"}, {"project_id", mw.pid}, {"thread_id", "h1"}, {"body", "And in emails?"}}};
    emit b.inboxChanged();
    QTRY_VERIFY(card("ib_e"));
    mw.host.held = [](const MockGitHost::Req &r) { return r.path == "/inbox"; };
    b.handleEvent(streamEvent(70, "answer", "h1", {{"id", "ib_e"}, {"text", "Yes"}}));
    QTRY_VERIFY(!card("ib_e"));

    // the event came, the request failed: it was answered, nothing to say
    b.m_inbox = {QVariantMap{{"id", "ib_l"}, {"kind", "question"}, {"project_id", mw.pid}, {"thread_id", "h1"}, {"body", "And in names?"}}};
    emit b.inboxChanged();
    QTRY_VERIFY(card("ib_l"));
    mw.host.held = [](const MockGitHost::Req &r) { return r.path.startsWith("/inbox"); };
    refuse = 500;
    b.answer("ib_l", "Yes");
    QTRY_COMPARE(mw.host.holding("POST", "/inbox/ib_l/answer"), 1);
    b.handleEvent(streamEvent(71, "answer", "h1", {{"id", "ib_l"}, {"text", "Yes"}}));
    QTRY_VERIFY(!card("ib_l"));
    mw.host.release("POST", "/inbox/ib_l/answer");
    QTRY_VERIFY(b.answering().isEmpty());
    QCOMPARE(toasts.count(), 1); // (the refusal's, above)
    QVERIFY(page->isVisible());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The first read: cards of the same shape until it lands, what went wrong with a retry when it
// doesn't, and what was read before stays under a later failure.
void SwitchboardTests::dashboardFirstReadAndFailures() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    DashSeed seed;
    seed.apply(mw);
    seed.status = 500;
    mw.host.getDelayMs = 200;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine, true);
    QVERIFY(w);
    QQuickItem *page = w->findChild<QQuickItem *>("dashboardPage"), *error = w->findChild<QQuickItem *>("dashError");
    QTRY_COMPARE(itemsNamed(page, "dashSkeleton").size(), 3);
    QTRY_VERIFY(error->isVisible());
    QVERIFY(textsIn(error).contains("the database is locked"));
    QCOMPARE(itemsNamed(page, "dashSkeleton").size(), 0);
    QVERIFY(!dashCard(w, "Storefront"));
    seed.status = 200;
    QMetaObject::invokeMethod(w->findChild<QQuickItem *>("dashRetry"), "clicked");
    QTRY_VERIFY(dashCard(w, "Storefront"));
    QVERIFY(!error->isVisible());
    seed.status = 500;
    mw.backend.loadWorkAll();
    QTRY_VERIFY(error->isVisible());
    QVERIFY(dashCard(w, "Storefront"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Changes are read again soon and once for a burst while the page shows: one project's alone;
// two or more in one read; nothing while nobody looks, then the whole as it shows again.
void SwitchboardTests::workAllFollowsTheEvents() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    DashSeed seed;
    seed.apply(mw);
    Backend &b = mw.backend;
    const auto moved = [&](const QString &pid) { b.handleEvent(streamEvent(90, "work", "", {{"project", pid}})); };
    b.setProperty("workAllReadAfter", 50);
    QTRY_VERIFY(b.workAllLoaded());
    QCOMPARE(seed.asked, QStringList{""});
    for (int i = 0; i < 10; ++i) moved("pj_two");
    QTRY_COMPARE(seed.reads, 2);
    QCOMPARE(seed.asked.last(), QString("pj_two"));
    seed.set("pj_docs", {DashSeed::row("agent", "d1", "needs", "Rewrite the intro", "", seed.now)});
    moved("pj_docs");
    QTRY_COMPARE(b.workAll().value("projects").toList().size(), 5);
    QTRY_VERIFY(b.workAll().value("projects").toList().at(1).toMap().value("project_id") == "pj_docs"); // (as the server sorts: after the one that is also being worked on)
    moved("pj_two");
    moved("pj_api");
    QTRY_COMPARE(seed.reads, 4);
    QCOMPARE(seed.asked.last(), QString());
    b.setProperty("workAllReadAfter", -1);
    moved("pj_two");
    QVERIFY(!b.m_workAllTimer.isActive());
    b.setProperty("workAllReadAfter", 50);
    QTRY_COMPARE(seed.reads, 5);
    QCOMPARE(seed.asked.last(), QString());
    // a read that fails keeps what there was
    seed.status = 500;
    moved("pj_two");
    QTRY_COMPARE(b.workAllError(), QString("the database is locked"));
    QCOMPARE(b.workAll().value("projects").toList().size(), 5);
    // and it is read again by itself, sooner when something changes
    QVERIFY(b.m_workAllTimer.isActive() && b.m_workAllRetryMs == 10000);
    b.m_workAllRetryMs = 20;
    moved("pj_two");
    QTRY_VERIFY(b.m_workAllRetryMs > 40);
    seed.status = 200;
    QTRY_VERIFY(b.workAllError().isEmpty());
    QCOMPARE(b.m_workAllRetryMs, 5000);
}

// By need, by being worked on, by the latest activity, then by id: the same after a whole read, one project's read and an older server's order.
void SwitchboardTests::workAllKeepsItsOrder() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    DashSeed seed;
    seed.apply(mw);
    Backend &b = mw.backend;
    const auto row = [](const char *group) { return QJsonArray{DashSeed::row("agent", group, group, group, "", 1)}; };
    const QJsonArray sorted{DashSeed::project("asks", row("needs"), 10), DashSeed::project("works-new", row("working"), 30), DashSeed::project("works-a", row("working"), 20),
                            DashSeed::project("works-b", row("working"), 20), DashSeed::project("result", row("new"), 90), DashSeed::project("merge", row("ready"), 80), DashSeed::project("quiet", {}, 70)};
    const QStringList want{"asks", "works-new", "works-a", "works-b", "result", "merge", "quiet"};
    const auto order = [&] {
        QStringList out;
        for (const QVariant &p : b.workAll().value("projects").toList()) out << p.toMap().value("project_id").toString();
        return out;
    };
    b.setProperty("workAllReadAfter", 0);
    for (int shift = 0; shift < sorted.size(); ++shift) {
        seed.projects = {};
        for (int i = 0; i < sorted.size(); ++i) seed.projects.append(sorted[(i + shift) % sorted.size()]);
        const int reads = seed.reads;
        b.loadWorkAll();
        QTRY_VERIFY(seed.reads > reads && !b.m_workAllLoading);
        QCOMPARE(order(), want);
    }
    for (const char *id : {"works-b", "quiet", "asks", "works-a"}) {
        const int reads = seed.reads;
        b.handleEvent(streamEvent(90, "work", "", {{"project", id}}));
        QTRY_VERIFY(seed.reads > reads && !b.m_workAllLoading);
        QCOMPARE(seed.asked.last(), QString(id));
        QCOMPARE(order(), want);
    }
}

// A server without GET /work: the same shape from the chats, the inbox, the requests, the
// automations and the feed the app holds, and it follows them.
void SwitchboardTests::workAllOnAnOlderServer() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    DashSeed seed;
    seed.apply(mw);
    Backend &b = mw.backend;
    b.m_server.remove("work_all");
    b.m_projectsLoaded = true;
    for (const char *id : {"h1", "h2"}) {
        QVariantMap t = b.m_threads.value(id).toMap();
        t["updated"] = seed.now;
        t["status"] = id == QLatin1String("h2") ? "running" : "idle";
        b.m_threads.insert(id, t);
    }
    b.m_threads.insert("h9", QVariantMap{{"id", "h9"}, {"project_id", mw.pid}, {"parent_id", "h2"}, {"kind", "sub"}, {"title", "Under it"}, {"status", "running"}, {"created", 1}}); // (h2's own agent: its row says so)
    b.m_threads.insert("solo", QVariantMap{{"id", "solo"}, {"project_id", "pj_api"}, {"parent_id", ""}, {"kind", "chat"}, {"title", "Look at the refund flow"}, {"status", "running"}, {"created", 1}, {"updated", seed.now}});
    b.m_inbox = {b.m_inbox.first(), QVariantMap{{"id", "ib_s"}, {"kind", "mcp_auth"}, {"project_id", mw.pid}, {"body", R"({"server_id":"ms_jira","server_name":"Jira"})"}}};
    b.m_feed = QJsonArray{seed.feed[0]}.toVariantList();
    const auto before = mw.custom;
    QStringList pullReads;
    mw.custom = [&, before](const MockGitHost::Req &r, int &st, QByteArray &body) {
        if (r.path.endsWith("/pulls"))
            pullReads << r.path.section('/', 2, 2);
        if (r.path == "/projects/pj_two/pulls") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"repo", "website"}, {"number", 41}, {"title", "Faster checkout"}, {"state", "open"}, {"draft", false}, {"checks", "passing"}, {"updated", seed.now}},
                                            QJsonObject{{"repo", "website"}, {"number", 42}, {"title", "A draft"}, {"state", "open"}, {"draft", true}, {"checks", "passing"}},
                                            QJsonObject{{"repo", "website"}, {"number", 43}, {"title", "Red"}, {"state", "open"}, {"draft", false}, {"checks", "failing"}}}).toJson();
            return true;
        }
        return before(r, st, body);
    };
    b.setProperty("workAllReadAfter", 0);
    const auto rows = [&](const QString &pid) {
        QStringList out;
        for (const QVariant &p : b.workAll().value("projects").toList())
            if (p.toMap().value("project_id") == pid)
                for (const QVariant &r : p.toMap().value("rows").toList())
                    out << r.toMap().value("kind").toString() + " " + r.toMap().value("group").toString() + " " + r.toMap().value("id").toString();
        return out;
    };
    QTRY_COMPARE(rows("pj_two"), QStringList({"alert needs fi_urgent", "pull ready website#41"}));
    QCOMPARE(rows(mw.pid), QStringList({"agent needs h1", "agent working h2"}));
    QTRY_COMPARE(rows("pj_api"), QStringList({"automation needs au_1", "chat working solo"}));
    QCOMPARE(rows("pj_docs"), QStringList());
    QCOMPARE(seed.reads, 0); // (never asked for what it doesn't have)
    b.m_inbox.removeFirst();
    pullReads.clear();
    emit b.inboxChanged();
    QTRY_COMPARE(rows(mw.pid), QStringList({"agent working h2"}));
    QCOMPARE(pullReads, QStringList());
    // a request moved: its project's are read, no other's
    QVariantMap pr = streamEvent(91, "pulls", "", {});
    pr["project_id"] = "pj_two";
    b.handleEvent(pr);
    QTRY_COMPARE(pullReads, QStringList{"pj_two"});
    // a deleted project's go
    b.m_projects.removeIf([](const QVariant &p) { return p.toMap().value("id") == "pj_two"; });
    emit b.projectsChanged();
    QTRY_VERIFY(!b.m_allPulls.contains("pj_two"));
    QCOMPARE(pullReads.size(), 1);
    // equal times: by id, in whatever order the chats are held
    const QVariantMap solo = b.m_threads.value("solo").toMap();
    const QStringList ids{"s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8"};
    for (const QString &id : ids) {
        QVariantMap t = solo;
        t["id"] = id;
        t["updated"] = seed.now + 60000;
        b.m_threads.insert(id, t);
    }
    const auto autos = std::exchange(b.m_automations, {});
    emit b.threadsChanged();
    QTRY_COMPARE(rows("pj_api"), QStringList({"chat working s1", "chat working s2", "chat working s3"}));
    for (const QString &id : ids) b.m_threads.remove(id);
    b.m_automations = autos;
    emit b.threadsChanged();
    QTRY_COMPARE(rows("pj_api"), QStringList({"automation needs au_1", "chat working solo"}));
    // many changes, one new list; nothing while the page isn't shown
    b.setProperty("workAllReadAfter", 50);
    QTRY_VERIFY(!b.m_workAllTimer.isActive());
    QSignalSpy composed(&b, &Backend::workAllChanged);
    for (int i = 1; i <= 10; ++i) {
        QVariantMap t = b.m_threads.value("solo").toMap();
        t["updated"] = seed.now + i;
        b.m_threads.insert("solo", t);
        emit b.threadsChanged();
    }
    QTRY_COMPARE(composed.size(), 1);
    b.setProperty("workAllReadAfter", -1);
    emit b.threadsChanged();
    QVERIFY(!b.m_workAllTimer.isActive());
}

// The server meters requests with no event: while the page stays open, a chat changing
// re-reads today's usage, so the tokens, cost and requests keep up with the chat counts
// beside them (they stood at the first read while Done today moved on).
void SwitchboardTests::dashboardUsageFollowsTheChats() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    qint64 tokens = 1000000;
    int reads = 0;
    mw.host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) {
        if (req.path.startsWith("/usage") && req.method == "GET") {
            ++reads;
            body = QJsonDocument(QJsonArray{QJsonObject{{"project_id", mw.pid}, {"model_id", "opus"}, {"input", tokens / 10}, {"output", tokens / 10},
                                                         {"cached", tokens * 8 / 10}, {"cache_write", 0}, {"tokens", tokens},
                                                         {"cost", tokens / 1e6}, {"requests", int(tokens / 10000)}}}).toJson();
            return true;
        }
        return false;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    QQuickItem *entry = w->findChild<QQuickItem *>("dashboardEntry");
    QVERIFY(entry);
    const QPoint at = entry->mapToScene(QPointF(entry->width() / 2, entry->height() / 2)).toPoint();
    QTest::mouseClick(w, Qt::LeftButton, {}, at);
    QQuickItem *page = w->findChild<QQuickItem *>("dashboardPage");
    QVERIFY(page);
    QTRY_VERIFY(page->isVisible());
    QTRY_COMPARE(page->property("todayTokens").toDouble(), 1e6);
    // a chat finishes after more requests were metered: the count and the tokens move together
    tokens = 2500000;
    QVariantMap t = b.m_threads.value("h1").toMap();
    t["status"] = "done";
    t["updated"] = QDateTime::currentMSecsSinceEpoch();
    b.m_threads.insert("h1", t);
    b.rebuildTree();
    QTRY_COMPARE(page->property("todayTokens").toDouble(), 2.5e6);
    qint64 stamp = QDateTime::currentMSecsSinceEpoch();
    const auto touch = [&](const QString &id) {
        QVariantMap c = b.m_threads.value(id).toMap();
        c["updated"] = ++stamp;
        b.m_threads.insert(id, c);
        b.rebuildTree();
    };
    // a burst of changes while agents stream reads once per interval, not once per change
    tokens = 3000000;
    int before = reads;
    for (int i = 0; i < 20; ++i)
        touch("h2");
    QTRY_COMPARE(page->property("todayTokens").toDouble(), 3e6);
    QTest::qWait(2000);
    QCOMPARE(reads - before, 1);
    // a rebuild that changes no chat (a project folded in the sidebar) reads nothing
    before = reads;
    b.rebuildTree();
    QTest::qWait(1800);
    QCOMPARE(reads, before);
    // hidden, the page reads nothing
    page->setVisible(false);
    touch("h2");
    QTest::qWait(1800);
    QCOMPARE(reads, before);
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    for (const QString &x : mw.warnings)
        QVERIFY2(!x.contains("DashboardPage.qml"), qPrintable(x));
}

// The dashboard's feed: one page of items (the alert band, pinned, then the days) in a column
// beside the cards, under them in a narrow window, gone when empty; the pin, read and dismiss
// actions PATCH the server and the toast's Undo puts a dismissed item back.
void SwitchboardTests::dashboardFeedColumn() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    auto item = [&](const char *id, const char *kind, const char *title, const char *source, qint64 updated, bool read, bool pinned) {
        return QVariantMap{{"id", id}, {"project_id", mw.pid}, {"thread_id", "h1"}, {"source", source}, {"kind", kind},
                           {"severity", kind == QLatin1String("alert") ? "urgent" : "info"}, {"title", title},
                           {"body", "The body in **markdown**."}, {"labels", QVariantList{"release"}}, {"read", read},
                           {"pinned", pinned}, {"dismissed", false}, {"rev", 1}, {"created", updated}, {"updated", updated}};
    };
    b.m_feed = {item("fi_1", "alert", "Staging deploy has failed", "Deploy watch", now - 3600000, false, false),
                item("fi_2", "digest", "Weekend digest", "Morning repo digest", now - 7200000, false, false),
                item("fi_3", "note", "Release checklist", "Release planner", now - 100000000, true, true),
                item("fi_4", "list", "Promo products", "Promo watch", now - 200000000, true, false)};
    b.m_feedLoaded = true;
    b.m_feedUnread = 2;
    b.m_server.insert("feed", true); // (what /whoami advertises: the card shows)
    QVariantMap alertRow = b.m_feed[0].toMap(); // (a body of its own: the read check watches it leave the row)
    alertRow["body"] = "Staging body text.";
    b.m_feed[0] = alertRow;
    QVariantMap pinnedRow = b.m_feed[2].toMap(); // (the pinned row's body: the undo arrow's round trip watches it)
    pinnedRow["body"] = "Checklist body text.";
    b.m_feed[2] = pinnedRow;
    int feedGets = 0;
    QHash<QString, QVariantMap> feedFull; // (the server's copy of every item, dismissed ones too)
    for (const auto &v : b.m_feed) {
        const QVariantMap m = v.toMap();
        feedFull.insert(m.value("id").toString(), m);
    }
    mw.host.custom = [&mw, &item, &feedGets, &feedFull](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path.startsWith("/usage") && r.method == "GET") { // (a day's usage, as the Today card reads it)
            body = QJsonDocument(QJsonArray{QJsonObject{{"project_id", mw.pid}, {"model_id", "opus"}, {"input", 1000},
                                                         {"output", 100}, {"cost", 1.25}, {"requests", 3}}}).toJson();
            return true;
        }
        if (r.path == "/whoami") { // (the server advertises the feed: the card shows)
            body = QByteArrayLiteral(R"({"version":"1.1.0","api":2,"api_min":1,"arch":"amd64","feed":true})");
            return true;
        }
        if (r.path.startsWith("/feed") && r.method == "GET") {
            ++feedGets;
            QJsonArray items;
            int unread = 0;
            if (!r.path.contains("before=")) { // (the page as it stands, its unread counted: a
                for (const auto &v : mw.backend.m_feed) { //  reply landing late repeats the state,
                    const QVariantMap m = v.toMap(); //  it never drops or falsifies it)
                    items.append(QJsonObject::fromVariantMap(m));
                    if (!m.value("read").toBool() && !m.value("dismissed").toBool())
                        ++unread;
                }
            }
            body = QJsonDocument(QJsonObject{{"items", items}, {"next", ""}, {"unread", unread}, {"open_alerts", 1}}).toJson();
            return true;
        }
        if (r.path.startsWith("/feed/") && r.method == "PATCH") { // (read/pinned/dismissed on the item asked)
            // (the server keeps the item and answers with all of it, even after the client's
            //  dismiss dropped it from its list: the Undo's row comes back with its text)
            const QString id = r.path.mid(6);
            QVariantMap m;
            for (const auto &v : mw.backend.m_feed) // (the page holds the latest, events included)
                if (v.toMap().value("id").toString() == id) {
                    m = v.toMap();
                    break;
                }
            if (m.isEmpty())
                m = feedFull.value(id); // (dismissed items left the page; the server still has them)
            if (m.isEmpty()) {
                status = 404;
                body = QByteArrayLiteral("{\"error\":\"no such feed item\"}");
                return true;
            }
            for (const char *k : {"read", "pinned", "dismissed"})
                if (r.body.contains(k))
                    m[k] = r.body.value(k).toBool();
            feedFull.insert(id, m);
            mw.patchedFeed = m;
            body = QJsonDocument(QJsonObject::fromVariantMap(m)).toJson();
            return true;
        }
        return false;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    QQuickItem *entry = w->findChild<QQuickItem *>("dashboardEntry");
    QVERIFY(entry);
    const QPoint at = entry->mapToScene(QPointF(entry->width() / 2, entry->height() / 2)).toPoint();
    QTest::mouseClick(w, Qt::LeftButton, {}, at);
    QQuickItem *page = w->findChild<QQuickItem *>("dashboardPage");
    QVERIFY(page);
    QTRY_VERIFY(page->isVisible());
    QQuickItem *feed = shownItem(w, "dashFeed");
    QVERIFY(feed);
    QTRY_VERIFY(page->property("feedBeside").toBool());
    QTRY_COMPARE(int(feed->width()), page->property("feedWidth").toInt());
    auto texts = [](QQuickWindow *win) {
        QStringList out;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems())
                if (c->isVisible()) {
                    if (c->inherits("QQuickText") || c->inherits("QQuickTextEdit"))
                        out << c->property("text").toString();
                    walk(c);
                }
        };
        walk(win->contentItem());
        return out.join("\n");
    };
    // (click the button the row with this title names: the list re-lays out a moment after a
    //  row changes shape, so the button is located again after hovering, and the click only
    //  goes where the row still is)
    auto clickOnRow = [&](const QString &title, const QString &name) {
        for (int attempt = 0; attempt < 4; ++attempt) {
            QQuickItem *b = buttonOnRow(w, title, name);
            if (!b || !stillHeld(b))
                continue;
            const QPoint at = b->mapToScene(QPointF(b->width() / 2, b->height() / 2)).toPoint();
            QTest::mouseMove(w, at);
            QTest::qWait(80);
            if (buttonOnRow(w, title, name) == b) {
                QTest::mouseClick(w, Qt::LeftButton, {}, at);
                return true;
            }
        }
        return false;
    };
    const QString t = texts(w);
    for (const char *s : {"Feed", "Needs a look", "Pinned", "Staging deploy has failed", "Weekend digest", "Release checklist",
                          "Promo products", "Read items go after 30 days", "Staging body text."})
        QVERIFY2(t.contains(s), qPrintable(QString("missing: %1\n%2").arg(s).arg(t)));

    // The checkmark is not dead: clicking it collapses the alert's row where it stands — its
    // body leaves the row, the card's count drops with it (the row is not a frozen copy of what
    // it loaded with).
    QVERIFY(clickOnRow(QStringLiteral("Staging deploy has failed"), QStringLiteral("feedRead")));
    QTRY_VERIFY(!texts(w).contains("Staging body text."));
    QTRY_COMPARE(mw.patchedFeed.value("id").toString(), QString("fi_1")); // (the click landed on the row it named)

    // (the page's own feed reloads — its refresh, and the stream's resync — land a moment after
    //  the first click; wait for the quiet, or a reply built before the push below drops it)
    int seen = -1, stable = 0;
    while (stable < 3) {
        QTest::qWait(200);
        stable = (feedGets == seen) ? stable + 1 : 0;
        seen = feedGets;
    }
    QTRY_VERIFY(texts(w).contains("1 new")); // (two were unread; the alert is read now)

    // a feed event (a chat's post, or a change made in another app) patches the card live, and
    // the count moves with it
    b.handleEvent(QVariantMap{{"type", "feed"}, {"project_id", mw.pid},
                              {"payload", QVariantMap{{"item", item("fi_live", "note", "A live note", "Live chat", now, false, false)}}}});
    w->requestUpdate();
    QTRY_VERIFY(texts(w).contains("A live note"));
    QTRY_VERIFY(texts(w).contains("2 new"));

    // the round trip on the pinned note: its row never changes group, so the click path — the
    // undo arrow expanding a collapsed row in place, the check collapsing it again — is tested on
    // a row whose place in the list does not move under the click
    QVERIFY(clickOnRow(QStringLiteral("Release checklist"), QStringLiteral("feedRead")));
    QTRY_VERIFY(texts(w).contains("Checklist body text.")); // (the undo arrow expanded the row in place)
    QTRY_COMPARE(mw.patchedFeed.value("id").toString(), QString("fi_3"));
    QTRY_VERIFY(texts(w).contains("3 new"));
    QVERIFY(clickOnRow(QStringLiteral("Release checklist"), QStringLiteral("feedRead")));
    QTRY_VERIFY(!texts(w).contains("Checklist body text.")); // (the check collapsed it again)
    QTRY_VERIFY(texts(w).contains("2 new"));

    // another app marking the alert unread expands its row in place, body and all
    QVariantMap unreadAgain;
    for (const auto &v : b.m_feed)
        if (v.toMap().value("id").toString() == "fi_1") {
            unreadAgain = v.toMap();
            unreadAgain["read"] = false;
            unreadAgain["rev"] = unreadAgain["rev"].toInt() + 1;
        }
    QVERIFY(!unreadAgain.isEmpty());
    b.handleEvent(QVariantMap{{"type", "feed"}, {"project_id", mw.pid}, {"payload", QVariantMap{{"item", unreadAgain}}}});
    w->requestUpdate();
    QTRY_VERIFY(texts(w).contains("Staging body text."));
    QTRY_VERIFY(texts(w).contains("3 new"));
    QTRY_VERIFY(texts(w).contains("A live note")); // (and nothing was dropped on the way)

    // pin the first unread item: the PATCH carries what the button says
    QVERIFY(clickOnRow(QStringLiteral("Staging deploy has failed"), QStringLiteral("feedPin")));
    QTRY_VERIFY(mw.patchedFeed.value("pinned").toBool());
    QTRY_COMPARE(mw.patchedFeed.value("id").toString(), QString("fi_1"));

    // dismiss it: a toast with Undo; the PATCH says dismissed
    QVERIFY(clickOnRow(QStringLiteral("Staging deploy has failed"), QStringLiteral("feedDismiss")));
    QTRY_VERIFY(texts(w).contains("Dismissed"));
    QTRY_VERIFY(texts(w).contains("Undo"));
    // Undo asks the server for the item back (PATCH dismissed:false)
    QQuickItem *feedToast = shownItem(w, "feedToast"); // (the page's own, not the window's)
    QVERIFY(feedToast);
    QQuickItem *undo = feedToast->findChild<QQuickItem *>("toastAction");
    QVERIFY(undo && undo->isVisible());
    auto undoAt = [&] { return undo->mapToScene(QPointF(undo->width() / 2, undo->height() / 2)).toPoint(); };
    QTRY_VERIFY(undoAt().y() > 0 && undoAt().y() < w->height());
    mw.patchedFeed.clear();
    QTest::mouseMove(w, undoAt());
    QTest::qWait(80);
    QTest::mouseClick(w, Qt::LeftButton, {}, undoAt());
    QTRY_VERIFY(mw.patchedFeed.contains("dismissed") && !mw.patchedFeed.value("dismissed").toBool());
    QTRY_COMPARE(mw.patchedFeed.value("id").toString(), QString("fi_1"));
    // (the item comes back with its text: the restored row shows the body, not an empty line)
    QTRY_VERIFY(texts(w).contains("Staging body text."));

    // the scope narrows the request: the page asks for that project's items, and comes back
    const int beforeScope = mw.host.log.size();
    feed->setProperty("scope", "pj_two");
    QTRY_VERIFY([&] {
        for (int i = beforeScope; i < mw.host.log.size(); ++i)
            if (mw.host.log[i].path.startsWith("/feed") && mw.host.log[i].query.contains("project=pj_two"))
                return true;
        return false;
    }());
    feed->setProperty("scope", "");
    QTRY_VERIFY(texts(w).contains("Staging deploy has failed"));

    // the menu: unread only, and Mark all read
    QObject *menu = w->findChild<QObject *>("feedMenu");
    const auto pick = [&](const char *k) { QMetaObject::invokeMethod(menu, "picked", Q_ARG(QString, QString(k))); };
    pick("unread");
    QTRY_VERIFY(!texts(w).contains("Promo products"));
    pick("unread");
    QTRY_VERIFY(texts(w).contains("Promo products"));
    pick("read");
    QTRY_COMPARE(mw.host.count("POST", "/feed/read-all"), 1);
    // narrow: under the cards; empty: gone
    w->resize(1000, 860);
    QTRY_VERIFY(feed->mapToScene({0, 0}).x() < 400);
    QTRY_VERIFY(feed->width() > 600);
    w->resize(1320, 860);
    QTRY_VERIFY(page->property("feedBeside").toBool());
    b.m_feed.clear();
    emit b.feedChanged();
    QTRY_VERIFY(!page->property("feedBeside").toBool());
    QTRY_VERIFY(!feed->isVisible());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    for (const QString &x : mw.warnings)
        QVERIFY2(!x.contains("DashboardPage.qml"), qPrintable(x));
}

// The cards and the feed beside them share the page 3:2 at any width, a gutter between and
// after; a page too narrow for both has the feed under the cards, as wide as they are.
void SwitchboardTests::dashboardFeedShare() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    DashSeed seed;
    seed.apply(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine, true);
    QVERIFY(w);
    QQuickItem *page = w->findChild<QQuickItem *>("dashboardPage"), *feed = w->findChild<QQuickItem *>("dashFeed");
    QVERIFY(page && feed);
    QTRY_VERIFY(dashCard(w, "Storefront"));
    QTRY_VERIFY(textsIn(feed).contains("This morning"));
    const auto left = [&](QQuickItem *i) { return i->mapToItem(page, {0, 0}).x(); };
    const auto right = [&](QQuickItem *i) { return left(i) + i->width(); };
    const int around = w->width() - int(page->width()); // (the sidebar)
    for (const int width : {960, 1136, 2200}) { // (the narrowest with both, the default window's, a large one)
        w->resize(width + around, 860);
        QTRY_COMPARE(int(page->width()), width);
        QVERIFY(page->property("feedBeside").toBool());
        QQuickItem *card = dashCard(w, "Storefront");
        QTRY_COMPARE(left(feed) - right(card), 24.0);
        QCOMPARE(left(card), 24.0);
        QCOMPARE(page->width() - right(feed), 24.0);
        QVERIFY2(qAbs(card->width() / feed->width() - 1.5) < 0.01, qPrintable(QString("%1 : %2").arg(card->width()).arg(feed->width())));
    }
    for (const int width : {959, w->minimumWidth() - around}) {
        w->resize(width + around, w->minimumHeight());
        QTRY_COMPARE(int(page->width()), width);
        QVERIFY(!page->property("feedBeside").toBool());
        QTRY_COMPARE(feed->width(), dashCard(w, "Storefront")->width());
        QCOMPARE(left(feed), 24.0);
        QCOMPARE(page->width() - right(feed), 24.0);
    }
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}
