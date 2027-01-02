#include "switchboard_tests.h"

// ---- desktop notifications and the chime (notifier.cpp; Settings → Notifications) ----

// What an inbox item says on the desktop: who wants what, then the project and the detail.
void SwitchboardTests::notifyDescribesEachItem() {
    auto d = [](const QVariantMap &item, const QString &chat = "Fix login", const QString &project = "QualiBooth") {
        return Notifier::describe(item, chat, project);
    };
    Note n = d(inboxItem("ib1", "th_a", "question", {}, "Which  database\nshould I use?"));
    QCOMPARE(n.summary, QString("Fix login asks"));
    QCOMPARE(n.body, QString("QualiBooth · Which database should I use?"));
    QCOMPARE(n.urgency, 1);
    n = d(inboxItem("ib2", "th_a", "approval", {{"action", "push_branch"}, {"repo", "portal"}, {"chat_branch", "sb/fix-login"}, {"branch", "main"}}));
    QCOMPARE(n.summary, QString("Fix login wants to push"));
    QCOMPARE(n.body, QString("QualiBooth · Push sb/fix-login of portal as main"));
    n = d(inboxItem("ib3", "th_a", "approval", {{"action", "open_pull_request"}, {"repo", "portal"}, {"chat_branch", "sb/fix-login"}, {"title", "Fix the login form"}}));
    QCOMPARE(n.summary, QString("Fix login wants to open a pull request"));
    QCOMPARE(n.body, QString("QualiBooth · “Fix the login form” from sb/fix-login in portal"));
    n = d(inboxItem("ib4", "th_a", "approval", {{"action", "tool"}, {"kind", "execute"}, {"title", "Run"}, {"detail", "rm -rf build"}}));
    QCOMPARE(n.summary, QString("Fix login wants to run a command"));
    QCOMPARE(n.body, QString("QualiBooth · rm -rf build"));
    // a connected tool's call: a destructive one is urgent (the inbox's body says "1" or "")
    n = d(inboxItem("ib5", "th_a", "approval", {{"action", "mcp_call"}, {"server_name", "Jira"}, {"tool", "createIssue"}, {"title", "Create an issue"}, {"destructive", ""}}));
    QCOMPARE(n.summary, QString("Fix login wants to use Jira"));
    QCOMPARE(n.body, QString("QualiBooth · Create an issue"));
    QCOMPARE(n.urgency, 1);
    n = d(inboxItem("ib6", "th_a", "approval", {{"action", "mcp_call"}, {"server_name", "Jira"}, {"tool", "deleteIssue"}, {"destructive", "1"}}));
    QCOMPARE(n.body, QString("QualiBooth · deleteIssue"));
    QCOMPARE(n.urgency, 2);
    // a sign-in and an automation's notice have no chat
    n = d(inboxItem("ib7", "", "mcp_auth", {{"action", "mcp_auth"}, {"server_name", "Jira"}, {"reason", "The token expired"}}), "");
    QCOMPARE(n.summary, QString("Jira needs you to sign in again"));
    QCOMPARE(n.body, QString("QualiBooth · The token expired"));
    n = d(inboxItem("ib8", "", "automation", {{"action", "automation_failed"}, {"name", "Nightly report"}, {"error", "No machine is free"}}), "");
    QCOMPARE(n.summary, QString("Automation couldn't start: Nightly report"));
    QCOMPARE(n.body, QString("QualiBooth · No machine is free"));
    // a machine's resource notice without its own title: by kind
    n = d(inboxItem("ib8b", "", "resource", {{"action", "resource_notice"}, {"kind", "browser"}, {"text", "AppArmor restricts user namespaces"}}), "");
    QCOMPARE(n.summary, QString("The browser for agents needs you"));
    QCOMPARE(n.body, QString("QualiBooth · AppArmor restricts user namespaces"));
    n = d(inboxItem("ib9", "th_a", "approval", {{"action", "skill_save"}, {"name", "release-notes"}}));
    QCOMPARE(n.summary, QString("Fix login wants to save a skill"));
    n = d(inboxItem("ib10", "th_a", "approval", {{"action", "automation_save"}, {"op", "edit"}, {"name", "Nightly report"}}));
    QCOMPARE(n.summary, QString("Fix login wants to change an automation"));
    // the main chat is named after its project: the project isn't said twice
    n = d(inboxItem("ib11", "th_main", "question", {}, "Ship it?"), "QualiBooth");
    QCOMPARE(n.summary, QString("QualiBooth asks"));
    QCOMPARE(n.body, QString("Ship it?"));
    // what this app doesn't know yet still says something
    n = d(inboxItem("ib12", "th_a", "approval", {{"action", "something_new"}}));
    QCOMPARE(n.summary, QString("Fix login needs your approval"));
    QCOMPARE(n.body, QString("QualiBooth"));
    n = d(inboxItem("ib13", "", "question", {}, "Which?"), "");
    QCOMPARE(n.summary, QString("An agent asks"));
    // after a restore: the server's words are in "error"
    n = d(inboxItem("ib15", "", "automation", {{"action", "automations_paused"}, {"name", ""}, {"error", "Restored from a backup: switch them back on."}}), "");
    QCOMPARE(n.summary, QString("Automations paused after a restore"));
    QCOMPARE(n.body, QString("QualiBooth · Restored from a backup: switch them back on."));
    // a long question is cut
    n = d(inboxItem("ib14", "th_a", "question", {}, QString(400, 'x')));
    QCOMPARE(n.body.size(), QString("QualiBooth · ").size() + 280);
    QVERIFY(n.body.endsWith(QChar(0x2026)));
}

// Needs you: each inbox item is told once (a reload or a reconnect tells nothing again), what
// waited when the app started isn't news, a burst is one notification with one chime, and an
// item answered anywhere leaves the notification (closed when none is left).
void SwitchboardTests::notifyNeedsYouOnceEach() {
    TempPrefs prefs;
    Backend b("http://127.0.0.1:1");
    seedNotify(b);
    FakeSink sink;
    FakeChime chime;
    Notifier n(&b, &sink, &chime);
    n.setCoalesceMs(0);
    qint64 clock = 1000000;
    n.now = [&clock] { return clock; };
    QCOMPARE(n.mode(), QString("both")); // (the defaults)
    QVERIFY(n.needsYou());
    QVERIFY(!n.finished());
    const QVariantMap a = inboxItem("ib_a", "th_s", "question", {}, "Which database?");
    const QVariantMap push = inboxItem("ib_p", "th_a", "approval", {{"action", "push_branch"}, {"repo", "portal"}, {"chat_branch", "sb/fix-login"}});
    setInbox(b, {a});
    QTest::qWait(30);
    QVERIFY(sink.shown.isEmpty());
    QCOMPARE(chime.plays, 0);
    setInbox(b, {a, push});
    QTRY_COMPARE(sink.shown.size(), 1);
    QCOMPARE(sink.shown[0].second.summary, QString("Fix login wants to push"));
    QCOMPARE(sink.shown[0].second.body, QString("QualiBooth · Push sb/fix-login of portal"));
    QCOMPARE(chime.plays, 1);
    const int key = sink.shown[0].first;
    // the same list again, in another order (a reconnect reloads it)
    setInbox(b, {a, push});
    setInbox(b, {push, a});
    QTest::qWait(30);
    QCOMPARE(sink.shown.size(), 1);
    // two more soon after: the notification on screen takes them in, and no second chime
    clock += 500;
    const QVariantMap q2 = inboxItem("ib_q", "th_main", "question", {}, "Ship it?");
    const QVariantMap auth = inboxItem("ib_m", "", "mcp_auth", {{"action", "mcp_auth"}, {"server_name", "Jira"}, {"reason", "The token expired"}});
    setInbox(b, {a, push, q2, auth});
    QTRY_COMPARE(sink.shown.size(), 2);
    QCOMPARE(sink.shown[1].first, key);
    QCOMPARE(sink.shown[1].second.summary, QString("3 things need you"));
    QCOMPARE(sink.shown[1].second.body, QString("Fix login wants to push\nQualiBooth asks\nJira needs you to sign in again"));
    QCOMPARE(chime.plays, 1);
    // answered (here or on another device): the count follows; the last one closes it
    setInbox(b, {a, q2, auth});
    QTRY_COMPARE(sink.shown.size(), 3);
    QCOMPARE(sink.shown[2].second.summary, QString("2 things need you"));
    setInbox(b, {a});
    QTRY_VERIFY(sink.closedKeys.contains(key));
    QVERIFY(sink.open.isEmpty());
    // later: a notification of its own, and a chime
    clock += 5000;
    setInbox(b, {a, inboxItem("ib_r", "th_a", "question", {}, "Tabs or spaces?")});
    QTRY_COMPARE(sink.shown.size(), 4);
    const int key2 = sink.shown[3].first;
    QVERIFY(key2 != key);
    QCOMPARE(sink.shown[3].second.summary, QString("Fix login asks"));
    QCOMPARE(chime.plays, 2);
    // dismissed on the desktop: the next one is a new notification, the dismissed one isn't told again
    emit sink.closed(key2);
    sink.open.remove(key2);
    clock += 5000;
    setInbox(b, {a, inboxItem("ib_r", "th_a", "question", {}, "Tabs or spaces?"), inboxItem("ib_t", "th_s", "question", {}, "Postgres?")});
    QTRY_COMPARE(sink.shown.size(), 5);
    QVERIFY(sink.shown[4].first != key2);
    QCOMPARE(sink.shown[4].second.summary, QString("Search ideas asks"));
    QCOMPARE(sink.open.size(), 1);
}

// A click brings the window forward on what it told of: one item, its place (as Needs you's
// own link); several, Needs you.
void SwitchboardTests::notifyClickOpensIt() {
    TempPrefs prefs;
    Backend b("http://127.0.0.1:1");
    seedNotify(b);
    FakeSink sink;
    FakeChime chime;
    Notifier n(&b, &sink, &chime);
    n.setCoalesceMs(0);
    QSignalSpy items(&n, &Notifier::openItem), inbox(&n, &Notifier::openInbox);
    setInbox(b, {});
    const QVariantMap push = inboxItem("ib_p", "th_a", "approval", {{"action", "push_branch"}, {"repo", "portal"}, {"chat_branch", "sb/x"}});
    setInbox(b, {push});
    QTRY_COMPARE(sink.shown.size(), 1);
    emit sink.activated(sink.shown[0].first, "token-1");
    QCOMPARE(items.size(), 1);
    QCOMPARE(items[0][0].toMap().value("id").toString(), QString("ib_p"));
    QVERIFY(sink.closedKeys.contains(sink.shown[0].first));
    emit sink.activated(sink.shown[0].first, {}); // (gone: nothing more)
    emit sink.activated(999, {});
    QCOMPARE(items.size() + inbox.size(), 1);
    setInbox(b, {push, inboxItem("ib_2", "th_s", "question", {}, "A?"), inboxItem("ib_3", "th_s", "question", {}, "B?")});
    QTRY_COMPARE(sink.shown.size(), 2);
    QCOMPARE(sink.shown[1].second.summary, QString("2 things need you"));
    emit sink.activated(sink.shown[1].first, {});
    QCOMPARE(inbox.size(), 1);
    QCOMPARE(items.size(), 1);
    // machines' notices are told apart from what needs the user, and lead to the machine
    const auto notice = [](const char *id, const char *title) { return inboxItem(id, "", "resource", {{"machine_id", "m1"}, {"cause", "limit"}, {"title", title}}); };
    const QVariantMap docker = notice("ib_d", "Docker for agents couldn't be prepared on nas"), android = notice("ib_e", "Agents wait for a device on nas");
    setInbox(b, {push, docker, android, inboxItem("ib_4", "th_s", "question", {}, "C?")});
    QTRY_COMPARE(sink.shown.size(), 4);
    QCOMPARE(sink.shown[2].second.summary, QString("Search ideas asks"));
    QCOMPARE(sink.shown[3].second.summary, QString("2 notices from your machines"));
    QCOMPARE(sink.shown[3].second.body, QString("Docker for agents couldn't be prepared on nas\nAgents wait for a device on nas"));
    emit sink.activated(sink.shown[3].first, {});
    QCOMPARE(inbox.size(), 1);
    QCOMPARE(items.size(), 2);
    QCOMPARE(items[1][0].toMap().value("id").toString(), QString("ib_e"));
}

// Nothing is told about the chat shown in the window while the window is in front; opening a
// chat there takes back what was told of it.
void SwitchboardTests::notifySparesTheChatInFront() {
    TempPrefs prefs;
    Backend b("http://127.0.0.1:1");
    seedNotify(b);
    b.m_threadId = "th_a";
    FakeSink sink;
    FakeChime chime;
    Notifier n(&b, &sink, &chime);
    n.setCoalesceMs(0);
    QWindow w;
    w.resize(200, 200);
    w.show();
    w.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&w));
    n.setWindow(&w);
    setInbox(b, {});
    setInbox(b, {inboxItem("ib_1", "th_a", "question", {}, "Which?")});
    QTest::qWait(50);
    QVERIFY(sink.shown.isEmpty());
    QCOMPARE(chime.plays, 0);
    setInbox(b, {inboxItem("ib_1", "th_a", "question", {}, "Which?"), inboxItem("ib_2", "th_s", "question", {}, "Where?")});
    QTRY_COMPARE(sink.shown.size(), 1);
    QCOMPARE(sink.shown[0].second.summary, QString("Search ideas asks"));
    QCOMPARE(chime.plays, 1);
    b.m_threadId = "th_s";
    emit b.threadSelected();
    QTRY_VERIFY(sink.open.isEmpty());
    // the Dashboard in the chat's place: the chat isn't in front
    w.setProperty("view", "dashboard");
    setInbox(b, {inboxItem("ib_1", "th_a", "question", {}, "Which?"), inboxItem("ib_2", "th_s", "question", {}, "Where?"),
                 inboxItem("ib_3", "th_s", "question", {}, "When?")});
    QTRY_COMPARE(sink.shown.size(), 2);
    QCOMPARE(sink.shown[1].second.summary, QString("Search ideas asks"));
}

// Off, Sound only, Notification only, Sound and notification, and the kinds; without a notification service,
// only the chime. The choices are kept, and Test notification does what the mode says.
void SwitchboardTests::notifyModes() {
    TempPrefs prefs;
    Backend b("http://127.0.0.1:1");
    seedNotify(b);
    FakeSink sink;
    FakeChime chime;
    Notifier n(&b, &sink, &chime);
    n.setCoalesceMs(0);
    qint64 clock = 1000000;
    n.now = [&clock] { return clock; };
    QSignalSpy changed(&n, &Notifier::settingsChanged), avail(&n, &Notifier::availableChanged);
    QVariantList inbox;
    int next = 0;
    auto arrive = [&] {
        clock += 5000; // (past the chime's spacing)
        inbox << inboxItem(qPrintable(QString("ib_%1").arg(++next)), "th_s", "question", {}, "Which?");
        setInbox(b, inbox);
        QTest::qWait(30);
    };
    setInbox(b, {});
    n.setMode("off");
    arrive();
    QVERIFY(sink.shown.isEmpty());
    QCOMPARE(chime.plays, 0);
    n.setMode("sound");
    arrive();
    QVERIFY(sink.shown.isEmpty());
    QCOMPARE(chime.plays, 1);
    n.setMode("both");
    arrive();
    QCOMPARE(sink.shown.size(), 1);
    QCOMPARE(chime.plays, 2);
    n.setMode("sound"); // (what's on screen goes)
    QVERIFY(sink.open.isEmpty());
    n.setMode("both");
    sink.setUp(false); // no notification service: the chime alone
    QCOMPARE(avail.size(), 1);
    QVERIFY(!n.available());
    arrive();
    QCOMPARE(sink.shown.size(), 1);
    QCOMPARE(chime.plays, 3);
    sink.setUp(true);
    n.setNeedsYou(false);
    arrive();
    QCOMPARE(sink.shown.size(), 1);
    QCOMPARE(chime.plays, 3);
    n.setMode("loud"); // (not a mode)
    QCOMPARE(n.mode(), QString("both"));
    n.setMode("sound");
    n.setFinished(true);
    QCOMPARE(changed.size(), 8);
    Notifier again(&b, &sink, &chime); // (as the next start reads them)
    QCOMPARE(again.mode(), QString("sound"));
    QVERIFY(!again.needsYou());
    QVERIFY(again.finished());
    again.now = n.now;
    again.test();
    QCOMPARE(chime.plays, 4);
    QCOMPARE(sink.shown.size(), 1);
    again.setMode("both");
    again.test();
    QCOMPARE(chime.plays, 5); // (a test always sounds)
    QCOMPARE(sink.shown.size(), 2);
    QCOMPARE(sink.shown[1].second.summary, QString("Notifications work"));
    again.setMode("off");
    again.test();
    QCOMPARE(chime.plays, 5);
    QCOMPARE(sink.shown.size(), 2);
}

// Notification only: what's told is shown and never heard, an approval request and the test
// too, and with no notification service nothing plays in its place.
void SwitchboardTests::notifyWithoutSound() {
    TempPrefs prefs;
    Backend b("http://127.0.0.1:1");
    seedNotify(b);
    FakeSink sink;
    FakeChime chime;
    Notifier n(&b, &sink, &chime);
    n.setCoalesceMs(0);
    n.setMode("silent");
    QCOMPARE(QSettings().value("notifications/mode").toString(), QString("silent"));
    QCOMPARE(Notifier(&b, &sink, &chime).mode(), QString("silent"));
    setInbox(b, {});
    setInbox(b, {inboxItem("ib_1", "th_s", "question", {}, "Which?")});
    QTRY_COMPARE(sink.shown.size(), 1);
    b.m_approvals = {QVariantMap{{"id", "cf_a"}, {"device_name", "Pixel 9"}, {"status", "pending"}, {"expires_at", QDateTime::currentMSecsSinceEpoch() + 90000}}};
    emit b.approvalsChanged();
    QCOMPARE(sink.shown.size(), 2);
    n.test();
    QCOMPARE(sink.shown.size(), 3);
    n.setMode("both"); // (what's on screen stays: both modes have it)
    QCOMPARE(sink.open.size(), 3);
    n.setMode("silent");
    sink.setUp(false);
    setInbox(b, {inboxItem("ib_2", "th_s", "question", {}, "Where?")});
    QTRY_VERIFY(!n.m_flush.isActive());
    n.test();
    QCOMPARE(sink.shown.size(), 3);
    QCOMPARE(chime.plays, 0);
}

// Everything leaves the screen after 5 s, closed from here, and is told no more: an urgent one,
// an approval request and the test too. News gives one on screen its whole time again, an
// answer doesn't.
void SwitchboardTests::notifyClosesItself() {
    TempPrefs prefs;
    Backend b("http://127.0.0.1:1");
    seedNotify(b);
    FakeSink sink;
    FakeChime chime;
    Notifier n(&b, &sink, &chime);
    n.setCoalesceMs(0);
    const auto timeUp = [&n](int key) { // (its timer, run now instead of waited for)
        QTimer *t = n.m_expiry.value(key);
        QVERIFY(t && t->isActive() && t->isSingleShot());
        QCOMPARE(t->interval(), 5000);
        QMetaObject::invokeMethod(t, "timeout");
    };
    const QVariantMap a = inboxItem("ib_a", "th_a", "approval", {{"action", "mcp_call"}, {"server_name", "Jira"}, {"tool", "deleteIssue"}, {"destructive", "1"}}),
                      q = inboxItem("ib_q", "th_s", "question", {}, "Which?"), r = inboxItem("ib_r", "th_s", "question", {}, "Where?");
    setInbox(b, {});
    setInbox(b, {a});
    QTRY_COMPARE(sink.shown.size(), 1);
    QCOMPARE(sink.shown[0].second.urgency, 2);
    const int key = sink.shown[0].first;
    QPointer<QTimer> first = n.m_expiry.value(key);
    setInbox(b, {a, q});
    QTRY_COMPARE(sink.shown.size(), 2);
    QCOMPARE(sink.shown[1].first, key);
    QTimer *second = n.m_expiry.value(key);
    QVERIFY(second != first);
    QVERIFY(!first || !first->isActive());
    setInbox(b, {q}); // answered: the same time goes on
    QTRY_COMPARE(sink.shown.size(), 3);
    QCOMPARE(n.m_expiry.value(key), second);
    timeUp(key);
    QVERIFY(sink.closedKeys.contains(key));
    QVERIFY(sink.open.isEmpty());
    QVERIFY(n.m_expiry.isEmpty());
    setInbox(b, {q, r}); // the next one tells of itself alone, as a notification of its own
    QTRY_COMPARE(sink.shown.size(), 4);
    QVERIFY(sink.shown[3].first != key);
    QCOMPARE(sink.shown[3].second.summary, QString("Search ideas asks"));
    emit sink.closed(sink.shown[3].first); // (dismissed: no timer is left behind)
    sink.open.clear();
    QVERIFY(n.m_expiry.isEmpty());

    b.m_approvals = {QVariantMap{{"id", "cf_a"}, {"device_name", "Pixel 9"}, {"status", "pending"}, {"expires_at", QDateTime::currentMSecsSinceEpoch() + 90000}}};
    emit b.approvalsChanged();
    QCOMPARE(sink.open.size(), 1);
    timeUp(sink.shown.last().first);
    QVERIFY(sink.open.isEmpty());
    emit b.approvalsChanged();
    QVERIFY(sink.open.isEmpty()); // (still waiting, told once)

    n.setFinished(true);
    setInbox(b, {});
    emit b.eventReceived(streamEvent(50, "run_finished", "th_s"));
    QTRY_COMPARE(sink.open.size(), 1);
    timeUp(sink.shown.last().first);
    n.test();
    QCOMPARE(sink.open.size(), 1);
    timeUp(sink.shown.last().first);
    QVERIFY(sink.open.isEmpty());
    QVERIFY(n.m_expiry.isEmpty());
}

// Agent finished: a chat the user started ends its turn, unless it asks something (Needs you
// says that), its agents still work, it was a compaction or a replay (or ended over 10 minutes
// ago), or it works again.
void SwitchboardTests::notifyAgentFinished() {
    TempPrefs prefs;
    Backend b("http://127.0.0.1:1");
    seedNotify(b);
    FakeSink sink;
    FakeChime chime;
    Notifier n(&b, &sink, &chime);
    n.setCoalesceMs(0);
    qint64 clock = 1000000;
    n.now = [&clock] { return clock; };
    QSignalSpy chats(&n, &Notifier::openChat);
    setInbox(b, {});
    emit b.eventReceived(streamEvent(10, "assistant_text", "th_s", {{"text", "Here are three\nideas."}}));
    emit b.eventReceived(streamEvent(11, "run_finished", "th_s"));
    QTest::qWait(30);
    QVERIFY(sink.shown.isEmpty()); // (off by default)
    n.setFinished(true);
    n.setNeedsYou(false);
    emit b.eventReceived(streamEvent(12, "run_finished", "th_s"));
    QTRY_COMPARE(sink.shown.size(), 1);
    QCOMPARE(sink.shown[0].second.summary, QString("Search ideas finished"));
    QCOMPARE(sink.shown[0].second.body, QString("QualiBooth · Here are three ideas."));
    QCOMPARE(chime.plays, 1);
    clock += 5000;
    emit b.eventReceived(streamEvent(12, "run_finished", "th_s"));                       // a replay
    emit b.eventReceived(streamEvent(13, "run_finished", "th_a"));                       // an agent's turn
    emit b.eventReceived(streamEvent(14, "run_finished", "th_main", {{"compact", true}})); // a compaction
    QVariantMap busy = b.m_threads.value("th_a").toMap();
    busy.insert("status", "running");
    b.m_threads.insert("th_a", busy);
    emit b.eventReceived(streamEvent(15, "run_finished", "th_main")); // its agent still works
    QTest::qWait(30);
    QCOMPARE(sink.shown.size(), 1);
    busy.insert("status", "idle");
    b.m_threads.insert("th_a", busy);
    setInbox(b, {inboxItem("ib_1", "th_main", "question", {}, "Ship it?")});
    emit b.eventReceived(streamEvent(16, "run_finished", "th_main")); // it asks something
    QTest::qWait(30);
    QCOMPARE(sink.shown.size(), 1);
    setInbox(b, {});
    n.setCoalesceMs(200);
    emit b.eventReceived(streamEvent(17, "run_finished", "th_main"));
    emit b.eventReceived(streamEvent(18, "run_started", "th_main")); // working again before it was told
    QTest::qWait(400);
    QCOMPARE(sink.shown.size(), 1);
    n.setCoalesceMs(0);
    QVariantMap stale = streamEvent(19, "run_finished", "th_main");
    stale.insert("ts", clock - 11 * 60 * 1000); // (the replay after a sleep: old news)
    emit b.eventReceived(stale);
    QTest::qWait(30);
    QCOMPARE(sink.shown.size(), 1);
    QVariantMap fresh = streamEvent(20, "run_finished", "th_main");
    fresh.insert("ts", clock - 5000);
    emit b.eventReceived(fresh);
    QTRY_COMPARE(sink.shown.size(), 2);
    QCOMPARE(sink.shown[1].first, sink.shown[0].first); // (taken into the one on screen)
    QCOMPARE(sink.shown[1].second.summary, QString("2 chats finished"));
    QCOMPARE(sink.shown[1].second.body, QString("Search ideas\nQualiBooth"));
    QCOMPARE(chime.plays, 2);
    emit sink.activated(sink.shown[1].first, {});
    QCOMPARE(chats.size(), 1); // (the latest)
    QCOMPARE(chats[0][0].toString(), QString("pj"));
    QCOMPARE(chats[0][1].toString(), QString("th_main"));
    // a turn that failed on its model (its error comes before its run_finished): the chat waits
    // for the model and carries on by itself, not finished (CHAT-018); its next turn is news again
    clock += 5000;
    const int shown = sink.shown.size();
    emit b.eventReceived(streamEvent(30, "error", "th_s", {{"kind", "model_unreachable"}, {"message", "The model couldn't be reached (EOF)."}}));
    emit b.eventReceived(streamEvent(31, "run_finished", "th_s", {{"stop_reason", "error"}}));
    QTest::qWait(30);
    QCOMPARE(sink.shown.size(), shown);
    emit b.eventReceived(streamEvent(32, "run_started", "th_s"));
    emit b.eventReceived(streamEvent(33, "run_finished", "th_s"));
    QTRY_COMPARE(sink.shown.size(), shown + 1);
    // waiting again without a line (its record says so): not finished either
    QVariantMap waiting = b.m_threads.value("th_s").toMap();
    waiting.insert("status", "error");
    waiting.insert("model_wait", QVariantMap{{"since", 1}, {"error", "EOF"}});
    b.m_threads.insert("th_s", waiting);
    emit b.eventReceived(streamEvent(34, "run_finished", "th_s", {{"stop_reason", "error"}}));
    QTest::qWait(30);
    QCOMPARE(sink.shown.size(), shown + 1);
    // woken, failed again: no line, and whether it waits is still being read when its turn
    // ends. It is held until the record says, then not told (it waits)
    waiting.remove("model_wait");
    b.m_threads.insert("th_s", waiting);
    emit b.eventReceived(streamEvent(35, "run_started", "th_s"));
    b.m_modelWaitAsking.insert("th_s", 1); // (its record's read on its way)
    emit b.eventReceived(streamEvent(36, "run_finished", "th_s", {{"stop_reason", "error"}}));
    QTest::qWait(60);
    QCOMPARE(sink.shown.size(), shown + 1);
    QVERIFY(n.m_newDone.contains("th_s")); // (held)
    waiting.insert("model_wait", QVariantMap{{"since", 1}, {"error", "EOF"}});
    waiting.insert("status", "error");
    b.m_threads.insert("th_s", waiting);
    b.m_modelWaitAsking.remove("th_s");
    QTRY_VERIFY(n.m_newDone.isEmpty());
    QCOMPARE(sink.shown.size(), shown + 1);
    // and one whose record says it failed is told then
    waiting.remove("model_wait");
    b.m_threads.insert("th_s", waiting);
    emit b.eventReceived(streamEvent(37, "run_started", "th_s"));
    b.m_modelWaitAsking.insert("th_s", 2);
    emit b.eventReceived(streamEvent(38, "run_finished", "th_s", {{"stop_reason", "error"}}));
    QTest::qWait(60);
    QCOMPARE(sink.shown.size(), shown + 1);
    b.m_modelWaitAsking.remove("th_s");
    QTRY_COMPARE(sink.shown.size(), shown + 2);
    QCOMPARE(sink.shown.last().second.summary, QString("Search ideas finished"));
    // a coordinator whose agent waits for its model isn't finished: the agent carries on by itself
    clock += 5000;
    QVariantMap agent = b.m_threads.value("th_a").toMap();
    agent.insert("status", "error");
    agent.insert("model_wait", QVariantMap{{"since", 1}, {"error", "EOF"}});
    b.m_threads.insert("th_a", agent);
    emit b.eventReceived(streamEvent(39, "run_finished", "th_main"));
    QTest::qWait(60);
    QCOMPARE(sink.shown.size(), shown + 2);
    agent.remove("model_wait");
    agent.insert("status", "idle");
    b.m_threads.insert("th_a", agent);
    // a wait given up (6 hours): the chat failed after all, told once as that; an agent's and
    // an archived chat's aren't
    waiting.insert("model_wait", QVariantMap{{"since", 1}, {"error", "EOF"}});
    b.m_threads.insert("th_s", waiting);
    emit b.eventReceived(streamEvent(40, "error", "th_s", {{"kind", "model_unreachable"}, {"message", "The model couldn't be reached (EOF)."}}));
    emit b.eventReceived(streamEvent(41, "run_finished", "th_s", {{"stop_reason", "error"}}));
    QTest::qWait(60);
    QCOMPARE(sink.shown.size(), shown + 2);
    waiting.remove("model_wait");
    b.m_threads.insert("th_s", waiting);
    emit b.modelWaitEnded("th_s");
    emit b.modelWaitEnded("th_a");
    QTRY_COMPARE(sink.shown.size(), shown + 3);
    QCOMPARE(sink.shown.last().second.summary, QString("Search ideas failed"));
    QVERIFY(sink.shown.last().second.body.endsWith("Its model couldn't be reached"));
    QTest::qWait(60);
    QCOMPARE(sink.shown.size(), shown + 3);
    // the ChatGPT plan stopped it: it failed, and why
    emit b.eventReceived(streamEvent(42, "run_started", "th_s"));
    emit b.eventReceived(streamEvent(43, "error", "th_s", {{"kind", "plan_limit"}, {"message", "Usage limit reached: …"}}));
    emit b.eventReceived(streamEvent(44, "run_finished", "th_s", {{"stop_reason", "error"}}));
    QTRY_COMPARE(sink.shown.size(), shown + 4);
    QCOMPARE(sink.shown.last().second.summary, QString("Search ideas failed"));
    QVERIFY(sink.shown.last().second.body.endsWith("Your ChatGPT plan reached a usage limit"));
    waiting.insert("archived", true);
    b.m_threads.insert("th_s", waiting);
    emit b.modelWaitEnded("th_s");
    QTest::qWait(60);
    QCOMPARE(sink.shown.size(), shown + 4);
}

// A chat woken for its model whose turn failed again, as the server says it: status running,
// then error (no model_wait on it, no line), then run_finished. Its record says it waits, so
// it isn't told as finished, however the answer and the flush fall.
void SwitchboardTests::notifyHeldWhileRecordIsRead() {
    TempPrefs prefs;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/threads/th_s") {
            out = R"({"thread":{"id":"th_s","status":"error","model_wait":{"since":1,"error":"EOF"}},"todos":[]})";
            return true;
        }
        return false;
    };
    Backend b(host.url());
    seedNotify(b);
    FakeSink sink;
    FakeChime chime;
    Notifier n(&b, &sink, &chime);
    n.setCoalesceMs(0); // (the flush comes before the record's answer)
    qint64 clock = 1000000;
    n.now = [&clock] { return clock; };
    n.setFinished(true);
    setInbox(b, {});
    auto send = [&](qint64 id, const char *type, const QVariantMap &p = {}) {
        QVariantMap ev = streamEvent(id, type, "th_s", p);
        ev.insert("ts", clock);
        b.handleEvent(ev);
    };
    send(50, "run_started");
    send(51, "status", {{"status", "running"}});
    send(52, "status", {{"status", "error"}});
    send(53, "run_finished", {{"stop_reason", "error"}});
    QVERIFY(b.modelWaitPending("th_s"));
    QTRY_VERIFY(!b.modelWaitPending("th_s"));
    QCOMPARE(b.chatState("th_s"), QString("waiting"));
    QTRY_VERIFY(n.m_newDone.isEmpty());
    QTest::qWait(50);
    QVERIFY(sink.shown.isEmpty());
}

// Notify's arguments in the specification's types (susssasa{sv}i): what the bus can't see
// from here, since the tests have no notification service.
void SwitchboardTests::notifyDBusArguments() {
    const QVariantList a = DBusNotifications::notifyArgs(Note{"Fix login asks", "QualiBooth · <b>&</b>", 2}, 7, true, true, "switchboard");
    QCOMPARE(a.size(), 8);
    QString signature;
    for (const QVariant &v : a)
        signature += QString::fromLatin1(QDBusMetaType::typeToSignature(v.metaType()));
    QCOMPARE(signature, QString("susssasa{sv}i"));
    QCOMPARE(a[0].toString(), QString("Switchboard"));
    QCOMPARE(a[1].toUInt(), 7u);
    QCOMPARE(a[2].toString(), QString("switchboard"));
    QCOMPARE(a[3].toString(), QString("Fix login asks"));
    QCOMPARE(a[4].toString(), QString("QualiBooth · &lt;b&gt;&amp;&lt;/b&gt;")); // (markup: shown as written)
    QCOMPARE(a[5].toStringList(), (QStringList{"default", "Open"}));
    QCOMPARE(a[7].toInt(), 5000);
    const QVariantMap h = a[6].toMap();
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(h.value("urgency").metaType())), QByteArray("y"));
    QCOMPARE(h.value("urgency").value<uchar>(), uchar(2));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(h.value("sender-pid").metaType())), QByteArray("x"));
    QCOMPARE(h.value("sender-pid").toLongLong(), QCoreApplication::applicationPid());
    QCOMPARE(h.value("desktop-entry").toString(), QString("switchboard"));
    QVERIFY(h.value("suppress-sound").toBool());
    QVERIFY(!h.contains("omarchy-sticky"));
    QVERIFY(!h.contains("image-path"));
    // a service without markup or actions; the icon as a picture (not installed)
    const QVariantList p = DBusNotifications::notifyArgs(Note{"x", "a<b"}, 0, false, false, {}, "/tmp/switchboard.svg");
    QCOMPARE(p[4].toString(), QString("a<b"));
    QVERIFY(p[5].toStringList().isEmpty());
    QCOMPARE(p[2].toString(), QString());
    QCOMPARE(p[6].toMap().value("image-path").toString(), QString("/tmp/switchboard.svg"));
    QCOMPARE(p[6].toMap().value("urgency").value<uchar>(), uchar(1));
}

// No session bus (as in CI): no notification service, so only the chime; nothing breaks.
void SwitchboardTests::notifyWithoutSessionBus() {
    if (QDBusConnection::sessionBus().isConnected())
        QSKIP("a session bus is here: this is the case of a desktop without one");
    TempPrefs prefs;
    DBusNotifications dbus;
    QVERIFY(!dbus.available());
    dbus.show(1, Note{"x", "y"});
    dbus.close(1);
    Backend b("http://127.0.0.1:1");
    seedNotify(b);
    FakeChime chime;
    Notifier n(&b, &dbus, &chime);
    n.setCoalesceMs(0);
    QCOMPARE(n.mode(), QString("both"));
    QVERIFY(!n.available());
    setInbox(b, {});
    setInbox(b, {inboxItem("ib_1", "th_s", "question", {}, "Which?")});
    QTRY_COMPARE(chime.plays, 1);
}

// The chime, made here: a short 16-bit mono WAV, from silence to silence, at -6 dBFS.
void SwitchboardTests::notifyChimeSound() {
    const QByteArray w = Chime::wav();
    auto u16 = [&w](int at) { return qFromLittleEndian<quint16>(w.constData() + at); };
    auto u32 = [&w](int at) { return qFromLittleEndian<quint32>(w.constData() + at); };
    QCOMPARE(w.left(4), QByteArray("RIFF"));
    QCOMPARE(w.mid(8, 8), QByteArray("WAVEfmt "));
    QCOMPARE(u32(4), quint32(w.size() - 8));
    QCOMPARE(u16(20), quint16(1)); // PCM
    QCOMPARE(u16(22), quint16(1)); // mono
    QCOMPARE(u32(24), quint32(44100));
    QCOMPARE(u16(34), quint16(16));
    QCOMPARE(w.mid(36, 4), QByteArray("data"));
    const int bytes = int(u32(40));
    QCOMPARE(bytes, w.size() - 44);
    const int frames = bytes / 2;
    QVERIFY(qAbs(frames / 44100.0 - 0.7) < 0.01);
    auto sample = [&](int i) { return qFromLittleEndian<qint16>(w.constData() + 44 + 2 * i); };
    QCOMPARE(sample(0), qint16(0));
    QCOMPARE(sample(frames - 1), qint16(0));
    int peak = 0;
    for (int i = 0; i < frames; ++i)
        peak = std::max(peak, std::abs(int(sample(i))));
    QVERIFY2(peak > 15000 && peak <= 16384, qPrintable(QString::number(peak)));
    QCOMPARE(Chime::wav(), w); // (the same every time: written to the cache once)
}

// The ids seen don't grow without end: those that left the inbox long ago go, those still in
// it stay (so nothing is told twice), however long the app runs.
void SwitchboardTests::notifyKnownIdsStayBounded() {
    TempPrefs prefs;
    Backend b("http://127.0.0.1:1");
    seedNotify(b);
    FakeSink sink;
    FakeChime chime;
    Notifier n(&b, &sink, &chime);
    n.setCoalesceMs(0);
    const QVariantMap keep = inboxItem("ib_keep", "th_s", "question", {}, "Still waiting?");
    setInbox(b, {keep}); // (what waited at the start)
    n.setMode("off");
    QVariantList last;
    int next = 0;
    for (int round = 0; round < Notifier::KnownMax / 100 + 6; ++round) {
        last = {keep};
        for (int i = 0; i < 100; ++i)
            last << inboxItem(qPrintable(QString("ib_%1").arg(++next)), "th_a", "question", {}, "Which?");
        setInbox(b, last); // (the round before was answered)
    }
    QTest::qWait(30);
    QVERIFY2(next > Notifier::KnownMax, qPrintable(QString::number(next)));
    QCOMPARE(n.m_known.size(), qsizetype(Notifier::KnownMax));
    QCOMPARE(n.m_knownOrder.size(), n.m_known.size());
    QVERIFY(n.m_known.contains("ib_keep"));                        // the oldest of all, but still in the inbox
    QVERIFY(n.m_known.contains(QString("ib_%1").arg(next)));       // the newest
    QVERIFY(!n.m_known.contains("ib_1"));                          // answered long ago
    n.setMode("both");
    setInbox(b, last); // a reload: all of it was seen
    QTest::qWait(30);
    QVERIFY(sink.shown.isEmpty());
    QCOMPARE(chime.plays, 0);
    last << inboxItem("ib_new", "th_s", "question", {}, "And this?");
    setInbox(b, last);
    QTRY_COMPARE(sink.shown.size(), 1);
    QCOMPARE(sink.shown[0].second.summary, QString("Search ideas asks"));
}

// A finished chat that was deleted: its notification goes with it, and a click on one whose
// chat is gone (deleted without its event: a resync) opens nothing, never an empty project.
void SwitchboardTests::notifyForgetsADeletedChat() {
    TempPrefs prefs;
    Backend b("http://127.0.0.1:1");
    seedNotify(b);
    FakeSink sink;
    FakeChime chime;
    Notifier n(&b, &sink, &chime);
    n.setCoalesceMs(0);
    qint64 clock = 1000000;
    n.now = [&clock] { return clock; };
    n.setFinished(true);
    QSignalSpy chats(&n, &Notifier::openChat);
    setInbox(b, {});
    emit b.eventReceived(streamEvent(30, "run_finished", "th_s"));
    QTRY_COMPARE(sink.shown.size(), 1);
    QCOMPARE(sink.open.size(), 1);
    emit b.eventReceived(QVariantMap{{"id", 31}, {"type", "thread_deleted"}, {"payload", QVariantMap{{"id", "th_s"}}}});
    QVERIFY(sink.open.isEmpty());
    clock += 5000;
    emit b.eventReceived(streamEvent(32, "run_finished", "th_main"));
    QTRY_COMPARE(sink.shown.size(), 2);
    const int key = sink.shown[1].first;
    b.m_threads.remove("th_main");
    emit sink.activated(key, {});
    QVERIFY(sink.closedKeys.contains(key));
    QCOMPARE(chats.size(), 0);
    // two finished, the later one gone: the click opens the one that's left
    seedNotify(b);
    clock += 5000;
    emit b.eventReceived(streamEvent(33, "run_finished", "th_s"));
    emit b.eventReceived(streamEvent(34, "run_finished", "th_main"));
    QTRY_COMPARE(sink.shown.size(), 3);
    QCOMPARE(sink.shown[2].second.summary, QString("2 chats finished"));
    b.m_threads.remove("th_main");
    emit sink.activated(sink.shown[2].first, {});
    QCOMPARE(chats.size(), 1);
    QCOMPARE(chats[0][0].toString(), QString("pj"));
    QCOMPARE(chats[0][1].toString(), QString("th_s"));
}

// The freedesktop service over a real bus (one of the test's own, with a stand-in service):
// what Notify carries, replaces_id, a click with its activation token, closing, a
// notification dismissed while its replacement is on its way, and a service that quits and
// another that starts. No call is left pending.
void SwitchboardTests::notifyOverDBus() {
    TestPaths paths;
    PrivateBus bus;
    if (!bus.start()) {
        if (qEnvironmentVariableIsSet("CI"))
            QFAIL("dbus-daemon didn't start: the D-Bus side of notifications isn't tested");
        QSKIP("no working dbus session bus here");
    }
    QDBusConnection svc = QDBusConnection::connectToBus(bus.address, "sb-test-service");
    QDBusConnection app = QDBusConnection::connectToBus(bus.address, "sb-test-app");
    QVERIFY(svc.isConnected() && app.isConnected());
    const QString name = "org.freedesktop.Notifications";
    FakeNotificationService fake;
    QVERIFY(svc.registerObject("/org/freedesktop/Notifications", &fake, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    auto pending = [](DBusNotifications &d) { return int(d.findChildren<QDBusPendingCallWatcher *>().size()); };

    // no service yet: unavailable, and nothing is sent; then one starts
    DBusNotifications dbus(app);
    QSignalSpy avail(&dbus, &NotificationSink::availableChanged), closed(&dbus, &NotificationSink::closed),
        activated(&dbus, &NotificationSink::activated);
    QVERIFY(!dbus.available());
    dbus.show(1, Note{"x", "y"});
    QVERIFY(dbus.m_entries.isEmpty());
    QVERIFY(svc.registerService(name));
    QTRY_VERIFY(dbus.available());
    QCOMPARE(avail.size(), 1);

    // shown, and shown again before the first one's id is known: the second replaces it
    dbus.show(1, Note{"Fix login asks", "QualiBooth · a <b> & c"});
    dbus.show(1, Note{"2 things need you", "Fix login asks\nSearch ideas asks", 2});
    QTRY_COMPARE(fake.sent.size(), 2);
    QCOMPARE(fake.sent[0].replaces, 0u);
    QCOMPARE(fake.sent[0].summary, QString("Fix login asks"));
    QCOMPARE(fake.sent[0].body, QString("QualiBooth · a &lt;b&gt; &amp; c"));
    QCOMPARE(fake.sent[0].actions, (QStringList{"default", "Open"}));
    QCOMPARE(fake.sent[0].timeout, 5000);
    QCOMPARE(fake.sent[0].hints.value("urgency").toInt(), 1);
    QVERIFY(fake.sent[0].hints.value("suppress-sound").toBool());
    QCOMPARE(fake.sent[0].hints.value("desktop-entry").toString(), QString("switchboard"));
    QCOMPARE(fake.sent[0].hints.value("sender-pid").toLongLong(), QCoreApplication::applicationPid());
    const uint id = fake.sent[0].id;
    QVERIFY(id != 0);
    QCOMPARE(fake.sent[1].replaces, id);
    QCOMPARE(fake.sent[1].summary, QString("2 things need you"));
    QCOMPARE(fake.sent[1].hints.value("urgency").toInt(), 2);
    QTRY_COMPARE(pending(dbus), 0);

    // a click: the token that came just before it goes with it; another app's notification
    // and another action are nobody's business here
    emit fake.ActivationToken(9999, "not-ours");
    emit fake.ActionInvoked(9999, "default");
    emit fake.ActionInvoked(id, "snooze");
    emit fake.ActivationToken(id, "token-1");
    emit fake.ActionInvoked(id, "default");
    QTRY_COMPARE(activated.size(), 1);
    QCOMPARE(activated[0][0].toInt(), 1);
    QCOMPARE(activated[0][1].toString(), QString("token-1"));
    QVERIFY(dbus.m_tokens.isEmpty());
    dbus.close(1);
    QTRY_COMPARE(fake.closed, (QList<uint>{id}));
    QTest::qWait(50);
    QCOMPARE(closed.size(), 0); // (closed from here: nothing to tell)
    QCOMPARE(activated.size(), 1);

    // dismissed on the desktop
    dbus.show(2, Note{"x", "y"});
    QTRY_COMPARE(fake.sent.size(), 3);
    emit fake.NotificationClosed(fake.sent[2].id, 2);
    QTRY_COMPARE(closed.size(), 1);
    QCOMPARE(closed[0][0].toInt(), 2);
    QVERIFY(dbus.m_entries.isEmpty());

    // dismissed while its replacement is on its way: the service shows that one as new, and
    // it's still this notification (a click works, and it can be closed)
    dbus.show(3, Note{"x", "y"});
    QTRY_COMPARE(fake.sent.size(), 4);
    const uint first = fake.sent[3].id;
    QTRY_COMPARE(dbus.m_entries.value(3).id, first);
    fake.dismissOnReplace = true;
    dbus.show(3, Note{"x", "z"});
    QTRY_COMPARE(fake.sent.size(), 5);
    fake.dismissOnReplace = false;
    const uint second = fake.sent[4].id;
    QVERIFY(second != first);
    QTRY_COMPARE(dbus.m_entries.value(3).id, second);
    QCOMPARE(closed.size(), 1);
    emit fake.ActionInvoked(second, "default");
    QTRY_COMPARE(activated.size(), 2);
    QCOMPARE(activated[1][0].toInt(), 3);
    QCOMPARE(activated[1][1].toString(), QString());
    dbus.close(3);
    QTRY_VERIFY(fake.closed.contains(second));

    // closed before its id is known: closed once it is
    dbus.show(4, Note{"x", "y"});
    dbus.close(4);
    QTRY_COMPARE(fake.sent.size(), 6);
    QTRY_VERIFY(fake.closed.contains(fake.sent[5].id));
    QVERIFY(dbus.m_entries.isEmpty());
    QCOMPARE(closed.size(), 1);

    // the service quits: what it showed is gone, and nothing is sent to nobody
    dbus.show(5, Note{"x", "y"});
    QTRY_COMPARE(fake.sent.size(), 7);
    QTRY_VERIFY(dbus.m_entries.value(5).id != 0);
    QVERIFY(svc.unregisterService(name));
    QTRY_VERIFY(!dbus.available());
    QCOMPARE(closed.size(), 2);
    QCOMPARE(closed[1][0].toInt(), 5);
    dbus.show(6, Note{"x", "y"});
    QVERIFY(dbus.m_entries.isEmpty());

    // another one starts, without markup or actions: plain text, no action, a new id
    fake.caps = QStringList{"body"};
    QVERIFY(svc.registerService(name));
    QTRY_VERIFY(dbus.available());
    dbus.show(7, Note{"x", "a<b"});
    QTRY_COMPARE(fake.sent.size(), 8);
    QCOMPARE(fake.sent[7].replaces, 0u);
    QCOMPARE(fake.sent[7].body, QString("a<b"));
    QVERIFY(fake.sent[7].actions.isEmpty());
    QCOMPARE(closed.size(), 2);
    QTRY_COMPARE(pending(dbus), 0);
}

// The cache's files (the chime, the icon's copy) are written whole or not at all, only when
// they differ, and over a read-only copy an older build left.
void SwitchboardTests::notifyCacheFileIsWrittenWhole() {
    QTemporaryDir dir;
    const QString path = dir.filePath("chime.wav");
    auto read = [&path] {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(unreadable)");
    };
    QVERIFY(writeCacheFile(path, "abc"));
    QCOMPARE(read(), QByteArray("abc"));
    QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner)); // (as a copy out of the app's resources)
    QVERIFY(writeCacheFile(path, "abc"));
    QVERIFY(writeCacheFile(path, "abcd"));
    QCOMPARE(read(), QByteArray("abcd"));
    QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList{"chime.wav"}); // (no temporary file left)
    QVERIFY(!writeCacheFile(dir.filePath("none/chime.wav"), "abc"));
}

// The chime's player where there's no sound output (as in CI): it's made, its file is in
// the cache as the app makes it, and playing does nothing rather than fail. Two at once (two
// windows starting together) end with the same whole file.
void SwitchboardTests::notifyChimeWithoutSoundOutput() {
    TestPaths paths;
    const QString path = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/chime.wav";
    QFile::remove(path);
    SoundChime one, two;
    QFile f(path);
    QVERIFY2(f.open(QIODevice::ReadOnly), qPrintable(path));
    QCOMPARE(f.readAll(), Chime::wav());
    if (!QMediaDevices::defaultAudioOutput().isNull())
        QSKIP("a sound output is here: playing would be heard (the case is a computer without one)");
    one.play();
    one.play();
    two.play();
    QTest::qWait(300); // (loaded meanwhile: the queued play finds no output either)
    one.play();
}

// Settings → Notifications in the window: the choice and the switches set the notifier (kept
// in this window's preferences), Test notification follows the mode, and without a
// notification service a note says only the sound plays.
void SwitchboardTests::notifySettingsPane() {
    MainWindowHarness h;
    QVERIFY(h.ready);
    seedWindow(h.backend, h.pid);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = h.open(engine);
    QVERIFY(w);
    QObject *settings = w->findChild<QObject *>("settings");
    QVERIFY(settings);
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 9));
    auto *pane = w->findChild<QQuickItem *>("notificationsPane");
    QVERIFY(pane);
    QTRY_VERIFY(pane->isVisible());
    auto texts = [&] {
        QStringList out;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems())
                if (c->isVisible()) {
                    if (c->inherits("QQuickText"))
                        out << c->property("text").toString();
                    walk(c);
                }
        };
        walk(pane);
        return out;
    };
    for (const char *t : {"Notify me", "Notifications", "Needs you", "Agent finished", "Test notification", "Shows a notification and plays the chime."})
        QVERIFY2(texts().contains(t), qPrintable(t + QString(" in ") + texts().join(" | ")));
    auto *mode = w->findChild<QQuickItem *>("notifyMode");
    QVERIFY(mode);
    QCOMPARE(mode->property("currentIndex").toInt(), 3); // Sound and notification
    // what a screen reader is told: each control's name, kind and state
    QAccessibleInterface *modeA = QAccessible::queryAccessibleInterface(mode);
    QVERIFY(modeA);
    QCOMPARE(modeA->text(QAccessible::Name), QString("Notifications: Sound and notification"));
    QMetaObject::invokeMethod(mode, "activated", Q_ARG(int, 1));
    QCOMPARE(h.notifier->mode(), QString("sound"));
    QCOMPARE(QSettings().value("notifications/mode").toString(), QString("sound"));
    QTRY_VERIFY(texts().contains("Plays the chime."));
    auto *finished = w->findChild<QQuickItem *>("notifyFinished");
    QVERIFY(finished && !finished->property("checked").toBool());
    QAccessibleInterface *finishedA = QAccessible::queryAccessibleInterface(finished);
    QVERIFY(finishedA);
    QCOMPARE(finishedA->role(), QAccessible::CheckBox);
    QCOMPARE(finishedA->text(QAccessible::Name), QString("Agent finished"));
    QVERIFY(finishedA->state().checkable && !finishedA->state().checked);
    QAccessibleInterface *needsA = QAccessible::queryAccessibleInterface(w->findChild<QQuickItem *>("notifyNeedsYou"));
    QVERIFY(needsA);
    QCOMPARE(needsA->text(QAccessible::Name), QString("Needs you"));
    QVERIFY(needsA->state().checked);
    QMetaObject::invokeMethod(finished, "flip");
    QVERIFY(h.notifier->finished());
    QTRY_VERIFY(finished->property("checked").toBool());
    QTRY_VERIFY(finishedA->state().checked);
    auto *test = w->findChild<QQuickItem *>("notifyTest");
    QVERIFY(test);
    QAccessibleInterface *testA = QAccessible::queryAccessibleInterface(test);
    QVERIFY(testA);
    QCOMPARE(testA->role(), QAccessible::Button);
    QCOMPARE(testA->text(QAccessible::Name), QString("Test notification"));
    QMetaObject::invokeMethod(test, "clicked");
    QCOMPARE(h.chime.plays, 1);
    QVERIFY(h.sink.shown.isEmpty());
    // Sound and notification, with no notification service: the note
    auto *note = w->findChild<QQuickItem *>("notifyUnavailable");
    QVERIFY(note);
    QMetaObject::invokeMethod(mode, "activated", Q_ARG(int, 3));
    QVERIFY(!note->isVisible());
    h.sink.setUp(false);
    QTRY_VERIFY(note->isVisible());
    QVERIFY(texts().contains("No notification service answers on this desktop, so only the sound plays."));
    QMetaObject::invokeMethod(mode, "activated", Q_ARG(int, 2));
    QCOMPARE(h.notifier->mode(), QString("silent"));
    QTRY_VERIFY(texts().contains("No notification service answers on this desktop, so nothing shows."));
    QMetaObject::invokeMethod(mode, "activated", Q_ARG(int, 3));
    h.sink.setUp(true);
    QTRY_VERIFY(!note->isVisible());
    h.shot(w, "settings-notifications");
    QMetaObject::invokeMethod(test, "clicked");
    QCOMPARE(h.sink.shown.size(), 1);
    QCOMPARE(h.sink.shown[0].second.summary, QString("Notifications work"));
    // Off: the kinds and the test are off with it
    QMetaObject::invokeMethod(mode, "activated", Q_ARG(int, 0));
    QCOMPARE(h.notifier->mode(), QString("off"));
    QTRY_VERIFY(!test->property("enabled").toBool());
    QVERIFY(!finished->isEnabled());
    QStringList own;
    for (const QString &x : h.warnings)
        if (x.contains("NotificationsPane") || x.contains("Settings.qml") || x.contains("Main.qml"))
            own << x;
    QVERIFY2(own.isEmpty(), qPrintable(own.join("\n")));
}

// A click on a notification in the window: an item opens its chat (Needs you's own route),
// several open Needs you, a finished chat opens that chat.
void SwitchboardTests::notifyClickInTheWindow() {
    MainWindowHarness h;
    QVERIFY(h.ready);
    seedWindow(h.backend, h.pid);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = h.open(engine);
    QVERIFY(w);
    QCOMPARE(h.backend.threadId(), QString("main"));
    QQuickItem *inbox = w->findChild<QQuickItem *>("needsYou");
    QVERIFY(inbox);
    emit h.notifier->openItem(h.backend.m_inbox.first().toMap());
    QTRY_VERIFY(inbox->isVisible());
    QCOMPARE(inbox->property("markId").toString(), QString("ib1"));
    QCOMPARE(h.backend.threadId(), QString("main"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!inbox->isVisible());
    emit h.notifier->openInbox();
    QTRY_VERIFY(inbox->isVisible());
    emit h.notifier->openChat(h.pid, "h2");
    QTRY_COMPARE(h.backend.threadId(), QString("h2"));
    QTRY_VERIFY(!inbox->isVisible());
}
