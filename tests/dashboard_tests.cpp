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

// The Dashboard page (the sidebar entry above Automations, or Ctrl+D): one overview
// across projects — the status board, who is on it now with their step, what needs you,
// tasks in flight, machines, automations, pull requests and today's numbers. Selecting a
// chat leaves it; Esc closes it. With SB_SHOTS set, a picture of it.
// The laid-out item with this objectName (the second row holds two of a card when the
// page is narrow: the wide pair's, which is collapsed, and the stacked one on screen).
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
// there and not in Needs you, only while there is something, and a row opens where it's settled.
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
                             {"body", R"({"machine_id":"m1","cause":"limit","title":"Agents wait for a browser on nas","text":"It runs 2 at once, and both are busy"})"}}};
    b.m_secDevices = {QVariantMap{{"id", "dev_p"}, {"name", "Pixel 9"}}};
    b.m_approvals = {QVariantMap{{"id", "cf_1"}, {"device_id", "dev_p"}, {"method", "POST"}, {"path", "/api/v1/machines"}, {"purpose", "Add the machine nas"},
                                 {"expires_at", now + b.clockOffset() + 252000}}};
    b.m_approvalsLater = {"cf_1"}; // (the dialog that pops up for it was put off)
    emit b.inboxChanged();
    emit b.approvalsChanged();
    QTRY_VERIFY(card->isVisible());
    const QString t = textsIn(card);
    for (const char *x : {"Server\n3", "Pixel 9 asks: “Add the machine nas”", "left to approve or deny", "Review", "Jira needs you to sign in again", "Sign in",
                          "Agents wait for a browser on nas", "It runs 2 at once, and both are busy"})
        QVERIFY2(t.contains(x), qPrintable(QString("missing: %1 in %2").arg(x, t)));
    QCOMPARE(itemsNamed(card, "dashServerRow").size(), 3);
    QCOMPARE(page->property("needCount").toInt(), 4);
    QCOMPARE(page->property("inbox").toList().size(), 1); // (the question alone is a project's)
    page->setProperty("scope", "pj_other"); // (the server's, whatever project the page is on)
    QCOMPARE(itemsNamed(card, "dashServerRow").size(), 3);
    page->setProperty("scope", "");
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
    // a pick in the scope menu, over a row, is the menu's alone
    for (int i = 0; i < 16; ++i)
        b.m_projects.append(QVariantMap{{"id", QString("pj_%1").arg(i)}, {"name", QString("Project %1").arg(i)}});
    emit b.projectsChanged();
    QObject *menu = page->property("scopePopup").value<QObject *>();
    const auto middle = [](QQuickItem *i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); };
    const auto clickChip = [&] { QTest::mouseClick(w, Qt::LeftButton, {}, middle(itemsNamed(page, "scopeChip").first())); };
    clickChip();
    QTRY_VERIFY(menu->property("opened").toBool());
    QQuickItem *row = itemsNamed(card, "dashServerRow").at(1), *over = nullptr;
    for (QQuickItem *i : menu->property("contentItem").value<QQuickItem *>()->childItems())
        if (i->height() > 30 && row->contains(row->mapFromScene(middle(i)))) over = i;
    QVERIFY(over);
    QTest::mouseClick(w, Qt::LeftButton, {}, middle(over));
    QTRY_VERIFY(!menu->property("visible").toBool());
    QVERIFY(page->property("scope").toString().startsWith("pj_"));
    QCOMPARE(settings.size() + machine.size() + review.size(), 0);
    page->setProperty("scope", "");
    for (const bool open : {true, false}) { // (the chip closes the menu it opened)
        clickChip();
        QTRY_COMPARE(menu->property("opened").toBool(), open);
        QTRY_COMPARE(menu->property("visible").toBool(), open);
    }

    const auto tap = [&](int row) { QMetaObject::invokeMethod(itemsNamed(card, "dashServerRow").at(row), "tapped"); };
    tap(1);
    QCOMPARE(settings.size(), 1);
    tap(2);
    QCOMPARE(machine.size(), 1);
    QCOMPARE(machine.at(0).at(0).toString(), QString("m1"));
    tap(0);
    QCOMPARE(review.size(), 1);

    b.m_approvals.clear();
    b.m_inbox = {b.m_inbox.first()};
    emit b.approvalsChanged();
    emit b.inboxChanged();
    QTRY_VERIFY(!card->isVisible());
}

void SwitchboardTests::dashboardOverviewsTheWork() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    // a working day: one agent working with a todo list, the coordinator and one helper
    // needing you, one queued, one done today
    auto set = [&](const char *id, const char *status, int pending) {
        QVariantMap t = b.m_threads.value(id).toMap();
        t["status"] = status;
        t["pending"] = pending;
        t["created"] = now - 3600000;
        t["updated"] = now - 60000;
        b.m_threads.insert(id, t);
    };
    set("main", "idle", 0);
    set("h1", "running", 0);
    set("h2", "idle", 1);
    b.m_threads.insert("h3", QVariantMap{{"id", "h3"}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "coder"},
                                        {"title", "Review the docs"}, {"status", "idle"}, {"created", now - 7200000}, {"updated", now - 3600000},
                                        {"machine_id", "m1"}, {"branch", ""}});
    b.m_threads.insert("h4", QVariantMap{{"id", "h4"}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "coder"},
                                        {"title", "Ship the release"}, {"status", "done"}, {"created", now - 86400000}, {"updated", now - 60000},
                                        {"machine_id", "m1"}, {"branch", ""}});
    // finished today and archived, as finishing a chat leaves it: still done today
    b.m_threads.insert("h5", QVariantMap{{"id", "h5"}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "writer"},
                                        {"title", "Polish the changelog"}, {"status", "done"}, {"archived", true}, {"created", now - 1800000},
                                        {"updated", now - 120000}, {"machine_id", "m1"}, {"branch", ""}});
    b.m_inbox = {QVariantMap{{"id", "ib1"}, {"kind", "approval"}, {"project_id", mw.pid}, {"thread_id", "main"},
                             {"body", "{\"action\": \"push\"}"}, {"created", now - 720000}},
                 QVariantMap{{"id", "ib2"}, {"kind", "question"}, {"project_id", mw.pid}, {"thread_id", "h3"},
                             {"body", "Question · session storage\nWhere should the accounts pane keep them?"}, {"created", now - 2400000}}};
    b.m_automations = {QVariantMap{{"id", "au1"}, {"project_id", mw.pid}, {"name", "Nightly test sweep"}, {"describe", "0 3 * * *"},
                                   {"enabled", true}, {"next", QVariantList{now + 3600000}}, {"failing", false}, {"running_thread", ""}},
                       QVariantMap{{"id", "au2"}, {"project_id", "pj_two"}, {"name", "Dependency audit"}, {"describe", "30 9 * * *"},
                                  {"enabled", true}, {"next", QVariantList{}}, {"failing", true}, {"running_thread", ""}},
                       // (failed last time but running again now: its chat is the row, not a failure)
                       QVariantMap{{"id", "au3"}, {"project_id", mw.pid}, {"name", "Weekly cleanup"}, {"describe", "0 8 * * 1"},
                                   {"enabled", true}, {"next", QVariantList{}}, {"failing", true}, {"running_thread", "h1"}}};
    // (two machines, one offline: "machines online" counts only the one that is)
    b.m_machines = {QVariantMap{{"id", "m1"}, {"name", "omarchy-desktop"}, {"online", true}},
                    QVariantMap{{"id", "m2"}, {"name", "old-laptop"}, {"online", false}}};
    b.rebuildTree();
    mw.host.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.path.startsWith("/usage") && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"project_id", mw.pid}, {"model_id", "opus"}, {"input", 400000}, {"output", 310000},
                                                         // (a Claude Code day: its prompt mostly read from cache, counted in the total)
                                                         {"cached", 1800000}, {"cache_write", 200000}, {"tokens", 2710000}, {"cost", 6.42}, {"requests", 212}}}).toJson();
            return true;
        }
        if (req.path.startsWith("/projects/") && req.path.endsWith("/pulls") && req.method == "GET") {
            body = QJsonDocument(QJsonArray{
                QJsonObject{{"thread_id", "h1"}, {"repo", "switchboard"}, {"project_id", mw.pid}, {"kind", "pull_request"}, {"number", 63},
                            {"url", "https://example.invalid/63"}, {"title", "Dashboard page (design preview)"}, {"branch", "sb/x"},
                            {"base", "master"}, {"state", "open"}, {"draft", true}, {"checks", "none"}},
                QJsonObject{{"thread_id", "h1"}, {"repo", "switchboard"}, {"project_id", mw.pid}, {"kind", "pull_request"}, {"number", 62},
                            {"url", "https://example.invalid/62"}, {"title", "Wheel-unstick fix in ChatPane"}, {"branch", "sb/y"},
                            {"base", "master"}, {"state", "merged"}, {"draft", false}, {"checks", "passing"}}}).toJson();
            return true;
        }
        if (req.path == "/machines" && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"id", "m1"}, {"name", "omarchy-desktop"}, {"online", true}},
                                            QJsonObject{{"id", "m2"}, {"name", "old-laptop"}, {"online", false}}}).toJson();
            return true;
        }
        if (req.path == "/machines/m1/usage") {
            body = R"({"cpu":{"percent":34,"cores":8},"memory":{"used":8000000000,"total":16000000000},"disks":[{"roles":["system","docker","data"],"total":500000000000,"free":4000000000}]})";
            return true;
        }
        if (req.path == "/threads/h1") {
            body = QJsonDocument(QJsonObject{{"todos", QJsonArray{
                                                 QJsonObject{{"content", "Read the wheel-unstick note"}, {"status", "completed"}},
                                                 QJsonObject{{"content", "Re-run the desktop suite"}, {"status", "in_progress"}},
                                                 QJsonObject{{"content", "Attach the screenshot to the PR"}, {"status", "pending"}}}}}).toJson();
            return true;
        }
        return false;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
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
    auto clickAt = [](QQuickWindow *win, QQuickItem *item) {
        QTest::qWait(50);
        const QPoint at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        QTest::mouseMove(win, at);
        QTest::mouseClick(win, Qt::LeftButton, {}, at);
    };

    QVERIFY(!texts(w).contains("Moving now")); // (the chat shows first)
    QQuickItem *entry = w->findChild<QQuickItem *>("dashboardEntry");
    QVERIFY(entry);
    QQuickItem *autoEntry = w->findChild<QQuickItem *>("automationsEntry");
    QVERIFY(autoEntry);
    QVERIFY(entry->y() < autoEntry->y()); // (above Automations, as asked)
    clickAt(w, entry);
    QQuickItem *page = w->findChild<QQuickItem *>("dashboardPage");
    QQuickItem *chat = w->findChild<QQuickItem *>("chatPane");
    QVERIFY(page && chat);
    QTRY_VERIFY(page->isVisible());
    QTRY_VERIFY(!chat->isVisible());
    QTRY_VERIFY(texts(w).contains("Re-run the desktop suite")); // (the todos fan-out landed)
    QTRY_VERIFY(texts(w).contains("Dashboard page (design preview)")); // (the pulls fan-out landed)
    // an answered question leaves the Need you tile and the entry's count at once: the inbox
    // changes, the chat's record doesn't
    QTRY_COMPARE(page->property("needCount").toInt(), 2);
    QTRY_COMPARE(entry->property("needs").toInt(), 2);
    b.m_inbox.removeLast(); // (ib2, h3's question, answered)
    emit b.inboxChanged();
    QTRY_COMPARE(page->property("needCount").toInt(), 1);
    QTRY_COMPARE(entry->property("needs").toInt(), 1);
    QTRY_COMPARE(page->property("movingChats").toList().size(), 2); // (h1 working, h2 queued; main needs you: Needs you lists it)
    {
        QStringList order;
        for (const QVariant &r : page->property("movingRows").toList())
            order << r.toMap().value("id").toString();
        QCOMPARE(order, QStringList({"h1", "h2", "auto/au2"})); // working, queued, then the failed automation
    }
    b.m_inbox.append(QVariantMap{{"id", "ib2"}, {"kind", "question"}, {"project_id", mw.pid}, {"thread_id", "h3"},
                                 {"body", "Question · session storage\nWhere should the accounts pane keep them?"}, {"created", now - 2400000}});
    emit b.inboxChanged();
    QTRY_COMPARE(page->property("needCount").toInt(), 2);
    const QString t = texts(w);
    for (const char *s : {"Dashboard", "Moving now", "Fix the login form", "Re-run the desktop suite", "1/3 · coder", "Approval · push",
                          "Question · session storage", "Queued: waiting for a free slot", "Machines", "1 of 2 online", "omarchy-desktop",
                          "Dependency audit", "Automation · last run failed", "Pull requests", "Dashboard page (design preview)",
                          "Today", "$6.42", "212", "2.71M", "chats started"})
        QVERIFY2(t.contains(s), qPrintable(QString("missing: %1").arg(s)));
    // the status board, in order: number then label
    // three tiles, in order: number, label, why
    QVERIFY2(t.contains("2\nNeed you\n1 approval, 1 question\n2\nAt work\n1 queued for a slot\n2\nDone today\n$6.42 · 2.71M tokens"),
             "an archived chat finished today counts");
    QVERIFY2(t.contains("in 600K\n· cached 1.80M\nout 310K"), "the Today card splits the tokens as Settings → Usage does");
    // the board drops what's never actionable, the Automations card and the tasks list (Moving now has them)
    for (const char *s : {"Tasks in flight", "On it now", "Nightly test sweep", "Weekly cleanup", "open chat"})
        QVERIFY2(!t.contains(s), s);
    // the machines: one row each, a reading line with only the meter in trouble coloured
    QTRY_VERIFY(t.contains("CPU 34% · RAM 50% · <font") || texts(w).contains("CPU 34% · RAM 50% · <font"));
    // a server without the feed: one line with the fix, not a card
    QVERIFY(!b.feedSupported());
    QVERIFY2(!t.contains("The feed needs a newer server."), "no notice before /whoami says what the server has");
    b.m_server.insert("version", "0.9.0");
    emit b.serverChanged();
    QTRY_VERIFY2(texts(w).contains("The feed needs a newer server.\nUpdate in Settings › Server"), "the feed notice is one line");
    QVERIFY(!t.contains("Update the server to read what your agents post here."));
    QVERIFY2(t.contains("Polish the changelog"), "an archived chat finished today is listed under finished today");
    { // (counted from the seeded times against local midnight, so a run just after it agrees)
        const qint64 midnight = QDateTime(QDate::currentDate(), QTime(0, 0)).toMSecsSinceEpoch();
        int started = 0, finished = 0;
        for (const auto &v : std::as_const(b.m_threads)) {
            const QVariantMap c = v.toMap();
            started += c.value("created").toLongLong() >= midnight;
            finished += c.value("status") == "done" && c.value("updated").toLongLong() >= midnight;
        }
        QVERIFY2(finished == 2 || QTime::currentTime() < QTime(0, 3), "the seed should have two chats finished today");
        QVERIFY2(t.contains(QString("%1\nchats started").arg(started)) && t.contains(QString("%1\nchats finished").arg(finished)),
                 "today's counts take archived chats too");
    }
    QVERIFY2(t.contains("1\nmachines online"), "an offline machine must not count as online");
    // geometry: a tile's content fits inside it with the margins on every side, the
    // bottom cards are the same size, and the middle row's two columns end level
    // (Repeater delegates hang off their visual parent through setParentItem, not the
    //  QObject parent, so findChild misses them and this childItems walk does not)
    auto findNamed = [](QQuickItem *root, const QString &name) -> QQuickItem * {
        std::function<QQuickItem *(QQuickItem *)> go = [&](QQuickItem *i) -> QQuickItem * {
            if (i->objectName() == name) return i;
            for (QQuickItem *c : i->childItems())
                if (QQuickItem *r = go(c)) return r;
            return nullptr;
        };
        return go(root);
    };
    // (laid out again after the inbox changes above: the tiles' counts changed with them)
    QQuickItem *tWork = nullptr;
    QTRY_VERIFY((tWork = findNamed(w->contentItem(), "tile-working")) && tWork->width() > 0);
    // (the tile's row is anchors.fill, so its height alone proves nothing: what must hold
    //  is that the tile's text sits inside it with the padding on every side)
    std::function<void(QQuickItem *)> walkTileTexts = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (c->inherits("QQuickText")) {
                const QRectF r = c->mapRectToItem(tWork, QRectF(0, 0, c->width(), c->height()));
                QVERIFY2(r.left() >= 11.5 && r.top() >= 11.5 &&
                             r.right() <= tWork->width() - 11.5 && r.bottom() <= tWork->height() - 11.5,
                         qPrintable(QString("tile text %1..%2 x %3..%4 of %5x%6")
                                        .arg(r.x()).arg(r.y() + r.height()).arg(r.y()).arg(r.x() + r.width())
                                        .arg(tWork->width()).arg(tWork->height())));
            }
            walkTileTexts(c);
        }
    };
    walkTileTexts(tWork);
    QVERIFY(!findNamed(w->contentItem(), "dashAutoCard"));
    auto *cPulls = findNamed(w->contentItem(), "dashPullsCard");
    auto *cToday = findNamed(w->contentItem(), "dashTodayCard");
    QVERIFY(cPulls && cToday);
    QVERIFY2(qAbs(cPulls->width() - cToday->width()) <= 1, qPrintable(QString("bottom widths %1 %2").arg(cPulls->width()).arg(cToday->width())));
    QVERIFY2(qAbs(cPulls->height() - cToday->height()) <= 1, qPrintable(QString("bottom heights %1 %2").arg(cPulls->height()).arg(cToday->height())));
    // the tiles: one size
    auto *tNeeds = findNamed(w->contentItem(), "tile-needs");
    auto *tDone = findNamed(w->contentItem(), "tile-done");
    QVERIFY(tNeeds && tDone && !findNamed(w->contentItem(), "tile-idle") && !findNamed(w->contentItem(), "tile-queued"));
    QVERIFY(qAbs(tNeeds->width() - tWork->width()) <= 1 && qAbs(tWork->width() - tDone->width()) <= 1);
    QVERIFY(tNeeds->height() == tWork->height() && tWork->height() == tDone->height());
    auto *onit = shownItem(w, "dashMoving");
    auto *rightCol = shownItem(w, "dashRightCol");
    QVERIFY(onit && rightCol);
    // the row's cards: one fixed height each (they stack when the page is narrow, so it
    // is the height that must match, not the bottom edge)
    const int rowH = page->property("rowH").toInt();
    QVERIFY2(int(onit->height()) == rowH, qPrintable(QString("Moving now %1, rowH %2").arg(onit->height()).arg(rowH)));
    QVERIFY2(int(rightCol->height()) == rowH, qPrintable(QString("the column %1, rowH %2").arg(rightCol->height()).arg(rowH)));
    QTest::mouseMove(w, QPoint(w->width() - 4, w->height() - 4)); // (no sidebar tooltip over the header)
    QTest::qWait(50);
    mw.shot(w, "dashboard");
    if (QObject *sc = findNamed(w->contentItem(), "dashScroll")) { // (and its lower half)
        sc->setProperty("contentY", qMax(0.0, sc->property("contentHeight").toDouble() - sc->property("height").toDouble()));
        mw.shot(w, "dashboard-bottom");
        sc->setProperty("contentY", 0);
    }
    // A row stays lit while data streams in: the cards' lists are rebuilt from the chats,
    // the inbox and the plans on every event while agents work, and the row under a
    // resting pointer must keep its item and its light (it used to be remade each time:
    // the light dropped out and faded back in). Exactly one row is lit throughout.
    {
        auto rows = [&] {
            QList<QQuickItem *> out;
            std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
                for (QQuickItem *c : i->childItems()) {
                    if (c->objectName() == "dashRow" && c->isVisible()) out << c;
                    walk(c);
                }
            };
            walk(page);
            return out;
        };
        auto lit = [&] {
            QList<QQuickItem *> out;
            for (QQuickItem *r : rows())
                if (r->property("lit").toBool() || r->property("color").value<QColor>().alphaF() > 0.02) out << r;
            return out;
        };
        QVERIFY2(rows().size() >= 6, qPrintable(QString::number(rows().size())));
        for (QQuickItem *r : rows())
            QCOMPARE(readOnce(r), QString());
        QTRY_COMPARE(lit().size(), 0);
        // one of each list that streams: an agent at work, a question waiting, a failed automation
        for (const char *words : {"Fix the login form", "Approval · push", "Dependency audit"}) {
            QPointer<QQuickItem> row;
            for (QQuickItem *r : rows()) {
                bool has = false;
                std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
                    for (QQuickItem *c : i->childItems()) {
                        has = has || (c->inherits("QQuickText") && c->property("text").toString().contains(words));
                        walk(c);
                    }
                };
                walk(r);
                if (has) { row = r; break; }
            }
            QVERIFY2(row, words);
            QPoint at = row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint();
            if (QObject *sc = findNamed(w->contentItem(), "dashScroll"); sc && at.y() > w->height() - 30) { // (a card below the fold)
                const double most = qMax(0.0, sc->property("contentHeight").toDouble() - sc->property("height").toDouble());
                sc->setProperty("contentY", qMin(most, sc->property("contentY").toDouble() + at.y() - w->height() / 2));
                QTest::qWait(60);
                at = row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint();
            }
            QVERIFY2(at.y() > 0 && at.y() < w->height(), words);
            QTest::mouseMove(w, at - QPoint(0, 3));
            QTest::mouseMove(w, at);
            QTRY_COMPARE(lit(), QList<QQuickItem *>{row.data()});
            QTest::qWait(300); // (its light is fully on)
            const QColor full = row->property("color").value<QColor>();
            QVERIFY(full.alphaF() > 0.02);
            QSignalSpy flicker(row.data(), SIGNAL(litChanged()));
            QSignalSpy faded(row.data(), SIGNAL(colorChanged()));
            for (int i = 0; i < 15; ++i) {
                // the stream: a chat's record changes, the inbox and the automations are read again, a plan moves on
                QVariantMap t = b.m_threads.value("h1").toMap();
                t["updated"] = now + i;
                t["title"] = i % 2 ? "Fix the login form" : "Fix the login form "; // (its row's data really differs)
                b.m_threads.insert("h1", t);
                emit b.threadsChanged();
                QVariantList inbox = b.m_inbox;
                QVariantMap first = inbox.value(0).toMap();
                first["seen"] = i;
                inbox[0] = first;
                b.m_inbox = inbox;
                emit b.inboxChanged();
                emit b.automationsChanged();
                b.helpersTouched();
                QTest::qWait(25);
                QVERIFY2(row, qPrintable(QString("%1: the row under the pointer was remade (update %2)").arg(words).arg(i)));
                QCOMPARE(lit(), QList<QQuickItem *>{row.data()});
                QCOMPARE(row->property("color").value<QColor>(), full);
            }
            QCOMPARE(flicker.count(), 0);
            QCOMPARE(faded.count(), 0);
        }
        { // (the stream's last title had a space at its end: the chat is as it was, in the sidebar's tree too)
            QVariantMap t = b.m_threads.value("h1").toMap();
            t["title"] = "Fix the login form";
            b.m_threads.insert("h1", t);
            b.rebuildTree();
            emit b.threadsChanged();
        }
        // rows coming and going around it remake nothing that stays: another agent starts
        // work (a row arrives), then stops (it goes)
        const QList<QQuickItem *> before = rows();
        QList<QPointer<QQuickItem>> kept;
        for (QQuickItem *r : before) kept << r;
        b.m_threads.insert("h6", QVariantMap{{"id", "h6"}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "coder"},
                                            {"title", "Tidy the imports"}, {"status", "running"}, {"created", now - 60000}, {"updated", now},
                                            {"machine_id", "m1"}, {"branch", ""}});
        b.rebuildTree();
        emit b.threadsChanged();
        QTRY_COMPARE(rows().size(), before.size() + 1);
        for (const auto &r : std::as_const(kept)) QVERIFY2(r, "a row that stayed was remade when another arrived");
        QTRY_VERIFY(lit().size() <= 1);
        b.m_threads.remove("h6");
        b.rebuildTree();
        emit b.threadsChanged();
        QTRY_COMPARE(rows().size(), before.size());
        for (const auto &r : std::as_const(kept)) QVERIFY2(r, "a row that stayed was remade when another left");
        QTest::mouseMove(w, QPoint(w->width() - 4, w->height() - 4));
        if (QObject *sc = findNamed(w->contentItem(), "dashScroll"))
            sc->setProperty("contentY", 0);
        QTest::mouseMove(w, QPoint(w->width() - 5, w->height() - 5));
        QTRY_COMPARE(lit().size(), 0);
    }
    // a scope with nothing in it: every card shows its empty state
    page->setProperty("scope", "pj_empty");
    QTRY_VERIFY(texts(w).contains("Nothing moving"));
    QVERIFY(texts(w).contains("Nothing waiting on you") && texts(w).contains("no agent at work"));
    mw.shot(w, "dashboard-empty");
    if (QObject *sc = findNamed(w->contentItem(), "dashScroll")) {
        sc->setProperty("contentY", qMax(0.0, sc->property("contentHeight").toDouble() - sc->property("height").toDouble()));
        mw.shot(w, "dashboard-empty-bottom");
        sc->setProperty("contentY", 0);
    }
    {
        QQuickItem *chip = findNamed(w->contentItem(), "scopeChip");
        QVERIFY(chip);
        clickAt(w, chip);
        QObject *menu = page->property("scopePopup").value<QObject *>();
        QTRY_VERIFY(menu->property("opened").toBool());
        mw.shot(w, "dashboard-scope-menu");
        QTest::keyClick(w, Qt::Key_Down); // the keyboard picks: Down from the picked one, Enter
        QTest::keyClick(w, Qt::Key_Return);
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY2(page->property("scope").toString() != "pj_empty", "Down + Enter should pick another scope");
    }
    page->setProperty("scope", "");

    // selecting a chat leaves the page: the chat is back
    b.selectThread("h1");
    QTRY_VERIFY(!page->isVisible());
    QTRY_VERIFY(chat->isVisible());

    // a click on the chat that is already selected (h1, working, first in "Moving now")
    // still leaves the page: selectThread alone does nothing for the selected chat
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QTRY_VERIFY(page->isVisible());
    QCOMPARE(b.threadId(), QString("h1"));
    {
        QQuickItem *more = nullptr;
        std::function<void(QQuickItem *)> find = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems()) {
                if (!more && c->isVisible() && c->inherits("QQuickText") && c->property("text").toString() == "Fix the login form, Demo")
                    more = c;
                find(c);
            }
        };
        find(page);
        QVERIFY(more);
        clickAt(w, more);
    }
    QTRY_VERIFY(!page->isVisible());
    QTRY_VERIFY(chat->isVisible());
    QCOMPARE(b.threadId(), QString("h1"));

    // The Dashboard is a page of its own, not an overlay: while it shows, no sidebar row is
    // the selected one, and clicking the open chat's own row (a selectThread that changes
    // nothing) still leaves the page for that chat
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QTRY_VERIFY(page->isVisible());
    {
        QStringList lit;
        std::function<void(QQuickItem *)> rows = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems()) {
                if (c->isVisible() && ((c->property("isArchived").isValid() && c->property("selected").toBool()) ||
                                       c->property("onMain").toBool()))
                    lit << c->property("r").value<QObject *>()->property("threadId").toString();
                rows(c);
            }
        };
        rows(w->contentItem());
        QVERIFY2(lit.isEmpty(), qPrintable("selected under the Dashboard: " + lit.join(", ")));
        QQuickItem *own = nullptr;
        std::function<void(QQuickItem *)> find = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems()) {
                if (!own && c->isVisible() && c->inherits("QQuickText") && c->property("text").toString() == "Fix the login form")
                    own = c;
                find(c);
            }
        };
        find(w->contentItem());
        QVERIFY(own);
        clickAt(w, own);
    }
    QTRY_VERIFY(!page->isVisible());
    QTRY_VERIFY(chat->isVisible());
    QCOMPARE(b.threadId(), QString("h1"));

    // Ctrl+D opens it again, Esc closes it
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QTRY_VERIFY(page->isVisible());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!page->isVisible());
    QTRY_VERIFY(chat->isVisible());
    // Esc closes it and hands the keyboard back: the composer takes the focus, not the
    // hidden page (a hidden focus owner swallows typing until the chat is clicked)
    {
        QTRY_COMPARE(w->activeFocusItem() ? w->activeFocusItem()->objectName() : QVariant(),
                     QString("composerInput")); // (the page gives the keyboard back)
    }
    // Esc with the scope menu open cancels the menu alone: the page stays under it
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QTRY_VERIFY(page->isVisible());
    QQuickItem *chip = findNamed(w->contentItem(), "scopeChip");
    QVERIFY(chip);
    clickAt(w, chip);
    QObject *menu = page->property("scopePopup").value<QObject *>(); // (a Popup is not an item)
    QVERIFY(menu);
    QTRY_VERIFY(menu->property("visible").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTest::qWait(250);
    QVERIFY2(!menu->property("visible").toBool(), "the scope menu should close on Escape");
    QVERIFY2(page->isVisible(), "Escape must not close the page under the scope menu");
    QTest::keyClick(w, Qt::Key_Escape); // and now it closes the page
    QTRY_VERIFY(!page->isVisible());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    for (const QString &x : mw.warnings)
        QVERIFY2(!x.contains("DashboardPage.qml") && !x.contains("DashboardEntry.qml"), qPrintable(x));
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
    QCOMPARE(page->property("doneToday").toInt(), 0);
    // a chat finishes after more requests were metered: the count and the tokens move together
    tokens = 2500000;
    QVariantMap t = b.m_threads.value("h1").toMap();
    t["status"] = "done";
    t["updated"] = QDateTime::currentMSecsSinceEpoch();
    b.m_threads.insert("h1", t);
    b.rebuildTree();
    QTRY_COMPARE(page->property("doneToday").toInt(), 1);
    QTRY_COMPARE(page->property("todayTokens").toDouble(), 2.5e6);
    QCOMPARE(page->property("todayReq").toInt(), 250);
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

// A cold start: the app opens on the Dashboard, so the page shows from the first frame
// (visibleChanged never fires) and the backend's own reads (projects, machines) land after
// it has composed. The PRs card must load until the fan-out answers — neither the empty
// state nor nothing — and then show the answer and the machines' usage with no navigation;
// a scope with no pull requests at all says so only once its read has answered.
void SwitchboardTests::dashboardPullsLoadOnColdStart() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_projects.clear(); // (the server's list lands late, as on a cold start)
    mw.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.path == "/whoami") {
            body = R"({"version":"0.9.0","api":2,"api_min":1,"arch":"amd64","updatable":true})";
            return true;
        }
        if (req.path == "/last_event") {
            body = R"({"id":1})";
            return true;
        }
        if (req.path == "/providers") { // (a provider, or the first-run overlay covers the window)
            body = R"([{"id":"pv","name":"Local"}])";
            return true;
        }
        if (req.path == "/threads" && req.method == "GET") { // (the tree's reload: the seeded chats, or it drops them)
            body = QJsonDocument(QJsonArray{
                QJsonObject{{"id", "main"}, {"project_id", mw.pid}, {"parent_id", ""}, {"kind", "orchestrator"}, {"role", "coder"}, {"title", "Main chat"}, {"status", "idle"}, {"created", 1}, {"branch", "sb/x"}},
                QJsonObject{{"id", "h1"}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "coder"}, {"title", "Fix the login form"}, {"status", "idle"}, {"created", 1}, {"branch", "sb/x"}},
                QJsonObject{{"id", "h2"}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "coder"}, {"title", "Write the release notes"}, {"status", "idle"}, {"created", 1}, {"branch", "sb/x"}}})
                .toJson();
            return true;
        }
        if (req.path == "/projects" && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"id", mw.pid}, {"name", "Demo"}},
                                            QJsonObject{{"id", "pj_two"}, {"name", "Website"}}}).toJson();
            return true;
        }
        if (req.path.startsWith("/usage") && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"project_id", mw.pid}, {"model_id", "opus"}, {"input", 2400000}, {"output", 310000},
                                                         {"cached", 0}, {"cache_write", 0}, {"cost", 6.42}, {"requests", 212}}}).toJson();
            return true;
        }
        if (req.path.startsWith("/projects/") && req.path.endsWith("/pulls") && req.method == "GET") {
            if (req.path.contains("/pj_two/")) {
                body = "[]"; // (a project with no pull requests at all)
                return true;
            }
            body = QJsonDocument(QJsonArray{QJsonObject{{"thread_id", "h1"}, {"repo", "switchboard"}, {"project_id", mw.pid}, {"kind", "pull_request"}, {"number", 63},
                                                        {"url", "https://example.invalid/63"}, {"title", "Dashboard page (design preview)"}, {"branch", "sb/x"},
                                                        {"base", "master"}, {"state", "open"}, {"draft", true}, {"checks", "none"}}}).toJson();
            return true;
        }
        if (req.path == "/machines" && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"id", "m1"}, {"name", "omarchy-desktop"}, {"online", true}}}).toJson();
            return true;
        }
        if (req.path == "/machines/m1/usage") {
            body = R"({"cpu":{"percent":34,"cores":8},"memory":{"used":8000000000,"total":16000000000},"disks":[{"roles":["system"],"total":500000000000,"free":4000000000}]})";
            return true;
        }
        return false;
    };
    mw.host.getDelayMs = 300; // (every read answers after the page has composed)
    mw.backend.refresh(); // (main(): before the window loads)
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine, true); // (the start page: the Dashboard from the first frame)
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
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
    QQuickItem *page = w->findChild<QQuickItem *>("dashboardPage");
    QVERIFY(page);
    QTRY_VERIFY(page->isVisible());
    QQuickItem *skel = w->findChild<QQuickItem *>("dashPullsSkeleton");
    QVERIFY(skel);
    QVERIFY2(skel->isVisible(), "the PRs card must load while the fan-out is on its way");
    QVERIFY2(!texts(w).contains("No pull requests"), "the empty state before the first answer");
    QCOMPARE(page->property("pullsLoaded").toBool(), false);
    // …and then the answer, with no navigation anywhere
    QTRY_VERIFY(texts(w).contains("Dashboard page (design preview)"));
    QCOMPARE(page->property("pullsLoaded").toBool(), true);
    QVERIFY2(!skel->isVisible(), "the skeleton must go when the answer lands");
    QVERIFY(!texts(w).contains("No pull requests"));
    QVERIFY2(texts(w).contains("$6.42"), "the usage read is not waited on by the projects");
    // the machines' usage fan-out waited for /machines the same way
    QTRY_COMPARE(page->property("machUsage").toMap().value("m1").toMap().value("cpu").toMap().value("percent").toInt(), 34);
    // a scope with no pull requests at all: the empty state, but only once its read answered
    page->setProperty("scope", "pj_two");
    QTRY_VERIFY(texts(w).contains("No pull requests"));
    QTest::qWait(100);
    QVERIFY2(!texts(w).contains("Dashboard page (design preview)"), "the other scope's PRs must be gone");
    mw.shot(w, "dashboard-coldstart");
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    for (const QString &x : mw.warnings)
        QVERIFY2(!x.contains("DashboardPage.qml"), qPrintable(x));
}

// Every project's pulls read fails: the card says so with the server's reason and a retry —
// no skeleton forever, no "No pull requests" over a failed read — and the retry shows the
// rows once the server answers. A partial failure renders what answered, without the error.
void SwitchboardTests::dashboardPullsSaysSoWhenReadsFail() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_projects.clear(); // (the server's list lands late, as on a cold start)
    bool pullsFail = true;
    bool pjTwoFail = false;
    QString mainTitle = "Dashboard page (design preview)";
    mw.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.path == "/whoami") {
            body = R"({"version":"0.9.0","api":2,"api_min":1,"arch":"amd64","updatable":true})";
            return true;
        }
        if (req.path == "/last_event") {
            body = R"({"id":1})";
            return true;
        }
        if (req.path == "/providers") { // (a provider, or the first-run overlay covers the window)
            body = R"([{"id":"pv","name":"Local"}])";
            return true;
        }
        if (req.path == "/threads" && req.method == "GET") {
            body = QJsonDocument(QJsonArray{
                QJsonObject{{"id", "main"}, {"project_id", mw.pid}, {"parent_id", ""}, {"kind", "orchestrator"}, {"role", "coder"}, {"title", "Main chat"}, {"status", "idle"}, {"created", 1}, {"branch", "sb/x"}},
                QJsonObject{{"id", "h1"}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "coder"}, {"title", "Fix the login form"}, {"status", "idle"}, {"created", 1}, {"branch", "sb/x"}}})
                .toJson();
            return true;
        }
        if (req.path == "/projects" && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"id", mw.pid}, {"name", "Demo"}},
                                            QJsonObject{{"id", "pj_two"}, {"name", "Website"}}}).toJson();
            return true;
        }
        if (req.path.startsWith("/usage") && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"project_id", mw.pid}, {"model_id", "opus"}, {"input", 0}, {"output", 0},
                                                         {"cached", 0}, {"cache_write", 0}, {"cost", 0}, {"requests", 0}}}).toJson();
            return true;
        }
        if (req.path.startsWith("/projects/") && req.path.endsWith("/pulls") && req.method == "GET") {
            if (pullsFail || (pjTwoFail && req.path.contains("/pj_two/"))) {
                status = 500;
                body = R"({"error":"boom"})";
                return true;
            }
            if (req.path.contains("/pj_two/")) {
                body = "[]";
                return true;
            }
            body = QJsonDocument(QJsonArray{QJsonObject{{"thread_id", "h1"}, {"repo", "switchboard"}, {"project_id", mw.pid}, {"kind", "pull_request"}, {"number", 63},
                                                        {"url", "https://example.invalid/63"}, {"title", mainTitle}, {"branch", "sb/x"},
                                                        {"base", "master"}, {"state", "open"}, {"draft", true}, {"checks", "none"}}}).toJson();
            return true;
        }
        if (req.path == "/machines" && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"id", "m1"}, {"name", "omarchy-desktop"}, {"online", true}}}).toJson();
            return true;
        }
        if (req.path == "/machines/m1/usage") {
            body = R"({"cpu":{"percent":34,"cores":8},"memory":{"used":8000000000,"total":16000000000},"disks":[{"roles":["system"],"total":500000000000,"free":4000000000}]})";
            return true;
        }
        return false;
    };
    mw.host.getDelayMs = 300;
    mw.backend.refresh();
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine, true);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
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
    QQuickItem *page = w->findChild<QQuickItem *>("dashboardPage");
    QVERIFY(page);
    QTRY_VERIFY(page->isVisible());
    // (the card is below the fold: scroll the retry chip into the window, as the user does)
    auto clickRetry = [](QQuickWindow *win) {
        QQuickItem *retry = win->findChild<QQuickItem *>("dashPullsRetry");
        QVERIFY(retry);
        QPoint at = retry->mapToScene(QPointF(retry->width() / 2, retry->height() / 2)).toPoint();
        QQuickItem *scroll = win->findChild<QQuickItem *>("dashScroll");
        if (scroll && at.y() > win->height() - 30) {
            const double most = qMax(0.0, scroll->property("contentHeight").toDouble() - scroll->property("height").toDouble());
            scroll->setProperty("contentY", qMin(most, scroll->property("contentY").toDouble() + at.y() - win->height() / 2));
            QTest::qWait(60);
            at = retry->mapToScene(QPointF(retry->width() / 2, retry->height() / 2)).toPoint();
        }
        QVERIFY2(at.y() > 0 && at.y() < win->height(), "the retry chip must be in the window");
        QTest::mouseClick(win, Qt::LeftButton, {}, at);
    };
    // every read failed: the card says so with the server's reason — not a skeleton, not "none"
    QTRY_VERIFY(texts(w).contains("The pull requests couldn't be read"));
    QVERIFY(texts(w).contains("boom"));
    QQuickItem *skel = w->findChild<QQuickItem *>("dashPullsSkeleton");
    QVERIFY2(skel && !skel->isVisible(), "a failed read is not a loading state");
    QVERIFY2(!texts(w).contains("No pull requests"), "a failed read is not an empty answer");
    QCOMPARE(page->property("pullsLoaded").toBool(), true);
    QCOMPARE(page->property("pullsError").toString(), QString("boom"));
    // flip the mock; Try again re-issues the reads and the rows land
    pullsFail = false;
    clickRetry(w);
    QTRY_VERIFY(texts(w).contains("Dashboard page (design preview)"));
    QVERIFY(!texts(w).contains("The pull requests couldn't be read"));
    QVERIFY2(skel && !skel->isVisible(), "the skeleton must go when the answer lands");
    // a partial failure: one project's read fails, the other's answers — rows render, no error
    pjTwoFail = true;
    mainTitle = "Second wave";
    QMetaObject::invokeMethod(page, "refresh");
    QTRY_VERIFY(texts(w).contains("Second wave")); // (the re-read answered)
    QVERIFY2(!texts(w).contains("The pull requests couldn't be read"), "a partial failure renders what answered");
    QCOMPARE(page->property("pullsError").toString(), QString(""));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    for (const QString &x : mw.warnings)
        QVERIFY2(!x.contains("DashboardPage.qml"), qPrintable(x));
}

// The projects list's own read fails: the card says so with a retry that asks the list
// again — no skeleton forever, no "No pull requests" — and once the list lands, the rows
// follow with no further action.
void SwitchboardTests::dashboardPullsSaysSoWhenProjectsFail() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_projects.clear();
    bool projectsFail = true;
    mw.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.path == "/whoami") {
            body = R"({"version":"0.9.0","api":2,"api_min":1,"arch":"amd64","updatable":true})";
            return true;
        }
        if (req.path == "/last_event") {
            body = R"({"id":1})";
            return true;
        }
        if (req.path == "/providers") {
            body = R"([{"id":"pv","name":"Local"}])";
            return true;
        }
        if (req.path == "/threads" && req.method == "GET") {
            body = QJsonDocument(QJsonArray{
                QJsonObject{{"id", "main"}, {"project_id", mw.pid}, {"parent_id", ""}, {"kind", "orchestrator"}, {"role", "coder"}, {"title", "Main chat"}, {"status", "idle"}, {"created", 1}, {"branch", "sb/x"}}})
                .toJson();
            return true;
        }
        if (req.path == "/projects" && req.method == "GET") {
            if (projectsFail) {
                status = 500;
                body = R"({"error":"boom"})";
                return true;
            }
            body = QJsonDocument(QJsonArray{QJsonObject{{"id", mw.pid}, {"name", "Demo"}}}).toJson();
            return true;
        }
        if (req.path.startsWith("/usage") && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"project_id", mw.pid}, {"model_id", "opus"}, {"input", 0}, {"output", 0},
                                                         {"cached", 0}, {"cache_write", 0}, {"cost", 0}, {"requests", 0}}}).toJson();
            return true;
        }
        if (req.path.startsWith("/projects/") && req.path.endsWith("/pulls") && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"thread_id", "h1"}, {"repo", "switchboard"}, {"project_id", mw.pid}, {"kind", "pull_request"}, {"number", 63},
                                                        {"url", "https://example.invalid/63"}, {"title", "Dashboard page (design preview)"}, {"branch", "sb/x"},
                                                        {"base", "master"}, {"state", "open"}, {"draft", true}, {"checks", "none"}}}).toJson();
            return true;
        }
        if (req.path == "/machines" && req.method == "GET") {
            body = QJsonDocument(QJsonArray{QJsonObject{{"id", "m1"}, {"name", "omarchy-desktop"}, {"online", true}}}).toJson();
            return true;
        }
        if (req.path == "/machines/m1/usage") {
            body = R"({"cpu":{"percent":34,"cores":8},"memory":{"used":8000000000,"total":16000000000},"disks":[{"roles":["system"],"total":500000000000,"free":4000000000}]})";
            return true;
        }
        return false;
    };
    mw.host.getDelayMs = 300;
    mw.backend.refresh();
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine, true);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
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
    QQuickItem *page = w->findChild<QQuickItem *>("dashboardPage");
    QVERIFY(page);
    QTRY_VERIFY(page->isVisible());
    // (the card is below the fold: scroll the retry chip into the window, as the user does)
    auto clickRetry = [](QQuickWindow *win) {
        QQuickItem *retry = win->findChild<QQuickItem *>("dashPullsRetry");
        QVERIFY(retry);
        QPoint at = retry->mapToScene(QPointF(retry->width() / 2, retry->height() / 2)).toPoint();
        QQuickItem *scroll = win->findChild<QQuickItem *>("dashScroll");
        if (scroll && at.y() > win->height() - 30) {
            const double most = qMax(0.0, scroll->property("contentHeight").toDouble() - scroll->property("height").toDouble());
            scroll->setProperty("contentY", qMin(most, scroll->property("contentY").toDouble() + at.y() - win->height() / 2));
            QTest::qWait(60);
            at = retry->mapToScene(QPointF(retry->width() / 2, retry->height() / 2)).toPoint();
        }
        QVERIFY2(at.y() > 0 && at.y() < win->height(), "the retry chip must be in the window");
        QTest::mouseClick(win, Qt::LeftButton, {}, at);
    };
    // the list never arrived: the card says so — not a skeleton forever, not "none"
    QTRY_VERIFY(texts(w).contains("The pull requests couldn't be read"));
    QVERIFY(texts(w).contains("The project list couldn't be read"));
    QQuickItem *skel = w->findChild<QQuickItem *>("dashPullsSkeleton");
    QVERIFY2(skel && !skel->isVisible(), "a failed projects read is not a loading state");
    QVERIFY2(!texts(w).contains("No pull requests"), "a failed projects read is not an empty answer");
    QCOMPARE(page->property("pullsLoaded").toBool(), false);
    QVERIFY(page->property("pullsPending").toBool());
    // flip the mock; Try again asks the list again, and the rows follow
    projectsFail = false;
    clickRetry(w);
    QTRY_VERIFY(texts(w).contains("Dashboard page (design preview)"));
    QVERIFY(!texts(w).contains("The pull requests couldn't be read"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    for (const QString &x : mw.warnings)
        QVERIFY2(!x.contains("DashboardPage.qml"), qPrintable(x));
}

// The dashboard's feed: one page of items (the alert band, pinned, then the days), beside
// Moving now and the same height as it, scrolling inside itself; the pin, read and dismiss
// actions PATCH the server and the toast's Undo puts a dismissed item back.
void SwitchboardTests::dashboardFeedSharesTheSecondRow() {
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
    QQuickItem *onit = shownItem(w, "dashMoving");
    QVERIFY(feed && onit);
    // the same fixed height, and the row is exactly that tall: no content moves the page
    QTRY_COMPARE(feed->height(), onit->height());
    QTRY_COMPARE(feed->height(), page->property("rowH").toInt());
    QQuickItem *pair = shownItem(w, "dashFeedPair");
    QVERIFY(pair);
    QTRY_COMPARE(pair->height(), page->property("pairH").toDouble());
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
    for (const char *s : {"Feed", "NEEDS A LOOK", "PINNED", "Staging deploy has failed", "Weekend digest", "Release checklist",
                          "Promo products", "Mark all read", "Posted by your agents and automations", "Staging body text."})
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
    page->setProperty("scope", "pj_two");
    QTRY_VERIFY([&] {
        for (int i = beforeScope; i < mw.host.log.size(); ++i)
            if (mw.host.log[i].path.startsWith("/feed") && mw.host.log[i].query.contains("project=pj_two"))
                return true;
        return false;
    }());
    page->setProperty("scope", "");
    QTRY_VERIFY(texts(w).contains("Staging deploy has failed"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    for (const QString &x : mw.warnings)
        QVERIFY2(!x.contains("DashboardPage.qml"), qPrintable(x));
}
