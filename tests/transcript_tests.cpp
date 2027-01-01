#include "switchboard_tests.h"

// The stepper shows a chat's id in a todo as a link by its title (re-rendered when the
// title arrives), the ribbon its title as text; clicking the link opens the chat.
void SwitchboardTests::todoPanelLinksChatTitles() {
    QmlHarness h(420, 400);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    h.view.rootContext()->setContextProperty("markdown", md);
    h.backend.m_threads.insert("t07cb27175a", QVariantMap{{"id", "t07cb27175a"}, {"project_id", "pj"}, {"title", "Chat pane wheel"}});
    h.backend.m_threads.insert("t450fc98361", QVariantMap{{"id", "t450fc98361"}, {"project_id", "pj"}, {"title", "Context cap"}});
    h.backend.m_todos = {QVariantMap{{"id", "1"}, {"content", "t07cb27175a: fix the stickToEnd race in ChatPane"}, {"status", "in_progress"}},
                         QVariantMap{{"id", "2"}, {"content", "t450fc98361: add wheel-unstick regression tests"}, {"status", "pending"}},
                         QVariantMap{{"id", "3"}, {"content", "Re-run the shot tests on a clean tree and t0000000000 by hand"}, {"status", "completed"}}};
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg\n"
                    "  TodoPanel { objectName: \"panel\"; y: 340; width: parent.width; maxHeight: 320; expanded: true } }"),
             qPrintable(h.warnings.join("\n")));
    auto *panel = qobject_cast<QQuickItem *>(h.find("panel"));
    QVERIFY(panel);
    auto labels = [&] { return itemsNamed(panel, "todoLabel"); };
    auto ribbonStep = [&] { return qobject_cast<QQuickItem *>(panel->findChild<QObject *>("planStep"))->property("text").toString(); };
    QTRY_COMPARE(labels().size(), 3);
    QVERIFY(h.texts().contains("t07cb27175a: fix the stickToEnd")); // before the titles: the ids as written
    h.shot("todo-panel-before");

    md->setChatTitles(h.backend.chatTitles()); // (main.cpp does this on threadsChanged)
    QTRY_VERIFY(h.texts().contains("Chat pane wheel</a>: fix the stickToEnd race"));
    QVERIFY(h.texts().contains("Context cap</a>: add wheel-unstick regression tests"));
    QVERIFY(h.texts().contains("Re-run the shot tests on a clean tree and t0000000000 by hand")); // (an unknown chat)
    QCOMPARE(ribbonStep(), QString("Chat pane wheel: fix the stickToEnd race in ChatPane"));
    h.shot("todo-panel-after");

    // a real click on the title opens that chat
    QQuickItem *label = nullptr;
    for (QQuickItem *l : labels())
        if (l->property("text").toString().contains("chat:t450fc98361"))
            label = l;
    QVERIFY(label);
    QVERIFY(still(&h.view, panel)); // (the titles shorten the rows, which slide up)
    QPointF on(-1, -1);
    for (qreal x = 0; x < label->width() && on.x() < 0; x += 2) {
        QString link;
        QMetaObject::invokeMethod(label, "linkAt", Q_RETURN_ARG(QString, link), Q_ARG(qreal, x), Q_ARG(qreal, 8)); // (the first line)
        if (link == "chat:t450fc98361")
            on = {x, 8};
    }
    QVERIFY(on.x() >= 0);
    const QPoint at = label->mapToScene(on).toPoint();
    QTest::mouseMove(&h.view, at);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, at);
    QTRY_COMPARE(h.backend.threadId(), QString("t450fc98361"));
    QVERIFY2(h.warnings.filter("TodoPanel").isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The ribbon says the current step and "Step n of m" (dropped steps aside); a click opens
// the stepper: one segment a step, done rows muted, the current one lit with "now", the
// dropped folded behind one line that brings them back. A click elsewhere closes it.
void SwitchboardTests::todoPanelStepper() {
    QmlHarness h(420, 400);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    h.view.rootContext()->setContextProperty("markdown", md);
    const auto todo = [](const QString &id, const QString &content, const QString &status) {
        return QVariantMap{{"id", id}, {"content", content}, {"status", status}};
    };
    h.backend.m_todos = {todo("1", "Read the plan", "completed"), todo("2", "Dropped idea", "cancelled"),
                         todo("3", "Build the panel", "completed"), todo("4", "Write the tests", "in_progress"),
                         todo("5", "Open the PR", "pending")};
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg\n"
                    "  TodoPanel { objectName: \"panel\"; y: 340; width: parent.width; maxHeight: 320 } }"),
             qPrintable(h.warnings.join("\n")));
    auto *panel = qobject_cast<QQuickItem *>(h.find("panel"));
    QVERIFY(panel);
    auto named = [&](const char *n) { return qobject_cast<QQuickItem *>(panel->findChild<QObject *>(n)); };
    auto text = [&](const char *n) { return named(n)->property("text").toString(); };
    auto label = [&](const QString &t) -> QQuickItem * {
        for (QQuickItem *l : itemsNamed(panel, "todoLabel"))
            if (l->property("text").toString() == t)
                return l;
        return nullptr;
    };
    auto centre = [](QQuickItem *i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); };

    QTRY_COMPARE(text("planStep"), QString("Write the tests"));
    QCOMPARE(text("planStatus"), QString("Step 3 of 4 · 1 dropped"));
    QCOMPARE(panel->property("progress").toReal(), 0.5);
    QVERIFY(!named("planCard")->isVisible());
    h.shot("plan-ribbon");

    QTest::mouseClick(&h.view, Qt::LeftButton, {}, centre(named("planRibbon")));
    QTRY_VERIFY(named("planCard")->isVisible() && named("planCard")->opacity() > 0.99);
    QVERIFY(h.texts(named("planCard")).contains("2 of 4 done"));
    int segments = 0; // (one a step, dropped aside)
    for (QQuickItem *c : named("planSegments")->childItems())
        segments += c->width() > 0 && c->height() == 5;
    QCOMPARE(segments, 4);
    QTRY_VERIFY(label("Write the tests") && label("Open the PR") && label("Read the plan"));
    QVERIFY(!label("Dropped idea")); // (folded)
    QCOMPARE(label("Write the tests")->property("font").value<QFont>().weight(), QFont::DemiBold);
    QVERIFY(h.texts(named("planCard")).contains("now"));
    QCOMPARE(text("todoDroppedToggle"), QString("1 dropped step folded"));
    QVERIFY(named("planCard")->mapRectToScene(QRectF(0, 0, named("planCard")->width(), named("planCard")->height())).bottom()
            <= named("planRibbon")->mapToScene(QPointF(0, 0)).y()); // (above the ribbon, never over it)
    h.shot("plan-stepper");

    // the dropped step comes back, struck through, and folds again
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, centre(named("todoDroppedToggle")));
    QTRY_VERIFY(label("Dropped idea"));
    QVERIFY(label("Dropped idea")->property("font").value<QFont>().strikeOut());
    QCOMPARE(text("todoDroppedToggle"), QString("Fold the dropped step"));
    QTest::qWait(400); // (the card has grown: the toggle sits below the rows)
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, centre(named("todoDroppedToggle")));
    QTRY_VERIFY(!label("Dropped idea"));

    // the agent moves on: the ribbon and the bar follow
    h.backend.m_todos[3] = todo("4", "Write the tests", "completed");
    h.backend.m_todos[4] = todo("5", "Open the PR", "in_progress");
    emit h.backend.todosChanged();
    QTRY_COMPARE(text("planStep"), QString("Open the PR"));
    QCOMPARE(text("planStatus"), QString("Step 4 of 4 · 1 dropped"));
    QTRY_VERIFY(h.texts(named("planCard")).contains("3 of 4 done"));

    // a click elsewhere closes it, and so does Esc
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, QPoint(20, 20));
    QTRY_VERIFY(!panel->property("expanded").toBool());
    QTRY_VERIFY(!named("planCard")->isVisible());
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, centre(named("planRibbon")));
    QTRY_VERIFY(panel->property("expanded").toBool());
    QTest::keyClick(&h.view, Qt::Key_Escape);
    QTRY_VERIFY(!panel->property("expanded").toBool());

    // all finished: the ring turns green, the ribbon says so
    h.backend.m_todos[4] = todo("5", "Open the PR", "completed");
    emit h.backend.todosChanged();
    QTRY_COMPARE(text("planStep"), QString("All done"));
    QCOMPARE(text("planStatus"), QString("All 4 done · 1 dropped"));
    h.shot("plan-ribbon-all-done");

    // without a dropped step the ribbon counts the done ones (as on Android)
    h.backend.m_todos = {todo("1", "Read the plan", "completed"), todo("2", "Build the panel", "completed"), todo("3", "Write the tests", "in_progress")};
    emit h.backend.todosChanged();
    QTRY_COMPARE(text("planStatus"), QString("Step 3 of 3 · 2 done"));
    QVERIFY(!named("todoDroppedToggle")->isVisible());

    // two steps with the same words: only the current one (by id) is lit
    h.backend.m_todos = {todo("1", "Report back", "completed"), todo("2", "Report back", "in_progress"), todo("3", "Report back", "pending")};
    emit h.backend.todosChanged();
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, centre(named("planRibbon")));
    QTRY_VERIFY(named("planCard")->opacity() > 0.99);
    QTRY_COMPARE(h.texts(named("planCard")).count("now"), 1);
    QTest::keyClick(&h.view, Qt::Key_Escape);
    QTRY_VERIFY(!panel->property("expanded").toBool());

    // every step dropped: nothing is "done", nothing counts as a step
    h.backend.m_todos = {todo("1", "Old idea", "cancelled"), todo("2", "Other idea", "cancelled")};
    emit h.backend.todosChanged();
    QTRY_COMPARE(text("planStep"), QString("Every step dropped"));
    QCOMPARE(text("planStatus"), QString("2 dropped"));
    QCOMPARE(panel->property("allDone").toBool(), false);
    QCOMPARE(panel->property("progress").toReal(), 0.0);

    // steps that stand still say so, and why, instead of "now"; a state this app doesn't know doesn't
    const auto held = [&](const QString &id, const QString &content, const QString &status, const QString &state, const QString &why) {
        QVariantMap t = todo(id, content, status);
        t.insert("check", QVariantMap{{"state", state}, {"why", why}});
        return t;
    };
    h.backend.m_todos = {todo("1", "Read the plan", "completed"), held("2", "Fix the login redirect", "in_progress", "paused", "Its agent was stopped"),
                         held("3", "Add search to the sidebar", "in_progress", "waiting", "PR #9 is open"),
                         held("4", "Write the changelog", "pending", "outdated", "No agent is working on this"), held("5", "Open the PR", "pending", "resting", "Soon")};
    emit h.backend.todosChanged();
    QTRY_COMPARE(text("planStatus"), QString("Step 2 of 5 · 1 done · paused"));
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, centre(named("planRibbon")));
    QTRY_VERIFY(named("planCard")->opacity() > 0.99);
    QTRY_VERIFY(h.texts(named("planCard")).contains("Its agent was stopped"));
    const QString shown = h.texts(named("planCard"));
    for (const char *t : {"paused", "waiting", "PR #9 is open", "outdated", "No agent is working on this"})
        QVERIFY2(shown.contains(t), t);
    QVERIFY(!shown.contains("Soon"));
    QTRY_VERIFY(!h.texts(named("planCard")).contains("now")); // (the list before is still fading out)
    h.shot("plan-stepper-held");
    // it's at work again: "now" is back, and the reason goes
    h.backend.m_todos[1] = todo("2", "Fix the login redirect", "in_progress");
    emit h.backend.todosChanged();
    QTRY_COMPARE(text("planStatus"), QString("Step 2 of 5 · 1 done"));
    QTRY_VERIFY(h.texts(named("planCard")).contains("now") && !h.texts(named("planCard")).contains("Its agent was stopped"));
    QTest::keyClick(&h.view, Qt::Key_Escape);
    QTRY_VERIFY(!panel->property("expanded").toBool());

    // a pending-only list: the first step is current
    h.backend.m_todos = {todo("1", "Read the plan", "pending"), todo("2", "Build the panel", "pending")};
    emit h.backend.todosChanged();
    QTRY_COMPARE(text("planStep"), QString("Read the plan"));
    QCOMPARE(text("planStatus"), QString("Step 1 of 2"));

    // no list: the ribbon goes
    h.backend.m_todos = {};
    emit h.backend.todosChanged();
    QTRY_COMPARE(panel->implicitHeight(), 0.0);
    QVERIFY2(h.warnings.filter("TodoPanel").isEmpty(), qPrintable(h.warnings.join("\n")));
}

void SwitchboardTests::chatLinksOpenKnownChats() {
    Backend b("http://127.0.0.1:1");
    b.m_threads.insert("t1b35c7a398", QVariantMap{{"id", "t1b35c7a398"}, {"project_id", "pj"}, {"title", "Fix Android JDK setup"}});
    QCOMPARE(b.chatTitles().value("t1b35c7a398"), QString("Fix Android JDK setup"));
    b.m_threads.insert("t2222222222", QVariantMap{{"id", "t2222222222"}, {"role", "reviewer"}});
    b.m_threads.insert("t3333333333", QVariantMap{{"id", "t3333333333"}, {"role", "helper"}});
    QCOMPARE(b.chatTitles().value("t2222222222"), QString("Agent · reviewer")); // (untitled: as its card names it)
    QCOMPARE(b.chatTitles().value("t3333333333"), QString("Agent"));
    QSignalSpy toast(&b, &Backend::toast);
    QVERIFY(b.openLink("chat:t1b35c7a398"));
    QCOMPARE(b.threadId(), QString("t1b35c7a398"));
    QVERIFY(!b.openLink("chat:t0000000000"));
    QCOMPARE(toast.count(), 1);
}

void SwitchboardTests::deltasStreamIntoOneRow() {
    ChatModel m;
    m.apply(ev(0, "assistant_delta", {{"message_id", "m1"}, {"text", "Hel"}}));
    m.apply(ev(0, "assistant_delta", {{"message_id", "m1"}, {"text", "lo"}}));
    m.flushPending();
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.items()[0].text, QString("Hello"));
    QVERIFY(m.items()[0].streaming);
    m.apply(ev(5, "assistant_text", {{"message_id", "m1"}, {"text", "Hello!"}}));
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.items()[0].text, QString("Hello!"));
    QVERIFY(!m.items()[0].streaming);
}

// A chat's container started: one quiet line with how long it took and its steps (the
// repositories only for a chat with some; the start script only when there is one).
void SwitchboardTests::readyLineSaysHowLongTheStartTook() {
    ChatModel m;
    m.load({ev(1, "runner", {{"state", "ready"}, {"repos", 2}, {"server_ms", 1700}, {"prepare_ms", 1200}, {"workspace_ms", 600},
                             {"hook_ms", 1100}, {"agent_ms", 900}, {"runner_ms", 2300}}),
            ev(2, "runner", {{"state", "ready"}, {"repos", 0}, {"workspace_ms", 3}, {"agent_ms", 12400}, {"runner_ms", 12500}}),
            ev(3, "runner", {{"state", "resumed"}}),
            ev(4, "runner", {{"state", "ready"}, {"repos", 1}, {"server_ms", 180000}, {"prepare_ms", 120000}, {"workspace_ms", 400}, {"agent_ms", 4000}, {"runner_ms", 5250}}),
            ev(5, "runner", {{"state", "ready"}, {"repos", 0}, {"agent_ms", 1250}, {"runner_ms", 2350}})});
    QCOMPARE(m.rowCount(), 4);
    QCOMPARE(m.items()[0].kind, QString("system"));
    QCOMPARE(m.items()[0].title, QString("Ready in 4.0 s: repositories 1.2 s, checkout 0.6 s, start script 1.1 s, agent 0.9 s"));
    QCOMPARE(m.items()[0].meta.value("icon").toString(), QString("started"));
    QCOMPARE(m.items()[1].title, QString("Ready in 13 s: agent 12 s")); // (no repositories; no server part: it restarted meanwhile)
    QCOMPARE(m.items()[2].title, QString("Ready in 3 min 5 s: repositories 2 min, checkout 0.4 s, agent 4.0 s")); // (an image built first)
    QCOMPARE(m.items()[3].title, QString("Ready in 2.4 s: agent 1.3 s")); // (halves round up, as on Android)
}

void SwitchboardTests::storedEventsAreNotDuplicated() {
    ChatModel m;
    m.load({ev(1, "user_message", {{"text", "hi"}}), ev(2, "assistant_text", {{"message_id", "a"}, {"text", "yo"}})});
    m.apply(ev(2, "assistant_text", {{"message_id", "a"}, {"text", "yo"}})); // same event via the stream
    m.apply(ev(1, "user_message", {{"text", "hi"}}));
    QCOMPARE(m.rowCount(), 2);
    m.apply(ev(3, "user_message", {{"text", "next"}}));
    QCOMPARE(m.rowCount(), 3);
}

// A message's files come with it, from history as from the stream; one without files has none.
void SwitchboardTests::userMessageCarriesAttachments() {
    const QString sha = QString(64, 'a');
    const QVariantList atts{QVariantMap{{"sha", sha}, {"name", "shot.png"}, {"mime", "image/png"}, {"size", 2048}},
                            QVariantMap{{"sha", QString(64, 'b')}, {"name", "notes.txt"}, {"mime", "text/plain"}, {"size", 5}}};
    ChatModel m;
    m.load({ev(1, "user_message", {{"text", ""}, {"attachments", atts}}), ev(2, "user_message", {{"text", "plain"}})});
    m.apply(ev(3, "user_message", {{"text", "live"}, {"attachments", atts}}));
    QCOMPARE(m.rowCount(), 3);
    for (int row : {0, 2}) {
        QCOMPARE(m.items()[row].kind, QString("user"));
        const QVariantList got = m.items()[row].meta.value("attachments").toList();
        QCOMPARE(got.size(), 2);
        QCOMPARE(got[0].toMap().value("sha").toString(), sha);
        QCOMPARE(got[1].toMap().value("name").toString(), QString("notes.txt"));
        QCOMPARE(m.data(m.index(row), m.roleNames().key("meta")).toMap().value("attachments").toList().size(), 2);
    }
    QVERIFY(m.items()[1].meta.value("attachments").toList().isEmpty());
}

// A warning is a system line; your message reaching a busy agent marks its bubble (in both
// views, whatever came after it); container and permission records have no row.
void SwitchboardTests::warningsAndInterjections() {
    ChatModel m;
    m.apply(ev(1, "warning", {{"message", "Couldn't update app from https://example.com/app.git: timeout"}}));
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.items()[0].kind, QString("system"));
    QCOMPARE(m.items()[0].meta.value("icon").toString(), QString("warning"));
    QVERIFY(m.items()[0].title.startsWith("Couldn't update app"));
    m.apply(ev(2, "container", {{"state", "started"}}));
    m.apply(ev(3, "permission", {{"decision", "allow"}, {"mode", "auto"}}));
    QCOMPARE(m.rowCount(), 1);

    for (const bool tidy : {true, false}) {
        ChatModel c;
        c.setTidy(tidy);
        c.apply(ev(4, "user_message", {{"text", "start"}})); // started the turn
        c.apply(ev(0, "tool_progress", {{"id", "c1"}, {"kind", "execute"}, {"title", "go test"}, {"status", "in_progress"}}));
        c.apply(ev(5, "user_message", {{"text", "also this"}})); // sent while it works
        c.apply(ev(0, "interjected", {{"mail_ids", QVariantList{7}}, {"kinds", QVariantList{"report"}}}));
        QVERIFY(!c.items()[2].meta.value("delivered").toBool()); // another agent's message
        c.apply(ev(0, "interjected", {{"mail_ids", QVariantList{8}}, {"kinds", QVariantList{"user"}}}));
        c.apply(ev(6, "tool_call", {{"id", "c1"}, {"kind", "execute"}, {"title", "go test"}, {"status", "completed"}}));
        QCOMPARE(c.rowCount(), 3); // no row of its own
        QVERIFY(c.items()[2].meta.value("delivered").toBool());
        QVERIFY(!c.items()[0].meta.value("delivered").toBool());
        // a step started after the message: the bubble is marked all the same
        c.apply(ev(7, "user_message", {{"text", "and that"}}));
        c.apply(ev(0, "tool_progress", {{"id", "c2"}, {"kind", "read"}, {"title", "a.go"}, {"status", "in_progress"}}));
        c.apply(ev(0, "interjected", {{"mail_ids", QVariantList{9}}, {"kinds", QVariantList{"user"}}}));
        QVERIFY(c.items()[3].meta.value("delivered").toBool());
        QCOMPARE(c.items().last().kind, QString(tidy ? "work" : "tool"));
    }
}

// A turn's end closes its run, even when the next turn's steps come straight after.
void SwitchboardTests::turnEndClosesTheRun() {
    ChatModel m;
    m.apply(ev(1, "tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "a"}, {"status", "completed"}}));
    m.apply(ev(2, "status", {{"status", "idle"}}));
    m.apply(ev(3, "tool_call", {{"id", "c2"}, {"kind", "read"}, {"title", "b"}, {"status", "completed"}}));
    QCOMPARE(m.rowCount(), 2);
    QCOMPARE(m.items()[0].status, QString("done"));
}

// Replayed history and the live stream build the same rows.
void SwitchboardTests::historyMatchesLive() {
    const QVariantList evs{
        ev(1, "user_message", {{"text", "go"}}),
        ev(2, "reasoning", {{"message_id", "r1"}, {"text", "plan"}}),
        ev(3, "tool_call", {{"id", "c1"}, {"kind", "execute"}, {"title", "ls"}, {"status", "completed"}}),
        ev(4, "subagent_started", {{"child", "th_2"}, {"role", "planner"}, {"title", "Plan it"}, {"task", "…"}}),
        ev(5, "tool_call", {{"id", "c2"}, {"kind", "other"}, {"title", "switchboard_wait_for_messages"}, {"status", "completed"}}),
        ev(6, "subagent_finished", {{"child", "th_2"}, {"role", "planner"}}),
        ev(7, "assistant_text", {{"message_id", "a"}, {"text", "Done."}}),
        ev(8, "status", {{"status", "idle"}}),
    };
    ChatModel live, history;
    for (const auto &e : evs)
        live.apply(e.toMap());
    live.endStreaming();
    history.load(evs);
    history.endStreaming();
    auto shape = [](const ChatModel &m) {
        QStringList out;
        for (const auto &it : m.items())
            out << it.kind + "/" + it.status + "/" + it.meta.value("steps").toString();
        return out;
    };
    QCOMPARE(shape(history), shape(live));
    QCOMPARE(shape(live), (QStringList{"user//", "work/done/1", "helper/reported/", "work/done/1", "assistant//"}));
}

// A helper started with the user's push/PR permission says so on its card.
void SwitchboardTests::helperCardShowsPassedOnGrant() {
    ChatModel m;
    m.apply(ev(1, "subagent_started", {{"child", "th_2"}, {"role", "integrator"}, {"grant", QVariantMap{{"push", true}, {"pr", true}}}}));
    m.apply(ev(2, "subagent_started", {{"child", "th_3"}, {"role", "tester"}, {"grant", QVariantMap{{"push", false}, {"pr", false}}}}));
    QCOMPARE(m.items()[0].meta.value("grant").toString(), QString("push, PR"));
    QVERIFY(!m.items()[1].meta.contains("grant"));
}

// A helper's card carries the model it runs on and that model's price.
void SwitchboardTests::helperCardShowsModelAndPrice() {
    ChatModel m;
    m.apply(ev(1, "subagent_started", {{"child", "th_2"}, {"role", "reviewer"}, {"model", "pv_or/anthropic/claude-opus-5.5"},
                                       {"price", "$4/$20 per M tokens"}}));
    m.apply(ev(2, "subagent_started", {{"child", "th_3"}, {"role", "tester"}, {"model", "pv_l/inkling-2-mini"}, {"price", ""}}));
    QCOMPARE(m.items()[0].meta.value("model").toString(), QString("pv_or/anthropic/claude-opus-5.5"));
    QCOMPARE(m.items()[0].meta.value("price").toString(), QString("$4/$20 per M tokens"));
    QVERIFY(m.items()[1].meta.value("price").toString().isEmpty());
}

// Done shows on the helper's card in the parent, and as a line in the helper's own chat.
void SwitchboardTests::chatDoneUpdatesTheCard() {
    ChatModel parent;
    parent.apply(ev(1, "subagent_started", {{"child", "th_2"}, {"role", "cli"}, {"title", "CLI"}}));
    parent.apply(ev(2, "subagent_finished", {{"child", "th_2"}}));
    parent.apply(ev(3, "chat_done", {{"chat", "th_2"}, {"by", "user"}}));
    QCOMPARE(parent.rowCount(), 1);
    QCOMPARE(parent.items()[0].status, QString("done"));
    ChatModel own;
    own.apply(ev(1, "chat_done", {{"chat", "th_2"}, {"by", "th_1"}}));
    QCOMPARE(own.rowCount(), 1);
    QCOMPARE(own.items()[0].kind, QString("system"));
}

// A consult agent's card (@model in a chat): one card per consult, its state updated in place
// (handover, working, reported, ended) with the files it changed and the chat's
// acknowledgement; consult_changes adds no row; in the consult's own chat consult_freed is a
// line saying it ended and is read-only.
void SwitchboardTests::consultCardFollowsItsState() {
    ChatModel asker;
    asker.apply(ev(1, "consult", {{"child", "tc1"}, {"model", "pv/opus"}, {"label", "Opus"}, {"title", "Flaky test"}, {"state", "handover"}}));
    QCOMPARE(asker.rowCount(), 1);
    QCOMPARE(asker.items()[0].kind, QString("consult"));
    QCOMPARE(asker.items()[0].status, QString("handover"));
    asker.apply(ev(2, "consult", {{"child", "tc1"}, {"state", "working"}, {"handover", "record"}, {"why", "it didn't hand over within 3 minutes"}}));
    asker.apply(ev(3, "consult", {{"child", "tc1"}, {"state", "reported"}, {"edited", QVariantList{"repo/cache.go"}}, {"ran", QVariantList{}}}));
    asker.apply(ev(4, "consult_changes", {{"consult", "tc1"}, {"edited", QVariantList{"repo/cache.go"}}}));
    asker.apply(ev(5, "consult", {{"child", "tc1"}, {"state", "ended"}, {"outcome", "finished"}, {"edited", QVariantList{"repo/cache.go"}}}));
    asker.apply(ev(6, "consult_ack", {{"child", "tc1"}, {"outcome", "adopted"}, {"note", "kept the fix"}}));
    QCOMPARE(asker.rowCount(), 1);
    const auto &card = asker.items()[0];
    QCOMPARE(card.status, QString("ended"));
    QCOMPARE(card.title, QString("Flaky test"));
    QCOMPARE(card.meta.value("model").toString(), QString("pv/opus")); // (kept from the first event)
    QCOMPARE(card.meta.value("handover").toString(), QString("record"));
    QCOMPARE(card.meta.value("outcome").toString(), QString("finished"));
    QCOMPARE(card.meta.value("edited").toStringList(), QStringList{"repo/cache.go"});
    QCOMPARE(card.meta.value("ack").toString(), QString("adopted"));
    QVERIFY(!asker.apply(ev(7, "consult_ack", {{"child", "other"}, {"outcome", "declined"}})));
    asker.apply(ev(8, "consult", {{"child", "tc2"}, {"title", "Test the parser"}, {"state", "working"}, {"stage", "tester"}}));
    asker.apply(ev(9, "consult", {{"child", "tc2"}, {"state", "reported"}, {"stage", "tester"}, {"verdict", "fail"}}));
    asker.apply(ev(10, "consult", {{"child", "tc2"}, {"state", "ended"}, {"outcome", "finished"}}));
    QCOMPARE(asker.items()[1].meta.value("stage").toString(), QString("tester")); // (kept)
    QCOMPARE(asker.items()[1].meta.value("verdict").toString(), QString("fail"));
    ChatModel own;
    own.apply(ev(1, "consult_freed", {{"outcome", "cancelled"}, {"why", "the user ended it"}}));
    QCOMPARE(own.rowCount(), 1);
    QCOMPARE(own.items()[0].kind, QString("system"));
    QVERIFY(own.items()[0].title.contains("read-only"));
    QVERIFY(own.items()[0].title.contains("the user ended it"));
}

// A consult in the app: its card in the asking agent's chat opens it; its own chat says what
// it is (a chip, the way back to the chat that asked it, End); End asks the server; ended,
// the composer gives way to a read-only note, and the sidebar offers no restore.
// Pictures with SB_SHOTS: the card, the consult working, the consult ended.
void SwitchboardTests::consultChatsInTheApp() {
    const QVariantList askerEvents{
        ev(1, "user_message", {{"text", "The flaky test still fails, @Claude Opus 5.5 have a look"}}),
        ev(2, "assistant_text", {{"text", "Handing it over, and carrying on with the parser."}}),
        ev(3, "consult", {{"child", "tc1"}, {"model", "pv/opus"}, {"label", "Claude Opus 5.5"}, {"title", "Find why TestCache is flaky"}, {"state", "handover"}}),
        ev(4, "consult", {{"child", "tc1"}, {"state", "working"}, {"handover", "agent"}}),
        ev(5, "consult", {{"child", "tc1"}, {"state", "reported"}, {"edited", QVariantList{"api/cache.go", "api/cache_test.go"}}, {"ran", QVariantList{}}}),
        ev(6, "consult", {{"child", "tc1"}, {"state", "ended"}, {"outcome", "finished"}, {"edited", QVariantList{"api/cache.go", "api/cache_test.go"}}, {"ran", QVariantList{}}}),
        ev(7, "consult_ack", {{"child", "tc1"}, {"outcome", "adopted"}, {"note", "kept its fix, tests pass"}}),
        ev(8, "consult", {{"child", "tc2"}, {"model", "pv/gpt"}, {"label", "GPT-6"}, {"title", "Review the parser change"}, {"state", "working"}, {"handover", "agent"}}),
        // one whose end its host's runner didn't confirm (left -1): the card says so
        ev(9, "consult", {{"child", "tc3"}, {"model", "pv/gpt"}, {"label", "GPT-6"}, {"title", "Check the docs"}, {"state", "ended"}, {"outcome", "failed"}, {"why", "its runner stopped calling in"}, {"left", -1}}),
        // the project's tester: named so, with its verdict
        ev(10, "consult", {{"child", "tc4"}, {"model", "pv/gpt"}, {"label", "GPT-6"}, {"title", "Test the cache fix"}, {"state", "ended"}, {"outcome", "finished"}, {"stage", "tester"}, {"verdict", "fail"}, {"edited", QVariantList{}}, {"ran", QVariantList{}}}),
    };
    const QVariantList consultEvents{
        ev(1, "agent_message", {{"from", "ta"}, {"to", "tc2"}, {"kind", "task"}, {"text", "The user asked you this in the chat of agent ta: review the parser change."}}),
        ev(2, "assistant_text", {{"text", "Reading the parser diff now."}}),
    };
    QVariantList consultEnded = consultEvents;
    consultEnded << ev(3, "consult_freed", {{"outcome", "cancelled"}, {"why", "the user ended it"}, {"left", 0}});
    bool ended = false;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        const QVariantList *evs = r.path == "/threads/ta/events" ? &askerEvents : r.path == "/threads/tc2/events" ? (ended ? &consultEnded : &consultEvents) : nullptr;
        if (evs) {
            QVariantList page = *evs;
            for (auto &v : page)
                v = Backend::leanEvent(v.toMap());
            out = QJsonDocument::fromVariant(page).toJson(QJsonDocument::Compact);
        } else
            out = r.path.endsWith("/events") || r.path.endsWith("/todos") ? "[]" : "{}";
        return true;
    };
    AppHarness h(host.url(), "dark", 1100, 760);
    h.backend.setShowDetails(false);
    h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Demo"}}};
    h.backend.m_projectId = "p";
    h.backend.m_threads.insert("tl", QVariantMap{{"id", "tl"}, {"project_id", "p"}, {"kind", "orchestrator"}, {"status", "idle"}, {"title", "Coordinator"}});
    h.backend.m_threads.insert("ta", QVariantMap{{"id", "ta"}, {"project_id", "p"}, {"parent_id", "tl"}, {"kind", "sub"}, {"role", "dev"}, {"status", "idle"}, {"title", "Parser rewrite"}, {"model_id", "pv/sonnet"}});
    h.backend.m_threads.insert("tc1", QVariantMap{{"id", "tc1"}, {"project_id", "p"}, {"parent_id", "ta"}, {"kind", "sub"}, {"role", "consult"}, {"consult", "ended"}, {"archived", true}, {"status", "done"}, {"title", "Find why TestCache is flaky"}, {"model_id", "pv/opus"}});
    h.backend.m_threads.insert("tc2", QVariantMap{{"id", "tc2"}, {"project_id", "p"}, {"parent_id", "ta"}, {"kind", "sub"}, {"role", "consult"}, {"consult", "working"}, {"status", "running"}, {"title", "Review the parser change"}, {"model_id", "pv/gpt"}});
    QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
    QObject *pane = h.view.rootObject()->findChild<QObject *>("pane");
    QVERIFY(pane);

    h.backend.selectThread("ta");
    QTRY_VERIFY(!h.backend.historyLoading());
    QTRY_VERIFY(h.texts().contains("Reported back · ended, everything of it freed"));
    const QString asker = h.texts();
    QVERIFY2(asker.contains("Find why TestCache is flaky") && asker.contains("Changed: api/cache.go, api/cache_test.go") && asker.contains("Adopted: kept its fix, tests pass"), qPrintable(asker));
    QVERIFY(asker.contains("Review the parser change"));
    QVERIFY2(asker.contains("Ended: its runner stopped calling in · not confirmed it all stopped yet"), qPrintable(asker));
    QVERIFY2(asker.contains("Tester  ·  ") && asker.contains("Failed · ended, everything of it freed"), qPrintable(asker));
    QVERIFY(!pane->property("isConsult").toBool());
    h.shot("consult-cards");
    // End and Open are always there on the working card (not only on hover), never on the ended one
    auto shown = [&](const char *name) { // (by the visual tree: a delegate isn't always a QObject child)
        QList<QQuickItem *> out;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
            if (!i->isVisible() || i->opacity() <= 0)
                return;
            if (i->objectName() == QLatin1String(name))
                out << i;
            for (QQuickItem *c : i->childItems())
                walk(c);
        };
        walk(qobject_cast<QQuickItem *>(h.view.rootObject()));
        return out;
    };
    // (the working card's buttons settle a beat after the card's text appears: wait for
    // them instead of snapshotting the tree once)
    QTRY_COMPARE(shown("consultEnd").size(), 1);
    const QList<QQuickItem *> ends = shown("consultEnd");
    QTRY_COMPARE(shown("consultOpen").size(), 1);
    const QList<QQuickItem *> opens = shown("consultOpen");
    auto click = [&](QQuickItem *i, QPointF at) { // a real click, as the user's (the card's TapHandler sees it too)
        QTest::mouseMove(&h.view, i->mapToScene(at).toPoint());
        QTest::mouseClick(&h.view, Qt::LeftButton, {}, i->mapToScene(at).toPoint());
    };
    const QPointF middle(ends.first()->width() / 2, ends.first()->height() / 2);
    click(ends.first(), middle); // End ends it, and nothing more: the card doesn't open it as well
    QTRY_VERIFY(std::any_of(host.log.begin(), host.log.end(), [](const MockGitHost::Req &r) { return r.method == "POST" && r.path == "/threads/tc2/end-consult"; }));
    QTest::qWait(300);
    QCOMPARE(h.backend.threadId(), QString("ta"));
    click(ends.first(), QPointF(middle.x(), -30)); // the card itself, above its buttons, opens it
    QTRY_COMPARE(h.backend.threadId(), QString("tc2"));
    h.backend.selectThread("ta");
    QTRY_VERIFY(!h.backend.historyLoading());
    QTRY_COMPARE(shown("consultOpen").size(), 1);
    click(shown("consultOpen").first(), middle); // Open takes you to the consult's chat
    QTRY_COMPARE(h.backend.threadId(), QString("tc2"));
    QTRY_VERIFY(!h.backend.historyLoading());
    QTRY_VERIFY(h.texts().contains("Reading the parser diff now."));
    QVERIFY(pane->property("isConsult").toBool());
    QVERIFY(!pane->property("consultEnded").toBool());
    const QString working = h.texts();
    QVERIFY2(working.contains("Parser rewrite") && working.contains("Consult agent"), qPrintable(working));
    // the slim header: End and Stop live in the ••• menu while they apply; Mark done never does
    {
        QQuickItem *ov = itemsNamed(h.view.contentItem(), "chatOverflow").value(0);
        QVERIFY(ov);
        click(ov, QPointF(ov->width() / 2, ov->height() / 2));
        QObject *menu = h.find("overflowMenu");
        QVERIFY(menu);
        QTRY_VERIFY(menu->property("visible").toBool());
        const auto rows = [&](const char *n) { return itemsNamed(h.view.contentItem(), n); };
        QVERIFY2(!rows("ovEnd").isEmpty() && rows("ovEnd").value(0)->isVisible(), "a working consult has no End in its ••• menu");
        QVERIFY2(!rows("ovStop").isEmpty() && rows("ovStop").value(0)->isVisible(), "a working consult has no Stop in its ••• menu");
        QVERIFY(rows("ovMarkDone").isEmpty() || !rows("ovMarkDone").value(0)->isVisible());
        h.shot("consult-chat-overflow");
        QTest::keyClick(&h.view, Qt::Key_Escape);
        QTRY_VERIFY(!menu->property("visible").toBool());
    }
    h.shot("consult-chat-working");
    QMetaObject::invokeMethod(pane, "endConsult", Q_ARG(QVariant, QVariant("tc2")));
    QTRY_VERIFY(std::any_of(host.log.begin(), host.log.end(), [](const MockGitHost::Req &r) { return r.method == "POST" && r.path == "/threads/tc2/end-consult"; }));

    // ended: read only
    ended = true;
    QVariantMap tc2 = h.backend.m_threads.value("tc2").toMap();
    tc2.insert("consult", "ended");
    tc2.insert("archived", true);
    tc2.insert("status", "done");
    // (live, as the server sends them: the chat's new state, then the freed line)
    QCOMPARE(h.backend.threadId(), QString("tc2"));
    h.backend.handleEvent({{"id", 0}, {"type", "thread"}, {"thread_id", "tc2"}, {"payload", tc2}});
    h.backend.handleEvent({{"id", 3}, {"type", "consult_freed"}, {"thread_id", "tc2"}, {"payload", QVariantMap{{"outcome", "cancelled"}, {"why", "the user ended it"}, {"left", 0}}}});
    QTRY_VERIFY(pane->property("consultEnded").toBool());
    QTRY_VERIFY(h.texts().contains("This consult agent has ended: its chat is a read-only record."));
    QTRY_VERIFY(h.texts().contains("Consult ended (the user ended it)")); // (the new row is laid out on the next frame)
    QVERIFY(h.texts().contains("Consult agent · ended"));
    h.shot("consult-chat-ended");
    // an end not confirmed says so, and its confirmation later too
    h.backend.handleEvent({{"id", 4}, {"type", "consult_freed"}, {"thread_id", "tc2"}, {"payload", QVariantMap{{"outcome", "failed"}, {"why", "x"}, {"left", -1}}}});
    QTRY_VERIFY(h.texts().contains("couldn't confirm yet that its runner and processes stopped"));
    h.backend.handleEvent({{"id", 5}, {"type", "consult_freed"}, {"thread_id", "tc2"}, {"payload", QVariantMap{{"outcome", "failed"}, {"why", "x"}, {"left", 0}, {"confirmed", true}}}});
    QTRY_VERIFY(h.texts().contains("Confirmed: the consult's runner, processes and files were freed."));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A message Operator proposed and the user approved (user_message with via "operator") is
// the user's bubble with a "via Operator" note under it (the headset icon); the user's own
// messages, and a via this app doesn't know, have none. It stands with "Queued".
void SwitchboardTests::viaOperatorNote() {
    ChatModel m;
    m.apply(ev(1, "user_message", {{"text", "Rebase first"}, {"via", "operator"}}));
    m.apply(ev(2, "user_message", {{"text", "Mine"}}));
    m.apply(ev(3, "user_message", {{"text", "Other"}, {"via", "swbctl"}}));
    QCOMPARE(m.rowCount(), 3);
    QCOMPARE(m.items()[0].kind, QString("user"));
    QCOMPARE(m.items()[0].meta.value("via").toString(), QString("operator"));
    QVERIFY(!m.items()[1].meta.contains("via"));
    QVERIFY(!m.items()[2].meta.contains("via"));
    ChatModel h; // (from history: the same)
    h.load({ev(1, "user_message", {{"text", "Rebase first"}, {"via", "operator"}})});
    QCOMPARE(h.items()[0].meta.value("via").toString(), QString("operator"));

    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    MockGitHost host;
    Theme theme;
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Backend backend(host.url());
    backend.m_threads.insert("main", QVariantMap{{"id", "main"}, {"project_id", "pj"}, {"parent_id", ""}, {"kind", "chat"}, {"role", ""},
                                                 {"title", "Demo"}, {"status", "running"}, {"created", 1}, {"branch", ""}});
    backend.m_projects = {QVariantMap{{"id", "pj"}, {"name", "Demo"}}};
    backend.m_projectId = "pj";
    backend.m_threadId = "main";
    backend.m_chat.apply(ev(1, "user_message", {{"text", "Fix the sidebar"}}));
    backend.m_chat.apply(ev(2, "tool_progress", {{"id", "c1"}, {"kind", "execute"}, {"title", "go test ./..."}, {"status", "in_progress"}}));
    backend.m_chat.apply(ev(3, "user_message", {{"text", "Rebase onto main first.\nThen run the booking tests."}, {"via", "operator"}, {"queued", true}}));
    QQuickView view;
    backend.setEngine(view.engine());
    QStringList warnings;
    QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) { for (const auto &w : ws) warnings << w.toString(); });
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &md);
    view.rootContext()->setContextProperty("preview", &preview);
    view.rootContext()->setContextProperty("clipboard", &clipboard);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/ChatPane.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(900, 640);
    view.show();
    view.requestActivate();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    emit backend.threadSelected();
    emit backend.threadChanged();
    auto shown = [&](const char *name) {
        QList<QQuickItem *> out;
        for (QQuickItem *i : itemsNamed(view.contentItem(), name))
            if (i->isVisible())
                out << i;
        return out;
    };
    QTRY_COMPARE(shown("viaOperatorRow").size(), 1); // (only the approved one's)
    QTRY_COMPARE(shown("queuedRow").size(), 1);
    QQuickItem *note = shown("viaOperatorRow").first();
    QCOMPARE(textsIn(note), QString("via Operator"));
    bool headset = false; // a real icon (Icon.qml), never a glyph
    for (QQuickItem *i : note->findChildren<QQuickItem *>())
        headset = headset || i->property("name").toString() == "headset";
    QVERIFY(headset);
    QVERIFY(!note->mapRectToScene(note->boundingRect()).intersects(shown("queuedRow").first()->mapRectToScene(shown("queuedRow").first()->boundingRect())));
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
        QTest::qWait(400);
        view.grabWindow().save(dir + "/via-operator.png");
    }
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
}

// A consultation of the advisor is a card of its own, in the default view too: what was
// asked and the advice, with the situation and the model; it renders cleanly.
void SwitchboardTests::adviceInTheTranscript() {
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel"); // (the delegate's approval cards use it)
    QmlHarness h(760, 600);
    h.backend.m_chat.apply(ev(1, "tool_call", {{"id", "c1"}, {"kind", "execute"}, {"title", "go test"}, {"status", "failed"}}));
    h.backend.m_chat.apply(ev(2, "advice", {{"situation", "stuck"}, {"question", "Why does the blob store panic?"},
                                           {"advice", "**Initialise the map** in `NewStore`, then rerun the tests."}, {"model", "pv/wise"}, {"ms", 4200}}));
    const auto &items = h.backend.m_chat.items();
    QCOMPARE(items.last().kind, QString("advice"));
    QCOMPARE(items.last().title, QString("Why does the blob store panic?"));
    QCOMPARE(items.last().meta.value("situation").toString(), QString("stuck"));
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view); // (outlives the rows: they go with the view)
    h.view.rootContext()->setContextProperty("markdown", md);
    QVERIFY(h.load("import QtQuick\nListView { width: 760; height: 600; model: backend.chat; delegate: MessageDelegate { columnWidth: 720 } }"));
    QTRY_VERIFY(h.texts().contains("Consulted the advisor: stuck"));
    QVERIFY(h.texts().contains("Why does the blob store panic?"));
    QVERIFY(h.texts().contains("Initialise the map"));
    QVERIFY2(h.warnings.filter("MessageDelegate").isEmpty(), qPrintable(h.warnings.join("\n")));
    h.shot("advice-card");
}

// The advice card's open state survives the chat and the transcript being rebuilt (the
// state lives in the model, like a work row's: ChatModel::setAdviceOpen); a row the list
// drops and makes again is adviceOpenSurvivesADroppedRow.
void SwitchboardTests::adviceOpenSurvivesTranscriptRebuild() {
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel"); // (the delegate's approval cards use it)
    QmlHarness h(760, 900);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view); // (outlives the rows: they go with the view)
    h.view.rootContext()->setContextProperty("markdown", md);
    const QVariantMap adviceEvent = ev(1, "advice", {{"situation", "plan"}, {"question", "How should the fix go?"},
                                                     {"advice", QString("Read the failing test first, then the store. ").repeated(12)}, {"model", "pv/wise"}});
    h.backend.m_chat.apply(adviceEvent);
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.margins: 20; spacing: 6; model: backend.chat; delegate: MessageDelegate { columnWidth: 700 } } }"),
             qPrintable(h.warnings.join("\n")));
    QTRY_VERIFY(h.texts().contains("Show all advice"));
    QQuickItem *toggle = nullptr;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), "adviceToggle"))
        if (i->isVisible())
            toggle = i;
    QVERIFY(toggle);
    // The advice area animates to its height as the row realizes and the toggle rides its
    // bottom edge: its scene position is polled until it stops moving (bounded), or the
    // click — which Qt 6 does not wait for — lands where the toggle was, not where it is.
    QTest::qWait(50);
    QPoint at = toggle->mapToScene(QPointF(toggle->width() / 2, toggle->height() / 2)).toPoint();
    for (int i = 0, stable = 0; i < 100; ++i) {
        QTest::qWait(30);
        const QPoint now = toggle->mapToScene(QPointF(toggle->width() / 2, toggle->height() / 2)).toPoint();
        stable = now == at ? stable + 1 : 0;
        at = now;
        if (stable >= 2)
            break;
    }
    QTest::mouseMove(&h.view, at);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, at);
    QTRY_VERIFY(h.texts().contains("Show less"));
    // a new message in the chat: the card stays open
    h.backend.m_chat.apply(ev(2, "user_message", {{"text", "thanks, doing that"}}));
    QTRY_VERIFY(h.texts().contains("thanks, doing that"));
    QVERIFY2(h.texts().contains("Show less"), "a new message folded the open advice card back");
    // the transcript rebuilt (a page of older history joins above: the model resets): open
    h.backend.m_chat.load({adviceEvent});
    QVERIFY2(h.texts().contains("Show less"), "the rebuilt transcript folded the open advice card back");
    QVERIFY2(h.warnings.filter("MessageDelegate").isEmpty(), qPrintable(h.warnings.join("\n")));
    h.shot("advice-open");
}

// The reported flow: the view follows the chat's tail, the plan row leaves the list's viewport
// and its cache, the list drops it, and the row made again reads the model's open state
// (meta.open) — open again. (The list keeps its first row's delegate alive offscreen, so the
// card is not row 0.)
void SwitchboardTests::adviceOpenSurvivesADroppedRow() {
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel"); // (the delegate's approval cards use it)
    QmlHarness h(760, 500);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view); // (outlives the rows: they go with the view)
    h.view.rootContext()->setContextProperty("markdown", md);
    const QVariantMap adviceEvent = ev(3, "advice", {{"situation", "plan"}, {"question", "How should the fix go?"},
                                                     {"advice", QString("Read the failing test first, then the store. ").repeated(12)}, {"model", "pv/wise"}});
    h.backend.m_chat.apply(ev(1, "user_message", {{"text", "Before the plan."}}));
    h.backend.m_chat.apply(ev(2, "user_message", {{"text", "Before the plan, again."}}));
    h.backend.m_chat.apply(adviceEvent);
    for (int i = 0; i < 40; ++i)
        h.backend.m_chat.apply(ev(4 + i, "user_message", {{"text", QString("Message %1: %2").arg(i).arg(QString("some words to fill a line, repeated a few times. ").repeated(3))}}));
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg; ListView { id: lv; objectName: 'lv'; anchors.fill: parent; anchors.margins: 20; cacheBuffer: 0; spacing: 6; model: backend.chat; delegate: MessageDelegate { columnWidth: 700 } } }"),
             qPrintable(h.warnings.join("\n")));
    auto *lv = h.view.rootObject()->findChild<QQuickItem *>("lv");
    QVERIFY(lv);
    QTRY_VERIFY(h.texts().contains("Show all advice"));
    QQuickItem *toggle = nullptr;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), "adviceToggle"))
        if (i->isVisible())
            toggle = i;
    QVERIFY(toggle);
    // The advice area animates to its height as the row realizes and the toggle rides its
    // bottom edge: its scene position is polled until it stops moving (bounded), or the
    // click — which Qt 6 does not wait for — lands where the toggle was, not where it is.
    QTest::qWait(50);
    QPoint at = toggle->mapToScene(QPointF(toggle->width() / 2, toggle->height() / 2)).toPoint();
    for (int i = 0, stable = 0; i < 100; ++i) {
        QTest::qWait(30);
        const QPoint now = toggle->mapToScene(QPointF(toggle->width() / 2, toggle->height() / 2)).toPoint();
        stable = now == at ? stable + 1 : 0;
        at = now;
        if (stable >= 2)
            break;
    }
    QTest::mouseMove(&h.view, at);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, at);
    QTRY_VERIFY(h.texts().contains("Show less"));
    QMetaObject::invokeMethod(lv, "positionViewAtEnd");
    QTest::qWait(400);
    QVERIFY2(itemsNamed(h.view.contentItem(), "adviceToggle").isEmpty(), "the card's row was not dropped");
    QMetaObject::invokeMethod(lv, "positionViewAtBeginning");
    QTest::qWait(400);
    QTRY_VERIFY2(h.texts().contains("Show less"), "the made-again card came back closed");
}

// A timer's time in words (the transcript's line and the header's chip): to the nearest
// minute, "under a minute" below one (a due time just past too), hours with their minutes.
void SwitchboardTests::timerTimesInWords() {
    const qint64 m = 60 * 1000;
    QCOMPARE(ChatModel::timeSpan(0), QString("under a minute"));
    QCOMPARE(ChatModel::timeSpan(59 * 1000), QString("under a minute"));
    QCOMPARE(ChatModel::timeSpan(-15 * 1000), QString("under a minute")); // due, not fired yet
    QCOMPARE(ChatModel::timeSpan(m), QString("1m"));
    QCOMPARE(ChatModel::timeSpan(30 * m - 40), QString("30m")); // (set a moment before the event's time)
    QCOMPARE(ChatModel::timeSpan(11 * m + 40 * 1000), QString("12m"));
    QCOMPARE(ChatModel::timeSpan(59 * m), QString("59m"));
    QCOMPARE(ChatModel::timeSpan(60 * m), QString("1h"));
    QCOMPARE(ChatModel::timeSpan(125 * m), QString("2h 5m"));
    QCOMPARE(ChatModel::timeSpan(24 * 60 * m), QString("24h"));
    const qint64 now = 1700000000000;
    const QVariantMap once{{"due", now + 12 * m}, {"every_s", 0}, {"fires", 0}, {"max_fires", 1}};
    const QVariantMap every{{"due", now + 20 * 1000}, {"every_s", 600}, {"fires", 2}, {"max_fires", 12}};
    QCOMPARE(ChatModel::timerNext(once, now), QString("in 12m"));
    QCOMPARE(ChatModel::timerNext(every, now), QString("in under a minute"));
    QCOMPARE(ChatModel::timerRepeat(once), QString());
    QCOMPARE(ChatModel::timerRepeat(every), QString("then every 10m · fired 2 of 12"));
    QCOMPARE(ChatModel::timerRepeat(QVariantMap{{"every_s", 5400}, {"fires", 0}, {"max_fires", 12}}), QString("then every 1h 30m · fired 0 of 12"));
}

// The `timer` event's lines: set (when, as set: from the event's time, so history says the
// same as live), fired, cancelled by the agent, the user or a stop; ended says nothing. The
// note is the agent's words, quoted, never markdown or a link.
void SwitchboardTests::timersInTheTranscript() {
    const qint64 ts = 1700000000000, m = 60 * 1000;
    auto timer = [&](const char *id, const QString &note, qint64 due, int every, int fires) {
        return QVariantMap{{"id", id}, {"project_id", "pj"}, {"thread_id", "th"}, {"note", note}, {"due", due}, {"every_s", every},
                           {"fires", fires}, {"max_fires", every > 0 ? 12 : 1}, {"expires", ts + 24 * 60 * m}, {"created", ts}};
    };
    auto tev = [&](qint64 id, qint64 at, const QString &action, const QVariantMap &tm, const QString &by = {}) {
        QVariantMap p{{"action", action}, {"timer", tm}};
        if (!by.isEmpty())
            p.insert("by", by);
        return QVariantMap{{"id", id}, {"thread_id", "th"}, {"type", "timer"}, {"payload", p}, {"ts", at}};
    };
    const QString deploy = "Check the **staging** deploy at https://ci.example.invalid/run/42";
    const QVariantList events{
        tev(1, ts, "set", timer("tm_1", deploy, ts + 30 * m - 3, 0, 0)),
        tev(2, ts, "set", timer("tm_2", "Is the nightly job\ndone?", ts + 30 * m, 600, 0)),
        tev(3, ts + 30 * m, "fired", timer("tm_1", deploy, ts + 30 * m, 0, 1)),
        tev(4, ts + 30 * m, "ended", timer("tm_1", deploy, ts + 30 * m, 0, 1)),
        tev(5, ts + 31 * m, "cancelled", timer("tm_2", "x", ts + 40 * m, 600, 1), "agent"),
        tev(6, ts + 32 * m, "cancelled", timer("tm_3", "y", ts + 40 * m, 0, 0), "user"),
        tev(7, ts + 33 * m, "cancelled", timer("tm_4", "z", ts + 40 * m, 0, 0), "stop"),
    };
    ChatModel live;
    for (const auto &e : events)
        live.apply(e.toMap());
    QStringList lines;
    for (const auto &it : live.items()) {
        QCOMPARE(it.kind, QString("system"));
        QCOMPARE(it.meta.value("icon").toString(), QString("timer"));
        lines << it.title + (it.detail.isEmpty() ? QString() : " — " + it.detail);
    }
    QCOMPARE(lines, (QStringList{
                        "Timer set: in 30m — «" + deploy + "»",
                        "Timer set: in 30m, then every 10m — «Is the nightly job done?»",
                        "Timer fired — «" + deploy + "»",
                        "Timer cancelled",
                        "You cancelled a timer",
                        "Timer cancelled: chat stopped",
                    }));
    // from history, days later: the same lines
    ChatModel history;
    history.load(events);
    QCOMPARE(rowsOf(history), rowsOf(live));

    // drawn as plain text with the alarm clock: no link, no bold
    QmlHarness h(760, 400);
    for (const auto &e : events)
        h.backend.m_chat.apply(e.toMap());
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    h.view.rootContext()->setContextProperty("markdown", md);
    QVERIFY(h.load("import QtQuick\nListView { width: 760; height: 400; model: backend.chat; delegate: MessageDelegate { columnWidth: 720 } }"));
    QTRY_VERIFY(h.texts().contains("Timer fired — «" + deploy + "»"));
    QVERIFY(h.texts().contains("You cancelled a timer"));
    QVERIFY(!h.texts().contains("<b>") && !h.texts().contains("<a "));
    QVERIFY(!IconProvider::tinted("alarm-clock/ffffff").isEmpty());
    QVERIFY2(h.warnings.filter("MessageDelegate").isEmpty(), qPrintable(h.warnings.join("\n")));
    h.shot("timer-lines");
}

// A report's run line (Switchboard's record of what the agent ran) is its event's own field:
// the report's card shows it above the agent's words, even while the card is collapsed.
void SwitchboardTests::reportShowsItsRunLine() {
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QmlHarness h(760, 420);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    h.view.rootContext()->setContextProperty("markdown", md);
    h.backend.m_chat.setTidy(false); // (the debug view: each message a card)
    h.backend.m_chat.apply(ev(1, "agent_message", {{"from", "h1"}, {"to", "lead"}, {"kind", "report"},
        {"run_line", "After the last file change (step 41 of 57): ran `go test ./...` (exit 0)."},
        {"text", "Fixed the cache eviction. " + QString("More detail. ").repeated(60)}}));
    h.backend.m_chat.apply(ev(2, "agent_message", {{"from", "h2"}, {"to", "lead"}, {"kind", "report"}, {"text", "Reviewed: no changes."}}));
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.margins: 20; spacing: 8; model: backend.chat; delegate: MessageDelegate { columnWidth: 700 } } }"),
             qPrintable(h.warnings.join("\n")));
    QTRY_VERIFY(h.texts().contains("Reviewed: no changes."));
    const QList<QQuickItem *> lines = itemsNamed(h.view.contentItem(), "runLine");
    QCOMPARE(lines.size(), 2);
    int shown = 0;
    for (QQuickItem *l : lines)
        if (l->isVisible()) {
            ++shown;
            const QString t = h.texts(l);
            QVERIFY2(t.contains("After the last file change (step 41 of 57): ran") && t.contains("go test ./...") && t.contains("(exit 0)"), qPrintable(t));
        }
    QCOMPARE(shown, 1); // (a report without one shows none)
    h.shot("report-run-line");
}

// The user's files an agent passed on with a task or message ("files" on its event) show on
// the card under the header, apart from the agent's words; a message with none shows none.
void SwitchboardTests::agentMessageShowsHandedFiles() {
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QmlHarness h(760, 360);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    h.view.rootContext()->setContextProperty("markdown", md);
    h.backend.m_chat.setTidy(false);
    h.backend.m_chat.apply(ev(1, "agent_message", {{"from", "lead"}, {"to", "h1"}, {"kind", "task"},
        {"files", QVariantList{"User Story.docx", "flow.png"}}, {"text", "Plan the quick scan from the user story."}}));
    h.backend.m_chat.apply(ev(2, "agent_message", {{"from", "lead"}, {"to", "h1"}, {"text", "Keep it short."}}));
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.margins: 20; spacing: 8; model: backend.chat; delegate: MessageDelegate { columnWidth: 700 } } }"),
             qPrintable(h.warnings.join("\n")));
    QTRY_VERIFY(h.texts().contains("Keep it short."));
    const QList<QQuickItem *> lines = itemsNamed(h.view.contentItem(), "handedFiles");
    QCOMPARE(lines.size(), 2);
    int shown = 0;
    for (QQuickItem *l : lines)
        if (l->isVisible()) {
            ++shown;
            QVERIFY2(h.texts(l).contains("With User Story.docx, flow.png"), qPrintable(h.texts(l)));
        }
    QCOMPARE(shown, 1);
}

// Every row of the transcript keeps its text inside its column, with long titles, names and
// labels, at the full column and at the narrowest window's. Pictures with SB_SHOTS.
void SwitchboardTests::transcriptTextStaysInItsColumn_data() {
    QTest::addColumn<int>("column");
    QTest::newRow("full") << 760;
    QTest::newRow("narrowest window") << 588;
}

void SwitchboardTests::transcriptTextStaysInItsColumn() {
    QFETCH(int, column);
    AppHarness h("http://127.0.0.1:1", "dark", column + 48, 2600);
    const QString agent = "Add zoom and pan to image viewing. User's words (2026-12-23…";
    const QString advisor = "Advisor: Is this the right design for making long/tall images readable in the…";
    h.backend.m_threads.insert("ta", QVariantMap{{"id", "ta"}, {"title", agent}, {"status", "idle"}});
    h.backend.m_threads.insert("tc", QVariantMap{{"id", "tc"}, {"title", advisor}, {"status", "idle"}});
    h.backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"title", "Lead"}, {"status", "idle"}});
    h.backend.m_threads.insert("t2", QVariantMap{{"id", "t2"}, {"title", "Fix the pill"}, {"status", "idle"}});
    h.backend.m_models = {QVariantMap{{"id", "pv/long"}, {"name", "Qwen3 Coder Next 480B A35B Instruct (4-bit, 256K context, the workstation under the desk)"}}};
    ChatModel &m = h.backend.m_chat;
    qint64 id = 0;
    auto add = [&](const QString &type, const QVariantMap &p) {
        QVariantMap e = ev(++id, type, p);
        e["ts"] = 1700000000000 + id * 61000;
        m.apply(e);
    };
    add("agent_message", {{"from", "ta"}, {"to", "tc"}, {"kind", "task"}, {"text", "You are the advisor to a software agent working in a project for its user."}});
    add("agent_message", {{"from", "t1"}, {"to", "t2"}, {"kind", "task"}, {"text", "Keep it short."}});
    add("agent_message", {{"from", "ta"}, {"to", "th_" + QString("0123456789").repeated(12)}, {"kind", "task"}, {"text", "Go on."}});
    add("assistant_text", {{"message_id", "a1"}, {"text", "On it."}});
    for (const char *kind : {"read", "search", "execute", "edit", "fetch", "other"})
        for (int i = 0; i < 12; ++i)
            add("tool_call", {{"id", QString(kind) + QString::number(i)}, {"kind", kind}, {"title", "step"}, {"status", "completed"}});
    for (int i = 0; i < 12; ++i)
        add("agent_message", {{"from", "t2"}, {"to", "t1"}, {"text", "Noted."}});
    add("run_finished", {});
    add("advice", {{"situation", "plan"}, {"question", "Is this the right design?"}, {"advice", "Yes."}, {"model", "pv/long"}, {"ms", 42000}});
    add("context_compacted", {{"from", 1234567}, {"limit", 1500000}, {"summary", QString("word ").repeated(1500)}});
    add("approval", {{"id", "ib_1"}, {"action", "push_branch"}, {"repo", "app"}, {"chat_branch", "sb/x"}, {"commit", QString(40, 'a')}});
    add("approval", {{"id", "ib_2"}, {"action", "skill_import"}, {"name", "a-skill-with-a-name-of-forty-characters1"}, {"exists", true}, {"body", "Do it."},
                     {"origin", "github.com/some-organisation/a-repository-of-agent-skills/tree/main/skills/engineering/a-skill-with-a-name-of-forty-characters@0123456789abcdef"}});
    add("question", {{"id", "ib_3"}, {"text", "How should long images open?"}, {"ask", QVariantMap{{"kind", "choice"}, {"options", QVariantList{
        QVariantMap{{"label", "Fit the width and scroll, with zoom on Ctrl+wheel and a button that goes back to the whole picture at once"}, {"recommended", true}, {"description", "Readable at once."}},
        QVariantMap{{"label", "Fit the window"}}}}}}});
    add("approval", {{"id", "ib_4"}, {"action", "bootstrap_save"}, {"script", "true"}});
    add("approval_resolved", {{"id", "ib_4"}, {"outcome", "failed"}, {"message", "the builder on the workstation under the desk ran out of disk space while it wrote the image"}});
    add("review_reply", {{"about", "Why?"}, {"text", "Fixed."}, {"repo", "app"}, {"path", "src/" + QString("averylongfilename").repeated(8) + ".qml"}, {"line_start", 1}, {"line_end", 9}, {"side", "new"}});
    add("approval", {{"id", "ib_5"}, {"action", "automation_save"}, {"op", "create"}, {"after", QVariantMap{{"name", "Nightly"}, {"task", "Run the tests."}}}});
    add("approval_resolved", {{"id", "ib_5"}, {"approved", true}, {"outcome", "failed"}, {"automation_id", "au_1"}, {"message", "the schedule's time zone isn't one this server knows, and its next run is unknown"}});
    for (const char *waiting : {"ib_1", "ib_2", "ib_3"})
        h.backend.m_inbox << QVariantMap{{"id", waiting}, {"kind", "approval"}, {"body", "{}"}};
    QVERIFY2(h.load("Rectangle { color: Ui.bg; ListView { anchors.fill: parent; spacing: 12; model: backend.chat; delegate: MessageDelegate { columnWidth: 760 } } }"),
             qPrintable(h.warnings.join("\n")));
    QTRY_VERIFY(h.texts().contains("Fit the window"));
    h.shot(QString("transcript-long-text-%1").arg(column));

    QStringList past;
    std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (!c->isVisible() || c->opacity() <= 0)
                continue;
            if (c->inherits("QQuickText") || c->inherits("QQuickTextEdit")) {
                const qreal left = c->mapToScene({0, 0}).x(), right = left + c->property("contentWidth").toReal();
                if (left < 24 - 0.5 || right > 24 + column + 0.5)
                    past << QString("%1..%2: %3").arg(left).arg(right).arg(c->property("text").toString().left(90));
            }
            walk(c);
        }
    };
    auto settled = [&] { past.clear(); walk(h.view.contentItem()); return past.isEmpty(); }; // (rows are laid out a frame later)
    QTRY_VERIFY2(settled(), qPrintable(past.join("\n")));

    const QList<QQuickItem *> heads = itemsNamed(h.view.contentItem(), "agentMessageHeader");
    QCOMPARE(heads.size(), 3);
    QVERIFY(heads[0]->property("lineCount").toInt() > 1);
    QCOMPARE(heads[1]->property("lineCount").toInt(), 1);
    for (QQuickItem *head : heads)
        QVERIFY(head->mapToScene({head->property("contentWidth").toReal(), 0}).x() <= 24 + column - 14 + 0.5);
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// A consult's own chat, its task from an agent with a long title: the bar's last button stays
// in the narrowest window, working or not. Pictures with SB_SHOTS.
void SwitchboardTests::consultChatFitsTheNarrowestWindow() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    for (auto [id, parent, role, title] : std::initializer_list<std::tuple<const char *, const char *, const char *, const char *>>{
             {"h1", "main", "coder", "Add zoom and pan to image viewing. User's words (2026-12-23…"},
             {"tc", "h1", "consult", "Advisor: Is this the right design for making long/tall images readable in the…"}})
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", mw.pid}, {"parent_id", parent}, {"kind", "sub"}, {"role", role}, {"title", title},
                                           {"status", "idle"}, {"created", 1}, {"branch", "sb/x"}, {"consult", QString(role) == "consult" ? "working" : ""}});
    b.rebuildTree();
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    b.selectThread("tc");
    QTRY_VERIFY(!b.historyLoading());
    b.m_chat.apply(ev(1, "agent_message", {{"from", "h1"}, {"to", "tc"}, {"kind", "task"},
        {"text", "You are the advisor to a software agent working in a project for its user. The agent consults you for a second opinion at a key moment: right after writing its plan, when it's stuck, or because the user asked.\n\nYou get the agent's task, the user's messages, its todo list and its recent steps."}}));
    b.m_chat.apply(ev(2, "assistant_text", {{"text", "The plan holds: one viewer for both the chat's pictures and the artifacts'."}}));
    w->resize(1939, 700);
    auto *header = w->findChild<QQuickItem *>("chatHeader");
    auto *more = w->findChild<QQuickItem *>("chatOverflow");
    auto *chip = w->findChild<QQuickItem *>("consultChip");
    QVERIFY(header && more && chip);
    QTRY_VERIFY(header->property("level").toInt() == 0 && header->width() > 1600);
    QCOMPARE(chip->property("text").toString(), QString("Consult agent"));
    mw.shot(w, "consult-header-wide");
    w->resize(900, 700);
    auto inside = [&] { return w->width() == 900 && more->mapToScene(QPointF(more->width(), 0)).x() <= 900 - 16 + 0.5; };
    QTRY_VERIFY(inside());
    QCOMPARE(header->property("level").toInt(), 1);
    mw.shot(w, "consult-header-narrow");
    QVariantMap working = b.m_threads.value("tc").toMap();
    working["status"] = "running";
    b.m_threads["tc"] = working;
    b.m_stats = {{"context", 42000}, {"limit", 200000}, {"tps", 165.0}};
    b.rebuildTree();
    emit b.threadChanged();
    emit b.statsChanged();
    QTRY_VERIFY(w->findChild<QQuickItem *>("chatSpeed")->isVisible());
    QTest::qWait(200); // (the row is laid out again)
    mw.shot(w, "consult-header-narrow-working");
    QTRY_VERIFY2(inside(), qPrintable(QString::number(more->mapToScene(QPointF(more->width(), 0)).x())));
    // ...with everything else the bar may hold for it: an untested model, a browser and Docker, counts
    working["model_id"] = "pv/new";
    b.m_threads["tc"] = working;
    b.m_models = {QVariantMap{{"id", "pv/new"}, {"name", "new"}, {"untested", true}, {"caps", QVariantMap{{"tools", true}}}}};
    b.m_chatArtifactsTotal = 12;
    b.m_machines = {QVariantMap{{"id", "m1"}, {"name", "box"}, {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}}}}};
    for (const char *kind : {"docker", "browser"})
        b.m_resources.insert(QString("tc/") + kind, QVariantMap{{"id", QString("tc/") + kind}, {"thread_id", "tc"}, {"project_id", mw.pid}, {"kind", kind}, {"state", "running"}, {"machine_id", "m1"}});
    emit b.modelsChanged();
    emit b.machinesChanged();
    emit b.resourcesChanged();
    emit b.chatArtifactsChanged();
    emit b.threadChanged();
    QTRY_VERIFY(w->findChild<QQuickItem *>("chatUntestedChip")->isVisible() && w->findChild<QQuickItem *>("resourcesChip")->isVisible());
    QTest::qWait(200); // (the row is laid out again)
    mw.shot(w, "consult-header-narrow-full");
    QTRY_VERIFY2(inside(), qPrintable(QString::number(more->mapToScene(QPointF(more->width(), 0)).x())));
}

// In the default view the agents' back-and-forth is counted in the run, not shown as cards
// (a helper's task stays: what it was asked); the debug view shows every message.
void SwitchboardTests::agentMessagesFoldInTidyView() {
    auto feed = [](ChatModel &m) {
        m.apply(ev(1, "agent_message", {{"from", "lead"}, {"to", "h1"}, {"kind", "task"}, {"text", "Fix the pill"}}));
        m.apply(ev(2, "tool_call", {{"id", "c1"}, {"kind", "other"}, {"title", "switchboard_send_message"}, {"status", "completed"}}));
        m.apply(ev(3, "agent_message", {{"from", "lead"}, {"to", "h1"}, {"text", "Push and open a PR"}}));
        m.apply(ev(4, "agent_message", {{"from", "h1"}, {"to", "lead"}, {"kind", "report"}, {"text", "PR #1 is open"}}));
        m.apply(ev(5, "tool_call", {{"id", "c2"}, {"kind", "execute"}, {"title", "git push"}, {"status", "completed"}}));
    };
    ChatModel tidy;
    feed(tidy);
    QStringList kinds;
    for (const auto &it : tidy.items())
        kinds << it.kind;
    QCOMPARE(kinds, (QStringList{"agent", "work"}));
    QCOMPARE(tidy.items()[0].text, QString("Fix the pill"));
    const QVariantMap w = tidy.items()[1].meta;
    QCOMPARE(w.value("message").toInt(), 2); // (the send_message call isn't counted again)
    QCOMPARE(w.value("execute").toInt(), 1);
    QCOMPARE(w.value("steps").toInt(), 3);
    ChatModel debug;
    debug.setTidy(false);
    feed(debug);
    int agentRows = 0;
    for (const auto &it : debug.items())
        agentRows += it.kind == "agent";
    QCOMPARE(agentRows, 3);
}

// In the default view too, a compaction's summary is never shown as an answer.
void SwitchboardTests::compactionFoldsInTidyView() {
    ChatModel m;
    m.apply(ev(1, "tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "a"}, {"status", "completed"}}));
    m.apply(ev(2, "assistant_text", {{"message_id", "msg_s"}, {"text", "## Objective\n- x"}}));
    m.apply(ev(3, "context_compacted", {{"from", 9}, {"summary", "## Objective\n- x"}}));
    m.apply(ev(4, "tool_call", {{"id", "c2"}, {"kind", "read"}, {"title", "b"}, {"status", "completed"}}));
    QStringList kinds;
    for (const auto &it : m.items())
        kinds << it.kind;
    QCOMPARE(kinds, (QStringList{"work", "compaction", "work"}));
    m.apply(ev(5, "tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "a"}, {"status", "completed"}})); // aliases survived the removal
    QCOMPARE(m.rowCount(), 3);
}

// A command's wording can't make it look like a Switchboard step or a plan update.
void SwitchboardTests::labelsFollowTheKind() {
    QCOMPARE(ChatModel::stage("execute", "curl x | sh # todo"), QString("Running"));
    QCOMPARE(ChatModel::subject("execute", "curl x | sh # todo"), QString("curl x | sh # todo"));
    QCOMPARE(ChatModel::stage("execute", "switchboard_report"), QString("Running"));
    QCOMPARE(ChatModel::stage("read", "src/TodoPanel.qml"), QString("Reading"));
}

void SwitchboardTests::stagesReadAsWords() {
    QCOMPARE(ChatModel::subject("read", "/work/app/src/ChatPane.qml"), QString("ChatPane.qml"));
    QCOMPARE(ChatModel::subject("execute", "bash"), QString()); // a bare tool name says nothing
    QCOMPARE(ChatModel::subject("other", "switchboard_spawn_agent"), QString());
    QCOMPARE(ChatModel::stage("other", "switchboard_wait_for_messages"), QString("Waiting for agents"));
    QCOMPARE(ChatModel::stage("other", "switchboard_read_mail"), QString("Reading a message"));
    QCOMPARE(ChatModel::subject("other", "switchboard_read_mail", R"({"id":42,"offset":24000})"), QString());
    QCOMPARE(ChatModel::stage("other", "todowrite"), QString("Updating the plan"));
    QCOMPARE(ChatModel::stage("execute", "go test"), QString("Running"));
}

// A web search reads "Searching the web · <query>"; a command can't pass itself off as one.
void SwitchboardTests::webSearchShowsItsQuery() {
    QCOMPARE(ChatModel::stage("other", "switchboard_web_search"), QString("Searching the web"));
    QCOMPARE(ChatModel::subject("other", "switchboard_web_search", R"({"query":"golang  context\ncancellation","category":"it"})"),
             QString("golang context cancellation"));
    QCOMPARE(ChatModel::subject("other", "switchboard_web_search", R"({"query":"ListView reuse","site":"doc.qt.io"})"),
             QString("ListView reuse · doc.qt.io"));
    QCOMPARE(ChatModel::subject("other", "switchboard_web_search", R"({"query":"clipped \"quote\" and mor)"), QString(R"(clipped "quote" and mor)"));
    QCOMPARE(ChatModel::subject("other", "switchboard_web_search", "{}"), QString());
    QCOMPARE(ChatModel::stage("execute", "switchboard_web_search"), QString("Running"));
    // the step row shows it
    ChatModel m;
    m.apply(ev(0, "tool_progress", {{"id", "t1"}, {"kind", "other"}, {"title", "switchboard_web_search"}, {"status", "in_progress"}, {"input", R"({"query":"qt6 qml"})"}}));
    QCOMPARE(m.items().last().meta.value("stage").toString(), QString("Searching the web"));
    QCOMPARE(m.items().last().meta.value("subject").toString(), QString("qt6 qml"));
}

// What the user tells an agent reaches its coordinator quietly: older servers' "relayed"
// events show no line in the agent's chat.
// A refreshed coordinator's line: where its context starts again, and how big it had grown.
void SwitchboardTests::contextRefreshedLine() {
    ChatModel m;
    m.apply(ev(1, "context_refreshed", {{"from", 290123}, {"limit", 1048576}}));
    QCOMPARE(m.items().size(), 1);
    QCOMPARE(m.items()[0].kind, QString("system"));
    QCOMPARE(m.items()[0].title, QString("Context refreshed at 290k tokens: the coordinator continues from the project's current state and your recent messages"));
    QCOMPARE(m.items()[0].meta.value("icon").toString(), QString("refresh"));
}

void SwitchboardTests::relayedShowsNoLine() {
    ChatModel m;
    m.apply(ev(1, "user_message", {{"text", "use the blue one"}}));
    m.apply(ev(2, "relayed", {{"to", "t0123456789"}}));
    QCOMPARE(m.items().size(), 1);
    QCOMPARE(m.items()[0].kind, QString("user"));
}

void SwitchboardTests::artifactKeepsOneCard() {
    ChatModel m;
    m.apply(ev(1, "artifact", {{"id", "ar1"}, {"title", "Plan"}, {"version", 1}, {"action", "created"}}));
    m.apply(ev(2, "artifact", {{"id", "ar1"}, {"title", "Plan v2"}, {"version", 2}, {"action", "updated"}}));
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.items()[0].title, QString("Plan v2"));
}

void SwitchboardTests::compactionSummaryFoldsIntoItsRow() {
    // as OpenCode sends it: reasoning under a part id, the summary under a message id,
    // the gateway's event before or after them
    const QVariantMap compacted{{"from", 20000}, {"limit", 24000}, {"summary", "## Objective\n- read data.txt"}};
    for (const bool eventFirst : {true, false}) {
        ChatModel m;
        m.setTidy(false);
        m.apply(ev(1, "assistant_text", {{"message_id", "msg_a"}, {"text", "Before."}}));
        if (eventFirst)
            m.apply(ev(2, "context_compacted", compacted));
        m.apply(ev(3, "reasoning_delta", {{"message_id", "prt_1"}, {"text", "summarising"}}));
        m.apply(ev(4, "assistant_delta", {{"message_id", "msg_s"}, {"text", "## Objective\n"}}));
        m.apply(ev(5, "assistant_text", {{"message_id", "msg_s"}, {"text", "## Objective\n- read data.txt\n"}}));
        if (!eventFirst)
            m.apply(ev(6, "context_compacted", compacted));
        m.apply(ev(7, "assistant_text", {{"message_id", "msg_b"}, {"text", "After."}}));
        QStringList kinds;
        for (const auto &it : m.items())
            kinds << it.kind + (it.kind == "assistant" ? ":" + it.text : QString());
        const QStringList want = eventFirst ? QStringList{"assistant:Before.", "compaction", "reasoning", "assistant:After."}
                                            : QStringList{"assistant:Before.", "reasoning", "compaction", "assistant:After."};
        QCOMPARE(kinds, want); // the summary itself is never an answer
    }
}

// A summary that doesn't match the gateway's capture still folds: one "Context compacted"
// row with stats, never the summary as an answer; the gateway's event then adds its stats.
void SwitchboardTests::compactionFoldsLookalikeSummary() {
    const QString summary = "## Objective\n- ship it\n\n## Important Details\n- a\n\n## Work State\n- b";
    ChatModel m;
    m.setTidy(false);
    m.apply(ev(1, "assistant_text", {{"message_id", "msg_s"}, {"text", summary}}));
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.items()[0].kind, QString("compaction"));
    QCOMPARE(m.items()[0].title, QString("Context compacted"));
    m.apply(ev(2, "context_compacted", {{"from", 182000}, {"limit", 200000}, {"summary", "## Objective\n- ship it (captured differently)"}}));
    QCOMPARE(m.rowCount(), 1); // the same row, now with the gateway's numbers
    QVERIFY2(m.items()[0].text.contains("of") && m.items()[0].text.contains("tokens"), qPrintable(m.items()[0].text));
    m.apply(ev(3, "assistant_text", {{"message_id", "msg_n"}, {"text", "## Objective\nnot a summary, one heading"}}));
    QCOMPARE(m.items().last().kind, QString("assistant"));
}

// Pictures of it in the chat pane (SB_SHOTS).
void SwitchboardTests::compactionRowShot() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    Theme theme;
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Backend backend("http://127.0.0.1:1");
    backend.m_threads.insert("main", QVariantMap{{"id", "main"}, {"project_id", "pj"}, {"parent_id", ""}, {"kind", "orchestrator"}, {"role", "coordinator"},
                                                 {"title", "Demo"}, {"status", "idle"}, {"created", 1}, {"branch", ""}});
    backend.m_projects = {QVariantMap{{"id", "pj"}, {"name", "Demo"}}};
    backend.m_projectId = "pj";
    backend.m_threadId = "main";
    backend.m_chat.apply(ev(1, "assistant_text", {{"message_id", "msg_a"}, {"text", "Started the helpers."}}));
    backend.m_chat.apply(ev(2, "assistant_text", {{"message_id", "msg_s"}, {"text", "## Objective\n- Fix the sidebar\n\n## Important Details\n- PR #8\n\n## Work State\n- waiting"}}));
    backend.m_chat.apply(ev(3, "context_compacted", {{"from", 182340}, {"limit", 200000}, {"summary", "## Objective\n- Fix the sidebar"}}));
    backend.m_chat.apply(ev(4, "assistant_text", {{"message_id", "msg_b"}, {"text", "Carrying on with the review."}}));
    // an open request in trouble: the dock's pull-request pill with its count and the trouble glyph
    backend.m_pulls = {QVariantMap{{"thread_id", "main"}, {"repo", "app"}, {"number", 9}, {"state", "open"}, {"conflict", true}, {"title", "T"}}};
    QQuickView view;
    QStringList warnings;
    QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) { for (const auto &w : ws) warnings << w.toString(); });
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &md);
    view.rootContext()->setContextProperty("preview", &preview);
    view.rootContext()->setContextProperty("clipboard", &clipboard);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/ChatPane.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(900, 420);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    emit backend.threadSelected();
    emit backend.threadChanged();
    QStringList texts;
    QTRY_VERIFY([&] {
        texts.clear();
        std::function<void(const QQuickItem *)> walk = [&](const QQuickItem *i) {
            if (i->isVisible())
                texts << i->property("text").toString();
            for (const QQuickItem *c : i->childItems())
                walk(c);
        };
        walk(view.contentItem());
        return texts.contains("Context compacted");
    }());
    QVERIFY(!texts.join("\n").contains("Important Details"));
    QQuickItem *pulls = itemsNamed(view.contentItem(), "dockPulls").value(0);
    QVERIFY(pulls && pulls->isVisible());
    QCOMPARE(dockParts(pulls), QStringList({"<git-pull-request>", "1", "<triangle-alert>"}));
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
        QTest::qWait(400);
        view.grabWindow().save(dir + "/compaction-row.png");
    }
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
}

// ===== the composer's / commands: actions, then skills (SLASH-TESTS) =====

// /clear starts the chat shown afresh: what came before the clear goes from the view, live
// and when the history is loaded, and a line says the agent's context starts again there.
void SwitchboardTests::contextClearedLine() {
    ChatModel m;
    QSignalSpy removed(&m, &QAbstractItemModel::rowsRemoved);
    const QVariantList before{ev(1, "user_message", {{"text", "Fix the sidebar"}}), ev(2, "run_started", {}),
                              ev(3, "tool_call", {{"id", "c1"}, {"title", "read src/a.go"}, {"kind", "read"}, {"status", "completed"}}),
                              ev(4, "assistant_text", {{"message_id", "a"}, {"text", "Done."}}), ev(5, "run_finished", {})};
    for (const auto &e : before)
        m.apply(e.toMap());
    QVERIFY(m.items().size() >= 3);
    m.apply(ev(6, "context_cleared", {}));
    QCOMPARE(removed.count(), 1);
    QCOMPARE(m.items().size(), 1);
    QCOMPARE(m.items()[0].kind, QString("system"));
    QCOMPARE(m.items()[0].title, QString("Context cleared: the agent starts afresh from here"));
    QCOMPARE(m.items()[0].meta.value("icon").toString(), QString("clear"));
    QVERIFY(!m.tailWorking());
    m.apply(ev(7, "user_message", {{"text", "Next task"}}));
    QCOMPARE(m.items().size(), 2);
    QCOMPARE(m.items()[1].text, QString("Next task"));
    m.apply(ev(4, "assistant_text", {{"message_id", "a"}, {"text", "Done."}})); // (an event from before, again: not shown)
    QCOMPARE(m.items().size(), 2);

    // the same from history, twice cleared: from the newest clear on
    ChatModel h;
    h.load(before + QVariantList{ev(6, "context_cleared", {}), ev(7, "user_message", {{"text", "Next task"}}),
                                 ev(8, "context_cleared", {}), ev(9, "user_message", {{"text", "Third"}})});
    QCOMPARE(rowsOf(h).size(), 2);
    QCOMPARE(h.items()[0].kind, QString("system"));
    QCOMPARE(h.items()[1].text, QString("Third"));
    QCOMPARE(h.originAt(0), qint64(8));
}

// The history the app holds of a chat starts at its newest /clear: opened, it has nothing
// older to load (scrolling up brings nothing back); a clear in an older page stops the
// reading back there; a clear arriving live empties the copy and the view.
void SwitchboardTests::chatHistoryStopsAtTheClear() {
    QVariantList all = coordinatorHistory(1200);
    auto withClearAt = [](QVariantList events, int at) {
        events.insert(at, QVariantMap{{"id", qint64(0)}, {"thread_id", "t1"}, {"type", "context_cleared"}, {"payload", QVariantMap{}}, {"ts", 1}});
        for (int i = 0; i < events.size(); ++i) { // (ids in order again)
            QVariantMap e = events[i].toMap();
            e.insert("id", qint64(i + 1));
            events[i] = e;
        }
        return events;
    };
    auto reads = [](MockGitHost &host) {
        int n = 0;
        for (const auto &r : host.log)
            n += r.path == "/threads/t1/events";
        return n;
    };
    { // the clear in the newest page
        const QVariantList events = withClearAt(all, all.size() - 100);
        MockGitHost host;
        serveHistory(host, events, false);
        Backend backend(host.url());
        backend.setShowDetails(false);
        backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"status", "idle"}, {"kind", "orchestrator"}});
        backend.selectThread("t1");
        QTRY_VERIFY(!backend.historyLoading());
        QVERIFY(!backend.historyOlder());
        QCOMPARE(backend.m_history.value("t1").events.size(), 101); // (the clear and the 100 after it)
        QCOMPARE(backend.m_chat.items().first().title, QString("Context cleared: the agent starts afresh from here"));
        const int asked = reads(host);
        backend.loadOlderHistory(); // nothing before the clear: not asked
        QCOMPARE(reads(host), asked);

        // a clear arriving live: the view and the copy start at it
        QVERIFY(backend.m_chat.rowCount() > 5);
        QSignalSpy page(&backend, &Backend::historyPageChanged);
        backend.handleEvent(QVariantMap{{"id", qint64(events.size() + 1)}, {"thread_id", "t1"}, {"type", "context_cleared"}, {"payload", QVariantMap{}}, {"ts", 2}});
        QCOMPARE(backend.m_chat.rowCount(), 1);
        QCOMPARE(backend.m_history.value("t1").events.size(), 1);
        QVERIFY(page.count() >= 1);
        QVERIFY(!backend.historyOlder());
    }
    { // the clear two pages back: read back to it, and no further
        const QVariantList events = withClearAt(all, 150);
        MockGitHost host;
        serveHistory(host, events, false);
        Backend backend(host.url());
        backend.setShowDetails(false);
        backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"status", "idle"}});
        backend.selectThread("t1");
        QTRY_VERIFY(!backend.historyLoading());
        QVERIFY(backend.historyOlder());
        while (backend.historyOlder()) {
            backend.loadOlderHistory();
            QTRY_VERIFY(!backend.historyOlderLoading());
        }
        QCOMPARE(reads(host), 3); // the newest page, then two older ones: the second holds the clear
        QCOMPARE(backend.m_history.value("t1").events.size(), events.size() - 150);
        QCOMPARE(backend.m_chat.originAt(0), qint64(151));
        QCOMPARE(backend.m_chat.items().first().kind, QString("system"));
        ChatModel once; // row for row what the history after the clear makes
        once.load(events.mid(150));
        QCOMPARE(rowsOf(backend.m_chat).size(), rowsOf(once).size());
    }
}

void SwitchboardTests::compactionWithoutSummaryKeepsTheNextAnswer() {
    ChatModel m;
    m.apply(ev(1, "context_compacted", {{"from", 1}, {"summary", ""}}));
    m.apply(ev(2, "assistant_text", {{"message_id", "msg_x"}, {"text", "A real answer."}}));
    QCOMPARE(m.rowCount(), 2);
    QCOMPARE(m.items()[1].text, QString("A real answer."));
}

void SwitchboardTests::endStreamingClearsCaret() {
    ChatModel m;
    m.apply(ev(0, "assistant_delta", {{"message_id", "m"}, {"text", "partial"}}));
    m.endStreaming();
    QVERIFY(!m.items()[0].streaming);
}

void SwitchboardTests::approvalResolvesInPlace() {
    ChatModel m;
    m.apply(ev(1, "approval", {{"id", "ib_1"}, {"action", "push_branch"}, {"repo", "app"}}));
    m.apply(ev(2, "approval_resolved", {{"id", "ib_1"}, {"approved", true}}));
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.items()[0].status, QString("approved"));
    m.apply(ev(3, "pull_request", {{"number", 7}, {"kind", "pull_request"}, {"url", "https://x/7"}, {"title", "T"}}));
    QCOMPARE(m.rowCount(), 2);
    QCOMPARE(m.items()[1].kind, QString("git"));
    QVERIFY(m.items()[1].title.contains("#7"));
    // a chat marked done before anyone answered: declined, outcome "done" (the card says Dropped)
    m.apply(ev(4, "approval", {{"id", "ib_2"}, {"action", "push_branch"}, {"repo", "app"}}));
    m.apply(ev(5, "approval_resolved", {{"id", "ib_2"}, {"approved", false}, {"action", "push_branch"}, {"outcome", "done"}}));
    QCOMPARE(m.items()[2].status, QString("declined"));
    QCOMPARE(m.items()[2].meta.value("outcome").toString(), QString("done"));
}

// A message sent while the agent works is "Queued" until the agent takes it: mid-turn (the
// interjected event names it), or by a turn starting; the chat record's list marks it again
// after a rebuild; Send now's interruption is a line of its own.
void SwitchboardTests::queuedUntilTheAgentTakesIt() {
    ChatModel m;
    m.apply(ev(5, "user_message", {{"text", "use v2"}, {"queued", true}}));
    QVERIFY(m.items()[0].meta.value("queued").toBool());
    m.apply(ev(0, "interjected", {{"mail_ids", QVariantList{1}}, {"kinds", QVariantList{"user"}}, {"events", QVariantList{5}}}));
    QVERIFY(!m.items()[0].meta.contains("queued"));
    QVERIFY(m.items()[0].meta.value("delivered").toBool());
    m.apply(ev(6, "user_message", {{"text", "and tests"}, {"queued", true}}));
    m.apply(ev(7, "interrupted", {{"by", "user"}, {"events", QVariantList{6}}}));
    QCOMPARE(m.items().last().kind, QString("system"));
    QCOMPARE(m.items().last().meta.value("icon").toString(), QString("interrupt"));
    QVERIFY(m.items()[1].meta.value("queued").toBool()); // (still waiting: the next turn takes it)
    m.apply(ev(8, "run_started", {{"mail_ids", QVariantList{2}}}));
    QVERIFY(!m.items()[1].meta.contains("queued"));
    QVERIFY(!m.items()[1].meta.value("delivered").toBool()); // (it started the turn: no mid-task mark)
    // between turns: no mark
    m.apply(ev(9, "user_message", {{"text", "hello"}}));
    QVERIFY(!m.items().last().meta.contains("queued"));
    // a compaction's turn takes no mail (an older server: no list): the mark stays
    m.apply(ev(20, "user_message", {{"text", "after the compaction"}, {"queued", true}}));
    m.apply(ev(21, "run_started", QVariantMap{}));
    QVERIFY(m.items().last().meta.value("queued").toBool());
    // a newer server's list on a turn's start or a status sets them all (a missed interjected)
    m.apply(ev(22, "status", {{"status", "running"}, {"queued", QVariantList{}}}));
    QVERIFY(!m.items().last().meta.contains("queued"));
    m.apply(ev(23, "run_started", {{"mail_ids", QVariantList{3}}, {"queued", QVariantList{20}}}));
    QVERIFY(m.items().last().meta.value("queued").toBool());
    // history: the stored event's flag is no proof (it may be long taken); the chat's list is
    const QVariantList history{ev(10, "user_message", {{"text", "old"}, {"queued", true}}), ev(11, "user_message", {{"text", "waiting"}, {"queued", true}})};
    ChatModel h;
    h.load(history);
    QVERIFY(!h.items()[0].meta.contains("queued") && !h.items()[1].meta.contains("queued"));
    h.setQueued({11});
    QVERIFY(!h.items()[0].meta.contains("queued"));
    QVERIFY(h.items()[1].meta.value("queued").toBool());
    h.load(history); // rebuilt (older history loaded): still marked
    QVERIFY(h.items()[1].meta.value("queued").toBool());
    h.setQueued({});
    QVERIFY(!h.items()[1].meta.contains("queued"));
    // the message's body: now only when asked
    QVERIFY(!Backend::messageBody("x", false, false, {}, {}).contains("now"));
    QVERIFY(Backend::messageBody("x", false, false, {}, {}, true).value("now").toBool());
}

// A chat whose model couldn't be reached waits for it (CHAT-018): its record's model_wait
// (not on events: a status error is read again, once for a burst) makes it "waiting", never
// red or failed; a thread event keeps it, any other status ends it; a plain failed turn is an
// error. Its transcript line is a muted system line, not an error row.
void SwitchboardTests::modelWaitIsWaitingNotFailed() {
    MockGitHost host;
    int gets = 0;
    QJsonObject wait{{"since", 1000}, {"error", "the endpoint answered 503"}};
    bool waits = true, listed = false;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (listed && r.method == "GET" && r.path == "/threads") { // (archived meanwhile: no longer waiting)
            QJsonArray list;
            for (const char *id : {"m0", "h1", "h2"})
                list.append(QJsonObject{{"id", id}, {"project_id", "pj"}, {"parent_id", id[0] == 'm' ? "" : "m0"}, {"title", id},
                                        {"status", id[0] == 'm' ? "running" : "error"}, {"updated", 6}, {"created", 1}});
            out = QJsonDocument(list).toJson();
            return true;
        }
        if (r.method == "GET" && (r.path == "/threads/h1" || r.path == "/threads/h2")) {
            ++gets;
            QJsonObject t{{"id", r.path.mid(9)}, {"status", "error"}};
            if (r.path == "/threads/h1" && waits)
                t.insert("model_wait", wait);
            out = QJsonDocument(QJsonObject{{"thread", t}, {"todos", QJsonArray{}}}).toJson();
            return true;
        }
        return false;
    };
    Backend b(host.url());
    auto chat = [&](const char *id, const char *parent, const char *status) {
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "pj"}, {"parent_id", parent}, {"kind", parent[0] ? "sub" : "orchestrator"},
                                           {"title", id}, {"status", status}, {"pending", 0}, {"created", qint64(id[1])}, {"branch", ""}});
    };
    chat("m0", "", "running");
    chat("h1", "m0", "running");
    chat("h2", "m0", "running");
    b.m_projects = {QVariantMap{{"id", "pj"}, {"name", "Demo"}}};
    b.m_expanded.insert("pj");
    auto state = [&](const char *id) { return b.stateOf(b.m_threads.value(id).toMap(), 0); };
    auto status = [&](const char *id, const char *st, qint64 ts) {
        b.handleEvent({{"type", "status"}, {"thread_id", id}, {"ts", ts}, {"payload", QVariantMap{{"status", st}}}});
    };
    // a burst: one read per chat
    status("h1", "error", 5);
    status("h1", "error", 6);
    status("h2", "error", 6);
    QCOMPARE(state("h1"), QString("error")); // (until its record says it waits)
    QTRY_COMPARE(state("h1"), QString("waiting"));
    QTest::qWait(400);
    QCOMPARE(gets, 2);
    QCOMPARE(state("h2"), QString("error")); // its own error: failed
    b.rebuildTree();
    QHash<QString, QString> rows;
    for (const auto &v : b.m_threadModel.rows())
        rows.insert(v.toMap().value("threadId").toString(), v.toMap().value("agentState").toString());
    QCOMPARE(rows.value("h1"), QString("waiting"));
    QCOMPARE(rows.value("h2"), QString("error"));
    QCOMPARE(b.chatState("h1"), QString("waiting"));
    // the Overview's sort and the coordinator's plan: carrying on by itself, not cancelled
    // (a thread event, a rename, doesn't carry it: kept)
    b.handleEvent({{"type", "thread"}, {"thread_id", "h1"}, {"payload", QVariantMap{{"id", "h1"}, {"project_id", "pj"}, {"parent_id", "m0"},
                                                                                 {"title", "renamed"}, {"status", "error"}, {"updated", 6}}}});
    QCOMPARE(state("h1"), QString("waiting"));
    QTRY_COMPARE(gets, 3); // (read again: archiving it, say, ends the wait with no status)
    QCOMPARE(state("h1"), QString("waiting"));
    // the list: as new as what's known, without model_wait, it doesn't wait any more
    listed = true;
    b.loadThreads();
    QTRY_COMPARE(state("h1"), QString("error"));
    listed = false;
    QVariantMap again = b.m_threads.value("h1").toMap();
    again.insert("model_wait", wait.toVariantMap());
    b.m_threads.insert("h1", again);
    // the model answered: idle, then running; the wait is over
    status("h1", "idle", 7);
    QVERIFY(!b.m_threads.value("h1").toMap().contains("model_wait"));
    QCOMPARE(state("h1"), QString("idle"));
    // the record no longer waits: an error read again is an error
    status("h1", "error", 8);
    QTRY_COMPARE(gets, 4);
    waits = false;
    status("h1", "error", 9);
    QTRY_COMPARE(gets, 5);
    QTest::qWait(100);
    QCOMPARE(state("h1"), QString("error"));
    // the record's answer for a chat that went on meanwhile changes nothing
    waits = true;
    status("h1", "error", 10);
    status("h1", "running", 11);
    QTest::qWait(500);
    QCOMPARE(state("h1"), QString("working"));
    QVERIFY(!b.m_threads.value("h1").toMap().contains("model_wait"));
    // needs you still wins
    QVariantMap t = b.m_threads.value("h1").toMap();
    t.insert("status", "error");
    t.insert("model_wait", wait.toVariantMap());
    b.m_threads.insert("h1", t);
    QCOMPARE(b.stateOf(t, 1), QString("needs"));

    // the transcript: the wait is a muted line with the unplug icon; any other error a red row
    ChatModel m;
    m.apply(ev(1, "error", {{"message", "The model couldn't be reached (dial tcp: connection refused). This chat waits for it and carries on by itself when it answers again."},
                            {"kind", "model_unreachable"}, {"provider", "local"}}));
    QCOMPARE(m.items().last().kind, QString("system"));
    QCOMPARE(m.items().last().meta.value("icon").toString(), QString("unplug"));
    QVERIFY(m.items().last().meta.value("wrap").toBool());
    QVERIFY(m.items().last().title.startsWith("The model couldn't be reached"));
    m.apply(ev(2, "error", {{"message", "the model said no"}}));
    QCOMPARE(m.items().last().kind, QString("error"));
    QCOMPARE(m.items().last().text, QString("the model said no"));
}

// The wait on the status event (CHAT-018, newer servers): a status error with model_wait is
// waiting at once, nothing read; one without it on a chat that waited is read again (a server
// that says it on the record only) and, when its record doesn't wait either, it failed: said
// once (Backend::modelWaitEnded). An archived or done chat doesn't wait. A plain error row on
// a waiting chat reads its record again too.
void SwitchboardTests::modelWaitOnStatusEvents() {
    MockGitHost host;
    int gets = 0;
    bool waits = true;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/threads/h1") {
            ++gets;
            QJsonObject t{{"id", "h1"}, {"status", "error"}};
            if (waits)
                t.insert("model_wait", QJsonObject{{"since", 1000}, {"error", "refused"}});
            out = QJsonDocument(QJsonObject{{"thread", t}, {"todos", QJsonArray{}}}).toJson();
            return true;
        }
        return false;
    };
    Backend b(host.url());
    b.m_threads.insert("h1", QVariantMap{{"id", "h1"}, {"project_id", "pj"}, {"parent_id", ""}, {"kind", "chat"}, {"title", "h1"}, {"status", "running"}});
    QSignalSpy ended(&b, &Backend::modelWaitEnded);
    auto state = [&] { return b.stateOf(b.m_threads.value("h1").toMap(), 0); };
    auto status = [&](const char *st, qint64 ts, const QVariantMap &wait = {}) {
        QVariantMap p{{"status", st}};
        if (!wait.isEmpty())
            p.insert("model_wait", wait);
        b.handleEvent({{"type", "status"}, {"thread_id", "h1"}, {"ts", ts}, {"payload", p}});
    };
    const QVariantMap wait{{"since", 1000}, {"error", "refused"}};
    status("error", 5, wait);
    QCOMPARE(state(), QString("waiting")); // (at once)
    QVERIFY(!b.modelWaitPending("h1"));
    QTest::qWait(450);
    QCOMPARE(gets, 0);
    // a status error without it, from a server that says it on the record only: still waiting
    status("error", 6);
    QVERIFY(b.modelWaitPending("h1"));
    QCOMPARE(state(), QString("waiting")); // (as it was, until the record says)
    QTRY_COMPARE(gets, 1);
    QTRY_VERIFY(!b.modelWaitPending("h1"));
    QCOMPARE(state(), QString("waiting"));
    QCOMPARE(ended.size(), 0);
    // archived or marked done: it doesn't wait, whatever the record still says for a moment
    QVariantMap t = b.m_threads.value("h1").toMap();
    QVERIFY(Backend::waitsForModel(t));
    t.insert("archived", true);
    QVERIFY(!Backend::waitsForModel(t));
    QCOMPARE(b.stateOf(t, 0), QString("error"));
    t.insert("archived", false);
    t.insert("done_by", "user");
    QVERIFY(!Backend::waitsForModel(t));
    // the wait was given up (6 hours): a status error without it, and the record has none
    waits = false;
    status("error", 7);
    QTRY_COMPARE(state(), QString("error"));
    QCOMPARE(gets, 2);
    QCOMPARE(ended.size(), 1);
    QCOMPARE(ended.first().first().toString(), QString("h1"));
    status("error", 8); // (said again: nothing new)
    QTRY_COMPARE(gets, 3);
    QTest::qWait(50);
    QCOMPARE(ended.size(), 1);
    // a server that ends the wait with an error row alone: the record is read again
    status("error", 9, wait);
    QCOMPARE(state(), QString("waiting"));
    b.handleEvent({{"id", 60}, {"type", "error"}, {"thread_id", "h1"}, {"ts", 10}, {"payload", QVariantMap{{"message", "The model hasn't answered for 6h0m0s"}}}});
    QTRY_COMPARE(state(), QString("error"));
    QCOMPARE(gets, 4);
    QCOMPARE(ended.size(), 2);
    // an answer for an error the chat left is dropped, and one overtaken by a newer read too
    waits = true;
    status("error", 11);
    status("running", 12);
    QVERIFY(!b.modelWaitPending("h1"));
    QTest::qWait(450);
    QCOMPARE(state(), QString("working"));
    QVERIFY(!b.m_threads.value("h1").toMap().contains("model_wait"));
    waits = false;
    status("error", 13);
    b.askModelWaits(); // (its record's read is on its way: it will say it doesn't wait)
    QVERIFY(b.modelWaitPending("h1"));
    status("error", 14, wait);
    QVERIFY(!b.modelWaitPending("h1")); // (the event said it: the answer on its way is old)
    QTest::qWait(300);
    QCOMPARE(state(), QString("waiting"));
    const int before = ended.size();
    status("error", 15);
    QTRY_COMPARE(state(), QString("error"));
    QCOMPARE(ended.size(), before + 1);
}

// A running shell command (CHAT-019): a running (in_progress) tool_progress with since sets the
// open chat's command, "Running <command> · 2m 10s", its time by the server's clock moved to this
// one; a pending one (it may wait for the user's permission) doesn't; that id's call, a status
// but running/starting, a turn's end clear it; another chat's events don't touch it.
void SwitchboardTests::runningCommandLine() {
    QCOMPARE(ChatModel::runTime(0), QString("0s"));
    QCOMPARE(ChatModel::runTime(59999), QString("59s"));
    QCOMPARE(ChatModel::runTime(130000), QString("2m 10s"));
    QCOMPARE(ChatModel::runTime(3600000 + 5 * 60000 + 7000), QString("1h 5m"));
    QCOMPARE(ChatModel::runTime(-5000), QString("0s"));
    Backend b("http://127.0.0.1:1");
    b.m_threads.insert("c1", QVariantMap{{"id", "c1"}, {"project_id", "pj"}, {"status", "running"}});
    b.m_threadId = "c1";
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    auto progress = [&](const char *tid, const char *id, const char *status, qint64 since, const char *title = "bin/test --all") {
        QVariantMap p{{"id", id}, {"kind", "execute"}, {"title", title}, {"status", status}};
        if (since)
            p.insert("since", since);
        b.handleEvent({{"type", "tool_progress"}, {"thread_id", tid}, {"payload", p}});
    };
    progress("c1", "t1", "pending", now - 5000);
    QVERIFY(b.command().isEmpty());
    progress("c1", "t1", "in_progress", 0); // (an older server: no since)
    QVERIFY(b.command().isEmpty());
    progress("c1", "t1", "in_progress", now - 130000);
    QCOMPARE(b.command().value("id").toString(), QString("t1"));
    QCOMPARE(b.commandLine(double(now)), QString("Running bin/test --all · 2m 10s"));
    QCOMPARE(b.commandTime(double(now + 1000)), QString("2m 11s"));
    progress("c2", "t9", "in_progress", now - 1000); // another chat's
    QCOMPARE(b.command().value("id").toString(), QString("t1"));
    b.handleEvent({{"type", "tool_call"}, {"thread_id", "c1"}, {"payload", QVariantMap{{"id", "t0"}, {"kind", "read"}, {"status", "completed"}}}});
    QCOMPARE(b.command().value("id").toString(), QString("t1")); // (another call's)
    b.handleEvent({{"type", "tool_call"}, {"thread_id", "c1"}, {"payload", QVariantMap{{"id", "t1"}, {"kind", "execute"}, {"status", "completed"}}}});
    QVERIFY(b.command().isEmpty());
    QCOMPARE(b.commandLine(double(now)), QString());
    // the server's clock: 60 s ahead of this one, as its live stored events' times show; a
    // replayed event (before the stream's ready) is old and says nothing of it
    b.handleEvent({{"id", 39}, {"type", "todo_update"}, {"thread_id", "c2"}, {"ts", QDateTime::currentMSecsSinceEpoch() - 3600000}, {"payload", QVariantMap{}}});
    QVERIFY(!b.m_clockKnown);
    b.m_streamLive = true;
    b.handleEvent({{"id", 40}, {"type", "todo_update"}, {"thread_id", "c2"}, {"ts", QDateTime::currentMSecsSinceEpoch() + 60000}, {"payload", QVariantMap{}}});
    b.handleEvent({{"id", 41}, {"type", "todo_update"}, {"thread_id", "c2"}, {"ts", QDateTime::currentMSecsSinceEpoch() - 5000}, {"payload", QVariantMap{}}}); // (a late one: the largest stays)
    QVERIFY(b.m_clockKnown && qAbs(b.m_clockOffset - 60000) < 2000);
    const qint64 began = QDateTime::currentMSecsSinceEpoch() + 60000 - 10000;
    progress("c1", "t2", "in_progress", began);
    QCOMPARE(b.command().value("since").toLongLong(), began); // (the server's own: the offset is applied when it's shown)
    QVERIFY2(QStringList({"9s", "10s", "11s", "12s"}).contains(b.commandTime(double(QDateTime::currentMSecsSinceEpoch()))),
             qPrintable(b.commandTime(double(QDateTime::currentMSecsSinceEpoch()))));
    // the next progress of the same command keeps its start (and takes a newer title); a
    // pending one for the same call (asked again for a permission, say) doesn't end it
    progress("c1", "t2", "in_progress", began + 7000, "go test ./...");
    QCOMPARE(b.command().value("since").toLongLong(), began);
    QCOMPARE(b.command().value("subject").toString(), QString("go test ./..."));
    progress("c1", "t2", "pending", 0, "go test ./...");
    QCOMPARE(b.command().value("id").toString(), QString("t2"));
    // several at once: the one running longest shows (as the chat's record says it), and the
    // end of one leaves the other
    progress("c1", "t3", "in_progress", began + 4000, "sleep 5");
    QCOMPARE(b.command().value("id").toString(), QString("t2"));
    b.handleEvent({{"type", "tool_call"}, {"thread_id", "c1"}, {"payload", QVariantMap{{"id", "t3"}, {"kind", "execute"}, {"status", "completed"}}}});
    QCOMPARE(b.command().value("id").toString(), QString("t2"));
    progress("c1", "t4", "in_progress", began + 6000, "sleep 9");
    b.handleEvent({{"type", "tool_call"}, {"thread_id", "c1"}, {"payload", QVariantMap{{"id", "t2"}, {"kind", "execute"}, {"status", "completed"}}}});
    QCOMPARE(b.command().value("id").toString(), QString("t4")); // (the older one ended: the other still runs)
    QCOMPARE(b.command().value("subject").toString(), QString("sleep 9"));
    b.handleEvent({{"type", "status"}, {"thread_id", "c1"}, {"ts", 5}, {"payload", QVariantMap{{"status", "stopped"}}}});
    QVERIFY(b.command().isEmpty());
    QVERIFY(b.m_commands.isEmpty());
    // the chat's record, read when it opened or the stream came back: taken, unless that call
    // ended or the turn ended or began while it was on its way
    QVariantMap running = b.m_threads.value("c1").toMap();
    running.insert("status", "running");
    b.m_threads.insert("c1", running);
    const QVariantMap record{{"thread", QVariantMap{{"id", "c1"}, {"status", "running"}}},
                             {"command", QVariantMap{{"id", "t7"}, {"title", "make"}, {"since", began}}}};
    int asked = b.m_commandGen;
    b.handleEvent({{"type", "tool_call"}, {"thread_id", "c1"}, {"payload", QVariantMap{{"id", "t7"}, {"kind", "execute"}, {"status", "completed"}}}});
    b.seedCommand(record, asked);
    QVERIFY(b.command().isEmpty()); // (it ended meanwhile)
    b.handleEvent({{"id", 50}, {"type", "run_started"}, {"thread_id", "c1"}, {"ts", 1}, {"payload", QVariantMap{}}});
    b.seedCommand(record, asked);
    QVERIFY(b.command().isEmpty()); // (another turn)
    asked = b.m_commandGen;
    b.seedCommand(record, asked);
    QCOMPARE(b.command().value("id").toString(), QString("t7"));
    // (now + offset - since = 61s exactly: the offset comes from the Date header's second,
    // so it is 60000 ± a second — hard-coding it made this flake)
    QCOMPARE(b.commandLine(double(began - b.m_clockOffset + 61000)), QString("Running make · 1m 1s"));
    progress("c1", "t7", "in_progress", began + 9000);
    QCOMPARE(b.command().value("since").toLongLong(), began); // (known already: as it was)
    running.insert("status", "idle");
    b.m_threads.insert("c1", running);
    b.clearCommands();
    b.seedCommand(record, b.m_commandGen);
    QVERIFY(b.command().isEmpty()); // (the chat doesn't work)
    // an answer's Date says the server's clock too (to the second), and never moves it back
    QCOMPARE(Backend::httpDate("Fri, 11 Dec 2026 06:07:08 GMT"), QDateTime(QDate(2026, 12, 11), QTime(6, 7, 8), QTimeZone::UTC).toMSecsSinceEpoch());
    QCOMPARE(Backend::httpDate("Fri, 11 Dec 2026 06:07:08 +0200"), qint64(0));
    QCOMPARE(Backend::httpDate(""), qint64(0));
    Backend dated("http://127.0.0.1:1");
    dated.serverClock(QDateTime::currentMSecsSinceEpoch() + 30000);
    QVERIFY(dated.m_clockKnown && qAbs(dated.m_clockOffset - 30000) < 1000);
    dated.serverClock(QDateTime::currentMSecsSinceEpoch() - 30000);
    QVERIFY(qAbs(dated.m_clockOffset - 30000) < 1000);
    // a since ahead of this clock (the offset still unknown: a server whose clock runs ahead) is now
    Backend fresh("http://127.0.0.1:1");
    fresh.m_threads.insert("c1", QVariantMap{{"id", "c1"}, {"status", "running"}});
    fresh.m_threadId = "c1";
    fresh.handleEvent({{"type", "tool_progress"}, {"thread_id", "c1"},
                       {"payload", QVariantMap{{"id", "t3"}, {"kind", "execute"}, {"title", "make"}, {"status", "in_progress"}, {"since", now + 3600000}}}});
    QCOMPARE(fresh.commandTime(double(QDateTime::currentMSecsSinceEpoch())), QString("0s"));
    QCOMPARE(fresh.commandTime(double(now + 3600000 + 45000)), QString("45s"));
    fresh.handleEvent({{"id", 7}, {"type", "run_finished"}, {"thread_id", "c1"}, {"ts", 1}, {"payload", QVariantMap{{"stop_reason", "end_turn"}}}});
    QVERIFY(fresh.command().isEmpty());
    // a progress that ends it (completed, failed) clears it too
    fresh.handleEvent({{"type", "tool_progress"}, {"thread_id", "c1"},
                       {"payload", QVariantMap{{"id", "t4"}, {"kind", "execute"}, {"title", "make"}, {"status", "in_progress"}, {"since", now}}}});
    QVERIFY(!fresh.command().isEmpty());
    fresh.handleEvent({{"type", "tool_progress"}, {"thread_id", "c1"},
                       {"payload", QVariantMap{{"id", "t4"}, {"kind", "execute"}, {"title", "make"}, {"status", "failed"}}}});
    QVERIFY(fresh.command().isEmpty());
}

// Opening a chat mid-command: its record's command seeds the line (CHAT-019), and the footer
// says it while the transcript has no open step for it; the live step shows the time beside it.
void SwitchboardTests::runningCommandOnOpen() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    MockGitHost host;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/threads/main") {
            out = QJsonDocument(QJsonObject{{"thread", QJsonObject{{"id", "main"}, {"status", "running"}}}, {"todos", QJsonArray{}},
                                            {"command", QJsonObject{{"id", "c9"}, {"title", "sleep 600"}, {"since", now - 75000}}}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path.startsWith("/threads/main/")) {
            out = "[]";
            return true;
        }
        return false;
    };
    Theme theme;
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Backend backend(host.url());
    backend.m_threads.insert("main", QVariantMap{{"id", "main"}, {"project_id", "pj"}, {"parent_id", ""}, {"kind", "chat"}, {"role", ""},
                                                 {"title", "Demo"}, {"status", "running"}, {"created", 1}, {"branch", ""}});
    backend.m_projects = {QVariantMap{{"id", "pj"}, {"name", "Demo"}}};
    backend.m_projectId = "pj";
    QQuickView view;
    backend.setEngine(view.engine());
    QStringList warnings;
    QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) { for (const auto &w : ws) warnings << w.toString(); });
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &md);
    view.rootContext()->setContextProperty("preview", &preview);
    view.rootContext()->setContextProperty("clipboard", &clipboard);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/ChatPane.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(900, 640);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    backend.selectThread("main");
    QTRY_COMPARE(backend.command().value("id").toString(), QString("c9"));
    auto texts = [&] { return shownTexts(view).join("\n"); };
    // (75 s when the test began: a slow machine may be some seconds on)
    static const QRegularExpression line(QStringLiteral("Running sleep 600 · 1m (1[5-9]|[2-5]\\d)s"));
    QTRY_VERIFY2(texts().contains(line), qPrintable(texts()));
    const QString before = texts();
    QTRY_VERIFY(texts() != before); // (ticking)
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty())
        view.grabWindow().save(dir + "/running-command-footer.png");
    // live: the step's own row says it, with the time beside the command
    backend.handleEvent({{"type", "tool_progress"}, {"thread_id", "main"},
                         {"payload", QVariantMap{{"id", "c9"}, {"kind", "execute"}, {"title", "sleep 600"}, {"status", "in_progress"}, {"since", now - 75000}}}});
    QTRY_VERIFY(backend.chat()->tailWorking());
    QQuickItem *time = nullptr;
    QTRY_VERIFY((time = [&]() -> QQuickItem * { for (QQuickItem *i : itemsNamed(view.contentItem(), "commandTime")) if (i->isVisible()) return i; return nullptr; }()));
    QVERIFY2(time->property("text").toString().startsWith(QString::fromUtf8("·  1m ")), qPrintable(time->property("text").toString()));
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
        QTest::qWait(800);
        view.grabWindow().save(dir + "/running-command-row.png");
    }
    // the stream came back: its progress isn't replayed, the record says it again
    backend.clearCommands();
    QVERIFY(backend.command().isEmpty());
    backend.refreshCommand();
    QTRY_COMPARE(backend.command().value("id").toString(), QString("c9"));
    backend.handleEvent({{"id", 5}, {"type", "tool_call"}, {"thread_id", "main"}, {"ts", now},
                         {"payload", QVariantMap{{"id", "c9"}, {"kind", "execute"}, {"title", "sleep 600"}, {"status", "completed"}}}});
    QTRY_VERIFY(!texts().contains("sleep 600 · "));
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
}

// Send now while the agent runs a shell command (CHAT-014): asked with defer, the server lets the
// command go on ({"deferred": true}, nothing to read again) and the interrupt_deferred line says the
// message waits for it; Interrupt anyway (no defer) shows while its messages wait and the chat
// works, and ends the step.
void SwitchboardTests::sendNowWaitsForCommand() {
    ChatModel m;
    m.apply(ev(5, "user_message", {{"text", "are you stuck?"}, {"queued", true}}));
    m.apply(ev(6, "interrupt_deferred", {{"events", QVariantList{5}}, {"command", QVariantMap{{"id", "c1"}, {"title", "bin/test\n  --all"}, {"since", 1}}}}));
    const auto row = [&] { return m.items().last(); };
    QCOMPARE(row().kind, QString("system"));
    QCOMPARE(row().meta.value("icon").toString(), QString("deferred"));
    QCOMPARE(row().title, QString("Your message reaches the agent when its command ends: bin/test --all"));
    QVERIFY(row().meta.value("waiting").toBool());
    m.apply(ev(0, "interjected", {{"mail_ids", QVariantList{1}}, {"kinds", QVariantList{"user"}}, {"events", QVariantList{5}}}));
    QVERIFY(!row().meta.value("waiting").toBool()); // the agent took it with the command's result
    m.setQueued({5});
    QVERIFY(row().meta.value("waiting").toBool());
    m.apply(ev(7, "run_started", {{"mail_ids", QVariantList{2}}, {"queued", QVariantList{}}}));
    QVERIFY(!row().meta.value("waiting").toBool());
    // history: the record's list says whether it still waits
    ChatModel h;
    h.setQueued({5});
    h.load({ev(5, "user_message", {{"text", "are you stuck?"}, {"queued", true}}),
            ev(6, "interrupt_deferred", {{"events", QVariantList{5}}, {"command", QVariantMap{{"title", "make"}}}})});
    QVERIFY(h.items().last().meta.value("waiting").toBool());
    h.setQueued({});
    QVERIFY(!h.items().last().meta.value("waiting").toBool());
    // Ctrl+Enter's message asks for the same wait
    const QVariantMap body = Backend::messageBody("x", false, false, {}, {}, true);
    QVERIFY(body.value("now").toBool() && body.value("defer").toBool());
    QVERIFY(!Backend::messageBody("x", false, false, {}, {}).contains("defer"));

    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    MockGitHost host;
    host.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "POST" && r.path == "/threads/main/interrupt") {
            out = r.body.value("defer").toBool() ? R"({"interrupted":false,"deferred":true,"command":{"id":"c1","title":"bin/test","since":1}})"
                                                 : R"({"interrupted":true})";
            return true;
        }
        return false;
    };
    Theme theme;
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Backend backend(host.url());
    backend.m_threads.insert("main", QVariantMap{{"id", "main"}, {"project_id", "pj"}, {"parent_id", ""}, {"kind", "chat"}, {"role", ""},
                                                 {"title", "Demo"}, {"status", "running"}, {"created", 1}, {"branch", ""}});
    backend.m_projects = {QVariantMap{{"id", "pj"}, {"name", "Demo"}}};
    backend.m_projectId = "pj";
    backend.m_threadId = "main";
    backend.m_chat.apply(ev(1, "user_message", {{"text", "Run the tests"}}));
    backend.m_chat.apply(ev(2, "tool_progress", {{"id", "c1"}, {"kind", "execute"}, {"title", "bin/test"}, {"status", "in_progress"}}));
    backend.m_chat.apply(ev(3, "user_message", {{"text", "are you stuck?"}, {"queued", true}}));
    QQuickView view;
    backend.setEngine(view.engine());
    QStringList warnings;
    QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) { for (const auto &w : ws) warnings << w.toString(); });
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &md);
    view.rootContext()->setContextProperty("preview", &preview);
    view.rootContext()->setContextProperty("clipboard", &clipboard);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/ChatPane.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(900, 640);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    emit backend.threadSelected();
    emit backend.threadChanged();
    auto shown = [&](const char *name) {
        QList<QQuickItem *> out;
        for (QQuickItem *i : itemsNamed(view.contentItem(), name))
            if (i->isVisible())
                out << i;
        return out;
    };
    QTRY_COMPARE(shown("sendNowButton").size(), 1);
    QQuickItem *btn = shown("sendNowButton").first();
    QTest::mouseClick(&view, Qt::LeftButton, {}, btn->mapToScene({btn->width() / 2, btn->height() / 2}).toPoint());
    QTRY_COMPARE(host.count("POST", "/threads/main/interrupt"), 1);
    auto lastInterrupt = [&] {
        for (qsizetype i = host.log.size() - 1; i >= 0; --i)
            if (host.log.at(i).path == "/threads/main/interrupt")
                return host.log.at(i).body;
        return QJsonObject{};
    };
    QVERIFY(lastInterrupt().value("defer").toBool());
    QTest::qWait(200);
    QCOMPARE(host.count("GET", "/threads/main"), 0); // (deferred: nothing to read again)
    backend.m_chat.apply(ev(4, "interrupt_deferred", {{"events", QVariantList{3}}, {"command", QVariantMap{{"id", "c1"}, {"title", "bin/test"}, {"since", 1}}}}));
    QTRY_VERIFY(shownTexts(view).contains("Your message reaches the agent when its command ends: bin/test"));
    QTRY_COMPARE(shown("interruptAnyway").size(), 1);
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
        QTest::qWait(400);
        view.grabWindow().save(dir + "/send-now-deferred.png");
    }
    QQuickItem *anyway = shown("interruptAnyway").first();
    QTest::mouseClick(&view, Qt::LeftButton, {}, anyway->mapToScene({anyway->width() / 2, anyway->height() / 2}).toPoint());
    QTRY_COMPARE(host.count("POST", "/threads/main/interrupt"), 2);
    QVERIFY(!lastInterrupt().contains("defer"));
    // the next turn took the message: no link any more (nor once the chat stops working)
    backend.m_chat.apply(ev(5, "run_started", {{"mail_ids", QVariantList{1}}, {"queued", QVariantList{}}}));
    QTRY_COMPARE(shown("interruptAnyway").size(), 0);
    backend.m_chat.setQueued({3});
    QTRY_COMPARE(shown("interruptAnyway").size(), 1);
    QVariantMap t = backend.m_threads.value("main").toMap();
    t.insert("status", "idle");
    backend.m_threads.insert("main", t);
    emit backend.threadChanged();
    QTRY_COMPARE(shown("interruptAnyway").size(), 0);
    // a chat waiting for its model: the header says so, muted; the line is a system line
    t.insert("status", "error");
    t.insert("model_wait", QVariantMap{{"since", 1}, {"error", "the endpoint answered 503"}});
    backend.m_threads.insert("main", t);
    backend.m_chat.apply(ev(6, "error", {{"message", "The model couldn't be reached (the endpoint answered 503 Service Unavailable). This chat waits for it and carries on by itself when it answers again."},
                                         {"kind", "model_unreachable"}}));
    emit backend.threadChanged();
    QTRY_VERIFY(shownTexts(view).contains("Waiting")); // (the compact pill says the state; the tooltip and the reader have it whole)
    auto *pill = qobject_cast<QQuickItem *>(view.rootObject()->findChild<QObject *>("statusPill"));
    QVERIFY(pill);
    QCOMPARE(pill->property("label").toString(), QString("Waiting for the model"));
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
        QTest::qWait(400);
        view.grabWindow().save(dir + "/waiting-for-the-model.png");
    }
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
}

// An answer marks its question's card, which keeps the options and the choice.
void SwitchboardTests::answerShowsOnItsQuestion() {
    ChatModel m;
    const QVariantMap ask{{"kind", "choice"}, {"options", QVariantList{QVariantMap{{"label", "SQLite"}}, QVariantMap{{"label", "PostgreSQL"}}}}};
    m.apply(ev(1, "question", {{"id", "ib_9"}, {"text", "Which database?"}, {"ask", ask}}));
    QCOMPARE(m.items()[0].status, QString("pending"));
    m.apply(ev(2, "answer", {{"id", "ib_9"}, {"text", "SQLite"}}));
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.items()[0].status, QString("answered"));
    QCOMPARE(m.items()[0].meta.value("answer").toString(), QString("SQLite"));
    QCOMPARE(m.items()[0].meta.value("ask").toMap().value("kind").toString(), QString("choice"));
}

// Closed without an answer, a card has nothing to pick, and says who closed it and why.
void SwitchboardTests::closedQuestionLooksClosed() {
    AppHarness h("http://127.0.0.1:1", "dark", 820, 720);
    h.backend.m_projectId = "pj";
    h.backend.m_inboxKnown = true;
    const QVariantMap ask{{"kind", "choice"}, {"options", QVariantList{
        QVariantMap{{"label", "New and existing machines"}, {"description", "Existing ones when you choose Set up again"}, {"recommended", true}},
        QVariantMap{{"label", "Only warn"}, {"description", "Setup never changes DNS"}}}}};
    h.backend.m_inbox = {QVariantMap{{"id", "ib_1"}, {"kind", "question"}, {"project_id", "pj"}, {"body", "?"}}};
    h.backend.m_chat.apply(ev(1, "question", {{"id", "ib_1"}, {"text", "Should setup apply this DNS fix itself?"}, {"ask", ask}}));
    h.backend.m_chat.apply(ev(2, "question", {{"id", "ib_old"}, {"text", "A chat from before the server said why?"}, {"ask", ask}}));
    QVERIFY2(h.load("Rectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.margins: 20; spacing: 12; model: backend.chat; delegate: MessageDelegate { columnWidth: 780 } } }"),
             qPrintable(h.warnings.join("\n")));
    auto shown = [&](const char *name) {
        QStringList out;
        for (QQuickItem *i : itemsNamed(h.view.contentItem(), name))
            if (i->isVisible())
                out << i->property("text").toString();
        return out;
    };
    QTRY_COMPARE(shown("askOptionLabel").size(), 2); // (the first card's)
    QCOMPARE(shown("askClosed"), QStringList{"No longer waiting for an answer"});
    QCOMPARE(shown("askClosedOption").size(), 2);
    h.shot("question-live-and-closed");

    h.backend.m_chat.apply(ev(3, "question_closed", {{"id", "ib_1"}, {"by", "agent"}, {"reason", "answered in chat"}}));
    QTRY_VERIFY(shown("askOptionLabel").isEmpty());
    QCOMPARE(shown("askClosed").first(), QString("Withdrawn by the agent: answered in chat"));
    QCOMPARE(h.backend.m_chat.rowCount(), 2);
    h.shot("question-closed-reason");
    h.backend.m_chat.apply(ev(4, "answer", {{"id", "ib_old"}, {"text", "Only warn"}}));
    h.backend.m_chat.apply(ev(5, "question_closed", {{"id", "ib_old"}, {"by", "done"}}));
    QCOMPARE(h.backend.m_chat.items()[1].status, QString("answered")); // (an answer stands)
    QVERIFY2(h.warnings.filter("AskCard").isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A question that isn't on the server's list may only not be there yet: no list read so far,
// just asked, or just answered here. A list asked for after that settles it.
void SwitchboardTests::openQuestionNeverLooksClosed() {
    MockGitHost host;
    host.custom = [](const MockGitHost::Req &r, int &, QByteArray &body) { body = r.path == "/inbox" ? "[]" : "{}"; return true; };
    Backend b(host.url());
    QVERIFY(!b.inboxGone("ib_1"));
    b.loadInbox();
    QTRY_VERIFY(b.inboxGone("ib_1"));
    b.handleEvent(ev(1, "question", {{"id", "ib_1"}, {"text", "Which?"}}));
    QVERIFY(!b.inboxGone("ib_1"));
    QTRY_VERIFY(b.inboxGone("ib_1"));
    QList<bool> goneAsItSettled;
    connect(&b, &Backend::answeringChanged, &b, [&] {
        if (!b.m_answering.contains("ib_1"))
            goneAsItSettled << b.inboxGone("ib_1");
    });
    b.answer("ib_1", "SQLite");
    QTRY_COMPARE(goneAsItSettled, QList<bool>{false}); // (its answer event is still to come)
    QTRY_VERIFY(b.inboxGone("ib_1"));
    b.resync(); // (the stream was away: the list from before may miss a question)
    QVERIFY(!b.inboxGone("ib_2"));
    QTRY_VERIFY(b.inboxGone("ib_2"));
    QList<bool> goneAsItLoaded;
    connect(&b, &Backend::inboxChanged, &b, [&] { goneAsItLoaded << b.inboxGone("ib_3"); });
    b.loadInbox(); // (under way as the stream comes back: its list is from before)
    b.resync();
    QTRY_COMPARE(goneAsItLoaded, (QList<bool>{false, true}));
}

// What a step stands still for isn't replayed: the open chat's list is read again as the stream
// comes back, unless a newer one arrived meanwhile.
void SwitchboardTests::planStatesReadAgainAfterAReconnect() {
    MockGitHost host;
    host.custom = [](const MockGitHost::Req &r, int &, QByteArray &body) {
        body = r.path == "/threads/t1" ? R"({"thread":{"id":"t1"},"todos":[{"content":"Fix login","status":"in_progress","check":{"state":"paused","why":"Its agent was stopped"}}]})" : "{}";
        return true;
    };
    Backend b(host.url());
    b.m_threadId = "t1";
    const auto state = [&] { return b.m_todos.value(0).toMap().value("check").toMap().value("state").toString(); };
    const QVariantMap written{{"id", 1}, {"type", "todo_update"}, {"thread_id", "t1"},
                              {"payload", QVariantMap{{"items", QVariantList{QVariantMap{{"content", "Fix login"}, {"status", "in_progress"}}}}}}};
    b.handleEvent(written); // (as replayed)
    QCOMPARE(state(), QString());
    b.resync();
    QTRY_COMPARE(state(), QString("paused"));

    host.held = [](const MockGitHost::Req &r) { return r.path == "/threads/t1"; };
    b.refreshTodos();
    QTRY_COMPARE(host.holding("GET", "/threads/t1"), 1);
    QVariantMap newer = written;
    newer["id"] = 2;
    b.handleEvent(newer); // (at work again: the answer under way is older)
    QCOMPARE(state(), QString());
    host.release("GET", "/threads/t1");
    bool after = false;
    b.call("GET", "/after", {}, [&](const QString &, const QVariant &) { after = true; });
    QTRY_VERIFY(after);
    QCOMPARE(state(), QString());
}

// An agent's bootstrap script: the diff (or the whole script), the build secrets it can
// read, Save and rebuild only once all of it was read, and how it ended.
void SwitchboardTests::bootstrapApprovalCardStates() {
    QmlHarness h(720, 520);
    QVERIFY(h.load("import QtQuick\nRectangle { color: Ui.bg; BootstrapApproval { objectName: \"card\"; x: 20; y: 20; width: parent.width - 40 } }"));
    QObject *card = h.find("card");
    QVERIFY(card);
    card->setProperty("meta", QVariantMap{{"id", "ib_1"}, {"action", "bootstrap_save"}, {"op", "edit"}, {"reason", "Add ripgrep for the search tests"},
                                          {"script", "apt-get update\napt-get install -y jq ripgrep\nrg --version\n"},
                                          {"diff", "@@ -1,2 +1,3 @@\n apt-get update\n-apt-get install -y jq\n+apt-get install -y jq ripgrep\n+rg --version\n"},
                                          {"notes", "Add JAVA_HOME=/opt/jdk to the environment variables"},
                                          {"build_secrets", QVariantList{"NPM_TOKEN"}}});
    card->setProperty("pending", true);
    QTest::qWait(50);
    QString t = h.texts();
    for (const char *want : {"The agent wants to change the bootstrap script", "Add ripgrep for the search tests", "+ apt-get install -y jq ripgrep", "- apt-get install -y jq",
                             "@@ -1,2 +1,3 @@", "can read the build secrets NPM_TOKEN", "Notes: Add JAVA_HOME", "Save and rebuild", "Decline", "Changes", "Whole script"})
        QVERIFY2(t.contains(want), want);
    QVERIFY(card->property("read").toBool()); // short: nothing folded
    h.shot("bootstrap-approval");
    card->setProperty("whole", true);
    QTest::qWait(20);
    t = h.texts();
    QVERIFY(t.contains("rg --version") && !t.contains("@@"));
    card->setProperty("whole", false);
    // a long script folds, and can't be saved until read
    QString longDiff = "@@ -0,0 +1,80 @@\n";
    for (int i = 0; i < 80; ++i)
        longDiff += QString("+echo %1\n").arg(i);
    QVariantMap m = card->property("meta").toMap();
    m.insert("diff", longDiff);
    card->setProperty("meta", m);
    QTest::qWait(20);
    QVERIFY(!card->property("read").toBool());
    QVERIFY(h.texts().contains("Read it all first"));
    card->setProperty("expanded", true);
    QTest::qWait(20);
    QVERIFY(card->property("read").toBool());
    card->setProperty("pending", false);
    for (const auto &[status, outcome, words] : std::initializer_list<std::tuple<const char *, const char *, const char *>>{
             {"approved", "building", "building the image"}, {"approved", "saved", "Saved · the image is built"},
             {"approved", "saved_unbuilt", "Saved · not built yet: no machine is online"},
             {"approved", "build_failed", "the image didn't build"}, {"declined", "declined", "Declined"},
             {"approved", "stale", "Not saved: the script changed after the agent proposed this"}, {"declined", "replaced", "Replaced by a newer proposal"}}) {
        QVariantMap mm = card->property("meta").toMap();
        mm.insert("outcome", outcome);
        card->setProperty("meta", mm);
        card->setProperty("status", status);
        QTest::qWait(20);
        t = h.texts();
        QVERIFY2(t.contains(words), words);
        QVERIFY(!t.contains("Save and rebuild"));
    }
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A memory tidy is one line in the main chat (its counts, its chat, Revert); reverting
// marks that line, and a tidy whose report gave no counts says how many changes.
void SwitchboardTests::memoryTidiedLine() {
    ChatModel m;
    // the counts are the server's, from the memory's history; the diff is the expandable part
    m.apply(ev(1, "memory_tidied", {{"child", "th_m"}, {"removed", 3}, {"added", 1}, {"notes_added", 1}, {"notes_removed", 0},
                                    {"notes_changed", 0}, {"rules_changed", false}, {"questions", 1}, {"changes", 5},
                                    {"commits", QVariantList{"c5", "c4"}}, {"after", "c5"}, {"diff", "-- a\n+- b"}, {"summary", "Merged…"}}));
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.items()[0].kind, QString("memoryTidy"));
    QCOMPARE(m.items()[0].title, QString("Memory tidied: 3 lines removed, 1 added, 1 note added, 1 question for you"));
    QCOMPARE(m.items()[0].detail, QString("-- a\n+- b"));
    QCOMPARE(m.items()[0].status, QString("done"));
    QCOMPARE(m.items()[0].meta.value("child").toString(), QString("th_m"));
    m.apply(ev(2, "memory_reverted", {{"commits", QVariantList{"c5", "c4"}}, {"commit", "c6"}}));
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.items()[0].status, QString("reverted"));
    m.apply(ev(3, "memory_tidied", {{"child", "th_n"}, {"removed", 0}, {"added", 0}, {"rules_changed", true}, {"questions", 0},
                                    {"changes", 2}, {"commits", QVariantList{"c8", "c7"}}, {"after", "c8"}}));
    QCOMPARE(m.items()[1].title, QString("Memory tidied: 2 changes, rules changed"));
    m.apply(ev(4, "memory_tidied", {{"child", "th_o"}, {"removed", 0}, {"added", 0}, {"questions", 0},
                                    {"changes", 0}, {"commits", QVariantList{}}, {"after", "c8"}}));
    QCOMPARE(m.items()[2].title, QString("Memory tidied: nothing needed changing"));
    QCOMPARE(m.items()[2].status, QString("empty"));
}

// The first place on an artifact link in a question's text, in its coordinates ({-1, -1}: none).
QPointF SwitchboardTests::onQuestionLink(QQuickItem *t) {
    for (qreal y = 4; y < t->height(); y += 4)
        for (qreal x = 2; x < t->width(); x += 3) {
            QString link;
            QMetaObject::invokeMethod(t, "linkAt", Q_RETURN_ARG(QString, link), Q_ARG(qreal, x), Q_ARG(qreal, y));
            if (!link.isEmpty())
                return {x + 3, y};
        }
    return {-1, -1};
}

// An artifact link in a question: the artifact's title, the pointing hand on it alone, and a
// click opens it. The title comes and goes with the project's list.
void SwitchboardTests::questionLinksItsArtifact() {
    AppHarness h("http://127.0.0.1:1", "dark", 820, 420);
    h.backend.m_projectId = "pj";
    const QVariantMap ask{{"kind", "multi"}, {"options", QVariantList{
        QVariantMap{{"label", "Dedicated Mistral provider"}, {"description", "An Add provider dialog on desktop, a bottom sheet on Android."}},
        QVariantMap{{"label", "Skip Mistral embeddings"}, {"description", "Memory search stays on the current providers."}}}}};
    h.backend.m_inbox = {QVariantMap{{"id", "ib_1"}, {"kind", "question"}, {"project_id", "pj"}, {"body", "?"}}};
    h.backend.m_chat.apply(ev(1, "question", {{"id", "ib_1"}, {"text", "I've prepared [the plan](artifact:ar_ffc7b4a9ae).\nWhich parts do you approve?"}, {"ask", ask}}));
    QVERIFY2(h.load("Rectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.margins: 20; model: backend.chat; delegate: MessageDelegate { columnWidth: 780 } } }"),
             qPrintable(h.warnings.join("\n")));
    QTRY_VERIFY(!itemsNamed(h.view.contentItem(), "askQuestion").isEmpty());
    QQuickItem *t = itemsNamed(h.view.contentItem(), "askQuestion").first();
    QVERIFY2(t->property("text").toString().contains(">the plan</a>"), qPrintable(t->property("text").toString())); // (not listed yet)
    h.backend.m_artifacts = {QVariantMap{{"id", "ar_ffc7b4a9ae"}, {"project_id", "pj"}, {"title", "Mistral provider plan"}, {"kind", "plan"}, {"version", 1}}};
    emit h.backend.artifactsChanged();
    QTRY_VERIFY2(t->property("text").toString().contains(">Mistral provider plan</a>"), qPrintable(t->property("text").toString()));
    QCOMPARE(t->property("lineCount").toInt(), 2); // (its line break stays)
    QVERIFY(settledOn(h.view, t));
    const QPointF on = onQuestionLink(t);
    QVERIFY(on.x() >= 0);
    auto cursorAt = [&](QPointF p) {
        const QPoint at = t->mapToScene(p).toPoint();
        QTest::mouseMove(&h.view, at + QPoint(1, 0));
        QTest::mouseMove(&h.view, at);
        QTest::qWait(20);
        return h.view.cursor().shape();
    };
    QVERIFY(cursorAt({6, on.y()}) != Qt::PointingHandCursor);
    QCOMPARE(cursorAt(on), Qt::PointingHandCursor);
    h.shot("question-artifact-link");
    QSignalSpy opening(&h.backend, &Backend::artifactOpening);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, t->mapToScene(on).toPoint());
    QCOMPARE(opening.size(), 1);
    QCOMPARE(opening.first().first().toString(), QString("ar_ffc7b4a9ae"));
    QVERIFY2(h.warnings.filter("AskCard").isEmpty(), qPrintable(h.warnings.join("\n")));
}

// In Needs you a link opens over the sheet, which stays to answer; another project's question
// opens its chat first, as only the open project's artifacts open.
void SwitchboardTests::needsYouLinksOpenInTheirProject() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_threads.insert("x1", QVariantMap{{"id", "x1"}, {"project_id", "pj_two"}, {"parent_id", ""}, {"kind", "orchestrator"}, {"title", "Website"}, {"status", "idle"}, {"created", 1}});
    b.m_threads.insert("x2", QVariantMap{{"id", "x2"}, {"project_id", "pj_two"}, {"parent_id", "x1"}, {"kind", "sub"}, {"title", "Redesign the pricing page"}, {"status", "idle"}, {"created", 1}});
    const QJsonObject mine{{"id", "ar_0000000001"}, {"project_id", mw.pid}, {"title", "Login form plan"}, {"kind", "markdown"}, {"version", 1}, {"content", "# Login form\n\nKeep the session."}};
    const QJsonObject theirs{{"id", "ar_0000000002"}, {"project_id", "pj_two"}, {"title", "Pricing page plan"}, {"kind", "markdown"}, {"version", 1}, {"content", "# Pricing page\n\nThree tiers."}};
    const QJsonArray inboxItems{
        QJsonObject{{"id", "ib_a"}, {"kind", "question"}, {"project_id", mw.pid}, {"thread_id", "h1"}, {"body", "Is [this](artifact:ar_0000000001) ready to build?"}, {"ask", QJsonObject{{"kind", "confirm"}}}},
        QJsonObject{{"id", "ib_b"}, {"kind", "question"}, {"project_id", "pj_two"}, {"thread_id", "x2"}, {"body", "Do you approve [the pricing plan](artifact:ar_0000000002)?"}, {"ask", QJsonObject{{"kind", "confirm"}}}},
        QJsonObject{{"id", "ib_c"}, {"kind", "question"}, {"project_id", "pj_two"}, {"thread_id", "x2"}, {"body", "Should t0000000c01 finish first?"}, {"ask", QJsonObject{{"kind", "confirm"}}}}};
    b.m_threads.insert("t0000000c01", QVariantMap{{"id", "t0000000c01"}, {"project_id", mw.pid}, {"parent_id", "h1"}, {"kind", "sub"}, {"title", "Check the coupons"}, {"status", "idle"}, {"created", 1}});
    mw.md->setChatTitles(b.chatTitles()); // (main.cpp does this on threadsChanged)
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        const QString path = r.path.section('?', 0, 0);
        if (path == "/inbox")
            body = QJsonDocument(inboxItems).toJson();
        else if (path == "/artifacts/ar_0000000001")
            body = QJsonDocument(mine).toJson();
        else if (path == "/artifacts/ar_0000000002")
            body = QJsonDocument(theirs).toJson();
        else if (path == "/projects/" + mw.pid + "/artifacts")
            body = QJsonDocument(QJsonArray{mine}).toJson();
        else if (path == "/projects/pj_two/artifacts")
            body = QJsonDocument(QJsonArray{theirs}).toJson();
        else if (path == "/projects/pj_two/main")
            body = QJsonDocument(QJsonObject::fromVariantMap(b.m_threads.value("x1").toMap())).toJson();
        else
            return false;
        return true;
    };
    b.m_inbox = inboxItems.toVariantList();
    b.m_artifacts = {mine.toVariantMap()};
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    QQuickItem *inbox = w->findChild<QQuickItem *>("needsYou");
    QVERIFY(inbox);
    openNeeds(w);
    QTRY_VERIFY(inbox->isVisible());
    auto question = [&](const QString &words) -> QQuickItem * {
        for (QQuickItem *t : itemsNamed(w->contentItem(), "askQuestion"))
            if (t->isVisible() && t->property("text").toString().contains(words))
                return t;
        return nullptr;
    };
    auto clickLink = [&](QQuickItem *t) {
        QVERIFY(settledOn(*w, t));
        const QPointF on = onQuestionLink(t);
        QVERIFY(on.x() >= 0);
        QTest::mouseMove(w, t->mapToScene(on).toPoint());
        QTest::mouseClick(w, Qt::LeftButton, {}, t->mapToScene(on).toPoint());
    };
    QTRY_VERIFY(question(">Login form plan</a>"));
    QTRY_VERIFY(question(">the pricing plan</a>")); // (another project's: the agent's words)
    mw.shot(w, "needs-you-links");
    clickLink(question(">Login form plan</a>"));
    QTRY_COMPARE(b.m_artifact.value("id").toString(), QString("ar_0000000001"));
    QObject *viewer = w->findChild<QObject *>("artifactViewer");
    QVERIFY(viewer);
    QTRY_VERIFY(viewer->property("opened").toBool());
    QVERIFY(inbox->isVisible());
    mw.shot(w, "needs-you-artifact-over");
    pressEscapeOnPopup(w, viewer);
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QVERIFY(inbox->isVisible());
    QCOMPARE(b.m_projectId, mw.pid);

    QSignalSpy toasts(&b, &Backend::toast);
    clickLink(question(">the pricing plan</a>"));
    QTRY_COMPARE(b.m_artifact.value("id").toString(), QString("ar_0000000002"));
    QTRY_VERIFY(viewer->property("opened").toBool());
    QTRY_VERIFY(!inbox->isVisible());
    QCOMPARE(b.m_projectId, QString("pj_two"));
    QCOMPARE(b.m_threadId, QString("x2"));
    for (const auto &t : toasts)
        QVERIFY2(!t.first().toString().contains("another project"), qPrintable(t.first().toString()));
    mw.shot(w, "needs-you-other-project");
    pressEscapeOnPopup(w, viewer);
    QTRY_VERIFY(!viewer->property("visible").toBool());

    // a chat's id goes to that chat, from the open project's question and from another's
    for (const QString &from : {QString("pj_two"), mw.pid}) {
        QCOMPARE(b.m_projectId, from);
        openNeeds(w);
        QTRY_VERIFY(inbox->isVisible());
        QTRY_VERIFY(question(">Check the coupons</a>"));
        clickLink(question(">Check the coupons</a>"));
        QTRY_VERIFY(!inbox->isVisible());
        QTRY_COMPARE(b.m_threadId, QString("t0000000c01"));
        QCOMPARE(b.m_projectId, mw.pid);
    }
}

// The one-line previews and the notification name the artifact, without the link's markup.
void SwitchboardTests::questionPreviewsNameTheArtifact() {
    AppHarness h("http://127.0.0.1:1", "dark", 600, 200);
    h.backend.m_projectId = "pj";
    h.backend.m_artifacts = {QVariantMap{{"id", "ar_ffc7b4a9ae"}, {"title", "Mistral provider plan"}}};
    h.backend.m_threads.insert("h1", QVariantMap{{"id", "h1"}, {"project_id", "pj"}, {"title", "Plan it"}});
    const QVariantMap item{{"id", "ib_1"}, {"kind", "question"}, {"project_id", "pj"}, {"thread_id", "h1"},
                           {"body", "I've prepared [the plan](artifact:ar_ffc7b4a9ae). Which parts?\nSee [notes](artifact:ar_0000000009)."}};
    h.view.rootContext()->setContextProperty("item", item);
    QVERIFY2(h.load(R"(Rectangle { color: Ui.bg; Text { objectName: "line"; text: Ui.inboxTitle(item) } })"), qPrintable(h.warnings.join("\n")));
    QCOMPARE(h.find("line")->property("text").toString(), QString("I've prepared Mistral provider plan. Which parts?"));
    h.backend.m_artifacts.clear();
    emit h.backend.artifactsChanged();
    QCOMPARE(h.find("line")->property("text").toString(), QString("I've prepared the plan. Which parts?"));
    h.backend.m_artifacts = {QVariantMap{{"id", "ar_ffc7b4a9ae"}, {"title", "Mistral provider plan"}}};
    h.backend.m_inbox = {};
    emit h.backend.inboxChanged(); // (what waits at the start isn't news)
    h.backend.m_inbox = {item};
    emit h.backend.inboxChanged();
    QTRY_COMPARE_WITH_TIMEOUT(h.sink.shown.size(), 1, 10000);
    const QString body = h.sink.shown.first().second.body;
    QVERIFY2(body.contains("I've prepared Mistral provider plan. Which parts?") && body.contains("See notes.") && !body.contains("artifact:"), qPrintable(body));
}

// An option's label breaks only when the card has no room for it: its width has a fraction, and
// the layout's whole pixels must not cut the last letter off to a line of its own.
void SwitchboardTests::askOptionLabelsStayWhole() {
    AppHarness h("http://127.0.0.1:1", "dark", 820, 900);
    QVERIFY2(h.load(R"(Rectangle { color: Ui.bg
            AskCard { objectName: "ask"; x: 16; y: 16; width: parent.width - 32; itemId: "ib_1"
                question: "Is desktop 1.12.0 installed on your computer?"
                ask: ({ kind: "choice", options: [
                    { label: "Installed", description: "I set the released level to 3 in the docs request" },
                    { label: "Not yet", description: "It stays at 2 for now; nothing depends on it today" },
                    { label: "Merge", recommended: true }, { label: "Squash and merge" }, { label: "PostgreSQL" }, { label: "Keep both" },
                    { label: "Release now" }, { label: "Wait for the review" }, { label: "Only the desktop app" }, { label: "Ask me later" },
                    { label: "Every machine, the busiest first, and only when no chat runs on it and its last backup is less than a day old and was checked", recommended: true }] }) } })"),
             qPrintable(h.warnings.join("\n")));
    auto *ask = qobject_cast<QQuickItem *>(h.find("ask"));
    for (int width = 788; width > 770; --width) {
        ask->setWidth(width);
        QVERIFY(settledOn(h.view, ask));
        QStringList broken;
        const auto labels = itemsNamed(ask, "askOptionLabel");
        QCOMPARE(labels.size(), 11);
        for (int i = 0; i < 10; ++i)
            if (labels[i]->property("lineCount").toInt() != 1)
                broken << labels[i]->property("text").toString();
        QVERIFY2(broken.isEmpty(), qPrintable("broken over two lines: " + broken.join(", ")));
        QVERIFY(labels[10]->property("lineCount").toInt() > 1); // (it wraps, its chip beside it)
        QVERIFY(labels[10]->mapToItem(ask, QPointF(labels[10]->width(), 0)).x() < width - 80);
    }
    h.shot("ask-option-labels");
}
