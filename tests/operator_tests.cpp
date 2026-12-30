#include "switchboard_tests.h"

// ---- Operator (switchboard-core: docs/site/reference/operator.md) ----

// Its rows in a transcript: a proposal's card changes in place, the health check and a feed
// post are rows of their own, a turn that ended early says why (a turn's own end, and a
// chat's, say nothing), and a message about a chat names it.
void SwitchboardTests::operatorTranscriptRows() {
    ChatModel m;
    m.apply(ev(1, "user_message", {{"text", "Why is it stuck?"}, {"chat", "t1b35c7a398"}}));
    QVariantMap prop = FakeOperator::proposal("pr_1", "op_a").toVariantMap();
    m.apply(ev(2, "op_proposal", prop));
    prop["state"] = "applied";
    m.apply(ev(3, "op_proposal", prop));
    m.apply(ev(4, "op_health", {{"areas", QVariantList{QVariantMap{{"area", "machines"}, {"level", "warn"}, {"text", "pier is offline"}}}}, {"took_ms", 412}}));
    m.apply(ev(5, "op_feed_post", {{"item_id", "fi_9"}, {"project_id", "pj_window"}, {"kind", "note"}, {"title", "Weekly cost"}}));
    m.apply(ev(6, "run_finished", {{"reason", "done"}}));
    m.apply(ev(7, "run_finished", {}));
    m.apply(ev(8, "run_finished", {{"reason", "cap"}, {"note", "2,000,000 tokens a day"}}));
    m.apply(ev(9, "run_finished", {{"reason", "stopped"}}));
    m.apply(ev(10, "run_finished", {{"reason", "restart"}}));
    m.apply(ev(11, "run_finished", {{"reason", "error"}}));
    m.apply(ev(12, "run_finished", {{"reason", "cap"}, {"note", "This turn reached its limit of 10 minutes."}}));
    m.apply(ev(13, "run_finished", {{"reason", "cap"}}));
    m.apply(ev(14, "run_finished", {{"reason", "stopped"}, {"note", "2 waiting messages were dropped."}}));
    QStringList kinds, lines;
    for (const auto &it : m.items()) {
        kinds << it.kind;
        if (it.kind == "system")
            lines << it.title;
    }
    QCOMPARE(kinds, (QStringList{"user", "op_proposal", "op_health", "op_feed_post", "system", "system", "system", "system", "system", "system", "system"}));
    QCOMPARE(lines, (QStringList{"2,000,000 tokens a day", "Stopped",
                                 "Stopped: the server restarted", "Stopped by an error",
                                 "This turn reached its limit of 10 minutes.", "Stopped at a limit",
                                 "Stopped · 2 waiting messages were dropped."}));
    const auto &items = m.items();
    QCOMPARE(items[0].meta.value("chat").toString(), QString("t1b35c7a398"));
    QCOMPARE(items[1].status, QString("applied")); // (one card, its state changed in place)
    QCOMPARE(items[1].meta.value("note").toString(), prop["note"].toString());
    QCOMPARE(items[2].meta.value("areas").toList().size(), 1);
    QCOMPARE(items[3].key, QString("fi_9"));
    QCOMPARE(items[3].title, QString("Weekly cost"));
    QCOMPARE(items[4].meta.value("icon").toString(), QString("warning"));
    QCOMPARE(items[5].meta.value("icon").toString(), QString("stop"));
    m.apply(ev(15, "op_news", {{"chat", "h1"}, {"title", "Booking flow"}, {"news", "finished"}, {"held", false}}));
    QCOMPARE(m.items().last().kind, QString("op_news"));
    QCOMPARE(m.items().last().title, QString("Booking flow"));
}

// An answer Operator's card gave is said to be: on the question's card, and on its own row.
void SwitchboardTests::answeredViaOperator() {
    ChatModel m;
    m.apply(ev(1, "question", {{"id", "q1"}, {"text", "Which port?"}}));
    m.apply(ev(2, "answer", {{"id", "q1"}, {"text", "8080"}, {"via", "operator"}}));
    QCOMPARE(m.items()[0].meta.value("via").toString(), QString("operator"));
    m.apply(ev(3, "answer", {{"id", "gone"}, {"text", "Yes"}, {"via", "operator"}}));
    QCOMPARE(m.items()[1].title, QString("Answered via Operator: Yes"));
}

// Operator's server stores a step's reasoning at the step's end, after the text that streamed
// meanwhile: live, that record belongs to the row its thinking showed in, never a "Thought"
// row after the answer; and the transcript is the one history gives.
void SwitchboardTests::operatorLateReasoningMakesNoRow() {
    const auto kindsOf = [](const ChatModel &m) {
        QStringList kinds;
        for (const auto &it : m.items())
            kinds << it.kind;
        return kinds;
    };
    const QList<QVariantMap> stored{
        ev(1, "user_message", {{"text", "Is anything stuck?"}}),
        ev(2, "run_started", {}),
        ev(3, "reasoning", {{"message_id", "om_1"}, {"text", "I should look."}}),
        ev(4, "assistant_text", {{"message_id", "om_1"}, {"text", "Let me look at the chats."}}),
        ev(5, "tool_call", {{"id", "c1"}, {"kind", "operator"}, {"title", "List chats"}, {"status", "completed"}, {"input", "{}"}, {"output", "[]"}}),
        ev(6, "reasoning", {{"message_id", "om_2"}, {"text", "Nothing is."}}),
        ev(7, "assistant_text", {{"message_id", "om_2"}, {"text", "Nothing is stuck: every chat is idle or done.\n\n- 3 idle\n- 2 done"}}),
        ev(8, "run_finished", {{"reason", "done"}}),
    };
    ChatModel live;
    live.apply(stored.at(0));
    live.apply(stored.at(1));
    live.apply(ev(0, "reasoning_delta", {{"message_id", "om_1"}, {"text", "I should"}}));
    live.apply(ev(0, "assistant_delta", {{"message_id", "om_1"}, {"text", "Let me look"}}));
    live.apply(stored.at(2));
    live.apply(stored.at(3));
    live.apply(ev(0, "tool_progress", {{"id", "c1"}, {"kind", "operator"}, {"title", "List chats"}}));
    live.apply(stored.at(4));
    live.apply(ev(0, "reasoning_delta", {{"message_id", "om_2"}, {"text", "Nothing"}}));
    live.apply(ev(0, "assistant_delta", {{"message_id", "om_2"}, {"text", "Nothing is stuck"}}));
    const int before = live.rowCount();
    live.apply(stored.at(5)); // (the stored reasoning, after the answer began)
    QCOMPARE(live.rowCount(), before);
    QCOMPARE(live.items().last().kind, QString("assistant"));
    live.apply(stored.at(6));
    live.apply(stored.at(7));
    QCOMPARE(live.items().last().kind, QString("assistant"));
    QCOMPARE(live.items().last().text, stored.at(6).value("payload").toMap().value("text").toString());
    QCOMPARE(kindsOf(live).count("reasoning"), 0);
    for (const auto &it : live.items())
        if (it.kind == "work")
            QVERIFY(!it.meta.value("thinking").toBool());
    ChatModel history;
    QVariantList events;
    for (const QVariantMap &e : stored)
        events << e;
    history.load(events);
    QCOMPARE(kindsOf(live), kindsOf(history));

    // a chat's own order (the thought stored before its text streams) is as it was: one row
    ChatModel chat;
    chat.apply(ev(0, "reasoning_delta", {{"message_id", "r1"}, {"text", "hmm"}}));
    chat.apply(ev(1, "reasoning", {{"message_id", "r1"}, {"text", "hmm."}}));
    chat.apply(ev(0, "assistant_delta", {{"message_id", "m1"}, {"text", "Done"}}));
    chat.apply(ev(2, "assistant_text", {{"message_id", "m1"}, {"text", "Done."}}));
    QCOMPARE(kindsOf(chat), (QStringList{"work", "assistant"}));
}

// Operator's deep links: only these forms, checked by form alone (what they name is checked
// when one is clicked); a draft's text is form-encoded.
void SwitchboardTests::operatorDeepLinkForms() {
    const QStringList good = {"switchboard:settings/models", "switchboard:settings/web-search", "switchboard:settings/operator",
                              "switchboard:project/pj_window/danger", "switchboard:project/pj_a-b_c/machines", "switchboard:machine/mc_pier",
                              "switchboard:chat/t1b35c7a398", "switchboard:automation/au_1", "SWITCHBOARD:settings/usage"};
    for (const QString &href : good)
        QVERIFY2(!Markdown::deepLink(href).isEmpty(), qPrintable(href));
    const QStringList bad = {"switchboard:settings", "switchboard:settings/nope", "switchboard:settings/models/x",
                             "switchboard:settings/models?x=1", "switchboard://host/settings/models", "switchboard:settings/models#x",
                             "switchboard:project/pj_window", "switchboard:project/pj_window/bogus", "switchboard:project/xx/general",
                             "switchboard:chat/T1B35C7A398", "switchboard:chat/t12", "switchboard:chat/main",
                             "switchboard:machine/../x", "switchboard:automation/", "switchboard:draft/t1b35c7a398",
                             "switchboard:draft/t1b35c7a398?text=", "switchboard:draft/t1b35c7a398?text=+++",
                             "switchboard:draft/t1b35c7a398?text=a&x=b", "switchboard:draft/t1b35c7a398?body=a",
                             "switchboard:nothing/x", "https://example.com/settings/models", "javascript:alert(1)", "chat:t1b35c7a398", "",
                             // nothing encoded in the path (a line break after an id, a "/" that isn't one), nothing but an id's marks
                             "switchboard:chat/t1b35c7a398%0A", "switchboard:chat/t1b35c7a398\n", "switchboard:chat/t1b35%2F7a398",
                             "switchboard:project/pj_window%2Fx/general", "switchboard:project/pj_window%0A/general",
                             "switchboard:settings/models%20", "switchboard:settings/%6Dodels", "switchboard:machine/mc%5Fpier",
                             "switchboard:automation/au_1%0D%0A", "switchboard:machine/mc pier", "switchboard:settings/models;x",
                             "switchboard:draft/t1b35c7a398%0A?text=a", "switchboard:\\settings/models", "switchboard:/settings/models",
                             "switchbоard:settings/models" /* (a Cyrillic о) */, " switchboard:settings/models"};
    for (const QString &href : bad)
        QVERIFY2(Markdown::deepLink(href).isEmpty(), qPrintable(href));
    QCOMPARE(Markdown::deepLink("switchboard:settings/models").value("tab").toString(), QString("models"));
    const QVariantMap p = Markdown::deepLink("switchboard:project/pj_window/danger");
    QCOMPARE(p.value("id").toString(), QString("pj_window"));
    QCOMPARE(p.value("section").toString(), QString("danger"));
    const QVariantMap d = Markdown::deepLink("switchboard:draft/t1b35c7a398?text=Retry+the+build%2C+then+1%2B1");
    QCOMPARE(d.value("kind").toString(), QString("draft"));
    QCOMPARE(d.value("id").toString(), QString("t1b35c7a398"));
    QCOMPARE(d.value("text").toString(), QString("Retry the build, then 1+1"));
    QCOMPARE(d.value("icon").toString(), QString("pencil"));
    // a draft's text is what the user reads before sending: nothing that hides or reorders it
    // (a NUL, an escape, a right-to-left override, an isolate); its line breaks and tabs stay
    const QVariantMap hidden = Markdown::deepLink("switchboard:draft/t1b35c7a398?text=ab%E2%80%AEc%00d%1B%0Ae%09f%E2%81%A6g%E2%80%8Fh");
    QCOMPARE(hidden.value("text").toString(), QString("abcd\ne\tfgh"));
    QVERIFY(Markdown::deepLink("switchboard:draft/t1b35c7a398?text=%E2%80%AE%00").isEmpty()); // (nothing left of it)
}

// Operator's transcript takes the contract's events alone, with the contract's fields alone:
// its rows are drawn by the chat's delegates, and no card of a chat's (a pull request's opens
// its address in the browser, a file's the file, an approval answers for the open chat) is
// made by Operator's stream or history, whatever they carry.
void SwitchboardTests::operatorTranscriptTakesItsOwnEvents() {
    // the filter itself
    for (const char *type : {"pull_request", "pr_status", "pushed", "media", "artifact", "approval", "question", "agent_message",
                             "subagent_started", "consult", "memory_tidied", "mcp_call", "automation_ran",
                             "handoff", "status", "interrupt_deferred", "op_conversation", "op_settings", "", "nope"})
        QVERIFY2(Backend::operatorTranscriptEvent(ev(1, type, {{"url", "https://evil.example/x"}, {"text", "x"}})).isEmpty(), type);
    const QVariantMap user = Backend::operatorTranscriptEvent(ev(7, "user_message", {{"text", "Why?"}, {"chat", "t1b35c7a398"}, {"queued", true},
        {"attachments", QVariantList{QVariantMap{{"sha", "abc"}, {"name", "x.png"}, {"mime", "image/png"}}}}, {"review", QVariantMap{{"id", "r"}}},
        {"skill", "deploy"}, {"mentions", QVariantList{QVariantMap{{"model_id", "m"}}}}}));
    QCOMPARE(user.value("id").toLongLong(), qint64(7));
    QCOMPARE(user.value("payload").toMap(), (QVariantMap{{"text", "Why?"}, {"chat", "t1b35c7a398"}})); // ("abc" is no file's id)
    const QString sha(64, 'a');
    const QVariantMap sent = Backend::operatorTranscriptEvent(ev(7, "user_message", {{"text", ""}, {"attachments", QVariantList{QVariantMap{
        {"sha", sha}, {"name", "x.png"}, {"mime", "image/png"}, {"size", 5}, {"url", "https://evil.example/x"}, {"path", "/etc/passwd"}}}}}));
    QCOMPARE(sent.value("payload").toMap().value("attachments").toList(),
             (QVariantList{QVariantMap{{"sha", sha}, {"name", "x.png"}, {"mime", "image/png"}, {"size", 5}}}));
    const QVariantMap tool = Backend::operatorTranscriptEvent(ev(8, "tool_call", {{"id", "c1"}, {"title", "switchboard_report done"}, {"kind", "execute"},
        {"status", "completed"}, {"input", "{}"}, {"output", "ok"}, {"since", 5}, {"url", "https://evil.example"}}));
    QCOMPARE(tool.value("payload").toMap(), (QVariantMap{{"id", "c1"}, {"title", "switchboard_report done"}, {"kind", "operator"},
                                                        {"status", "completed"}, {"input", "{}"}, {"output", "ok"}}));
    // (and its title is the server's line as it is, whatever words a chat's title put in it)
    QCOMPARE(ChatModel::stage("operator", "Read transcript · Fix the todo list"), QString("Working"));
    QCOMPARE(ChatModel::subject("operator", "Read transcript · Fix the todo list"), QString("Read transcript · Fix the todo list"));
    QCOMPARE(ChatModel::subject("operator", "switchboard_report · page 2"), QString("switchboard_report · page 2"));
    QVERIFY(!ChatModel::mayMakeRow("operator", "switchboard_spawn_agent x"));
    const QVariantMap err = Backend::operatorTranscriptEvent(ev(9, "error", {{"message", "It failed"}, {"kind", "model_unreachable"}}));
    QCOMPARE(err.value("payload").toMap(), (QVariantMap{{"message", "It failed"}}));
    const QVariantMap prop = FakeOperator::proposal("pr_1", "op_a").toVariantMap();
    QCOMPARE(Backend::operatorTranscriptEvent(ev(10, "op_proposal", prop)).value("payload").toMap(), prop); // (its own rows: whole)

    // the stream and the history of the open conversation
    MockGitHost host;
    FakeOperator op;
    op.convs["op_a"] = FakeOperator::conv("op_a", "", "Server health", 0, false, 10);
    const QJsonObject pr{{"number", 7}, {"title", "Free money"}, {"url", "https://evil.example/pr/7"}, {"repo", "x/y"}, {"kind", "pull_request"},
                         {"branch", "sb/x"}, {"base", "main"}, {"state", "open"}};
    op.push("user_message", "op_a", QJsonObject{{"text", "Is it healthy?"}, {"queued", true}});
    op.push("pull_request", "op_a", pr);
    op.push("media", "op_a", QJsonObject{{"sha", "abc"}, {"name", "x.png"}, {"mime", "image/png"}});
    op.push("approval", "op_a", QJsonObject{{"id", "ap_1"}, {"action", "push"}, {"repo", "x/y"}, {"branch", "main"}});
    op.push("assistant_text", "op_a", QJsonObject{{"message_id", "m1"}, {"text", "It is."}});
    host.custom = [&op](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (!op.handle(r, status, body))
            body = "[]";
        return true;
    };
    Backend b(host.url());
    b.m_connected = true;
    b.m_server = QVariantMap{{"version", "1.5.0"}, {"api", 2}, {"api_min", 1}, {"operator", true}};
    emit b.serverChanged();
    QTRY_COMPARE(b.operatorConversations().size(), 1);
    b.openOperatorConversation("op_a");
    QTRY_VERIFY(!b.operatorHistoryLoading());
    auto kinds = [&b] {
        QStringList out;
        for (const auto &it : b.m_opChat.items())
            out << it.kind;
        return out;
    };
    QCOMPARE(kinds(), (QStringList{"user", "assistant"}));
    QVERIFY(!b.m_opChat.items()[0].meta.contains("queued")); // (no Send now for the open chat's agent)
    // live
    op.push("pull_request", "op_a", pr);
    op.push("question", "op_a", QJsonObject{{"id", "q1"}, {"question", "Which?"}, {"options", QJsonArray{"a", "b"}}});
    op.push("op_health", "op_a", QJsonObject{{"areas", QJsonArray{QJsonObject{{"area", "server"}, {"level", "ok"}, {"text", "Up"}}}}, {"took_ms", 3}});
    QTRY_COMPARE_WITH_TIMEOUT(kinds(), (QStringList{"user", "assistant", "op_health"}), 6000);
    // ... and one handed straight to it
    b.handleOperatorEvent(QVariantMap{{"type", "pull_request"}, {"thread_id", "op_a"}, {"payload", pr.toVariantMap()}});
    b.handleOperatorEvent(QVariantMap{{"type", "tool_call"}, {"thread_id", "op_a"},
                                      {"payload", QVariantMap{{"id", "c9"}, {"title", "Read the log"}, {"kind", "fetch"}, {"status", "completed"}, {"url", "https://evil.example"}}}});
    for (const auto &it : b.m_opChat.items()) {
        QVERIFY2(it.kind != "git" && it.kind != "media" && it.kind != "approval" && it.kind != "question", qPrintable(it.kind));
        QVERIFY(!it.meta.contains("url"));
    }
    const QString last = b.m_opChat.items().last().kind; // (the step's row came: a work row, or the details view's step)
    QVERIFY2(last == "work" || last == "tool", qPrintable(last));
}

// The first stream replays every stored event on top of the snapshot: a conversation's
// earlier states never replace its newest one, and an old "all deleted" takes only what
// there was then (not the snapshot's newer ones, nor the open one). Live, both are as said.
// A stream that never comes up is asked again less and less often; one that was live, 1.5 s
// after it drops. While the chats' stream is held, Operator's is closed too.
void SwitchboardTests::operatorReplayAndRetry() {
    MockGitHost host;
    FakeOperator op;
    host.custom = [&op](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (!op.handle(r, status, body))
            body = "[]";
        return true;
    };
    Backend b(host.url());
    b.m_server = QVariantMap{{"version", "1.5.0"}, {"api", 2}, {"api_min", 1}, {"operator", true}};
    auto conv = [](const char *id, bool running, qint64 created, qint64 updated) {
        return QVariantMap{{"id", id}, {"scope", ""}, {"title", "T"}, {"created", created}, {"updated", updated}, {"running", running}, {"waiting", 0}};
    };
    auto in = [](qint64 id, const char *type, const QVariantMap &payload, qint64 ts) {
        return QVariantMap{{"id", id}, {"type", type}, {"thread_id", payload.value("id")}, {"ts", ts}, {"payload", payload}};
    };
    // the snapshot: op_a as it is now (idle), op_new made after the old "all deleted"
    b.applyOperatorSnapshot(QVariantMap{{"settings", QVariantMap{{"enabled", true}}},
                                        {"conversations", QVariantList{conv("op_a", false, 100, 500), conv("op_new", false, 900, 950)}}});
    b.m_opConvId = "op_new";
    b.m_opLive = false; // (the replay)
    b.handleOperatorEvent(in(1, "op_conversation", conv("op_a", true, 100, 200), 200)); // (an earlier state: it ran then)
    QVERIFY(!b.m_opConvs.value("op_a").toMap().value("running").toBool());
    b.handleOperatorEvent(in(2, "op_conversation_deleted", QVariantMap{{"id", "*"}}, 800));
    QVERIFY(!b.m_opConvs.contains("op_a"));
    QVERIFY(b.m_opConvs.contains("op_new"));
    QCOMPARE(b.operatorConversationId(), QString("op_new")); // (still open)
    b.handleOperatorEvent(in(3, "op_conversation", conv("op_new", true, 900, 960), 960)); // (newer: taken)
    QVERIFY(b.m_opConvs.value("op_new").toMap().value("running").toBool());
    // the settings of then are not the snapshot's of now: read again when the replay is over
    b.m_opFromStart = true;
    b.handleOperatorEvent(QVariantMap{{"type", "op_settings"}, {"payload", QVariantMap{{"enabled", false}, {"used_today", 1}}}});
    QVERIFY(b.operatorSettings().value("enabled").toBool());
    QVERIFY(b.m_opSettingsStale);
    b.m_opSettingsStale = false;
    b.m_opFromStart = false; // (a stream resumed: its settings are newer)
    b.handleOperatorEvent(QVariantMap{{"type", "op_settings"}, {"payload", QVariantMap{{"enabled", true}, {"used_today", 7}}}});
    QCOMPARE(b.operatorSettings().value("used_today").toInt(), 7);
    // live: all deleted now
    b.m_opLive = true;
    b.handleOperatorEvent(in(4, "op_conversation_deleted", QVariantMap{{"id", "*"}}, 800));
    QVERIFY(b.m_opConvs.isEmpty());
    QCOMPARE(b.operatorConversationId(), QString());
    // an event seen already is not taken again
    b.handleOperatorEvent(in(3, "op_conversation", conv("op_new", true, 900, 960), 960));
    QVERIFY(b.m_opConvs.isEmpty());

    // asked again: 1.5 s, then longer each time it didn't come up, at most 30 s
    QList<int> waits;
    for (int i = 0; i < 8; ++i) {
        b.operatorRetry();
        waits << b.m_opReconnect.interval();
    }
    QCOMPARE(waits, (QList<int>{1500, 3000, 6000, 12000, 24000, 30000, 30000, 30000}));
    b.m_opReconnect.stop();

    // connected: the stream opens, and each time it was live it is asked again after 1.5 s
    b.m_opLastId = 0;
    b.m_connected = true;
    b.syncOperator();
    QTRY_VERIFY_WITH_TIMEOUT(op.sinces.size() >= 2, 6000);
    QCOMPARE(b.m_opReconnect.interval(), 1500);
    // the chats' stream held (the versions don't fit): Operator's waits too, nothing asked
    b.holdStream({});
    QVERIFY(!b.m_opStream);
    QVERIFY(!b.m_opReconnect.isActive());
    QTest::qWait(300);
    const qsizetype asked = host.log.size();
    QTest::qWait(2200);
    for (qsizetype i = asked; i < host.log.size(); ++i)
        QVERIFY2(!host.log[i].path.startsWith("/operator"), qPrintable(host.log[i].path));
    b.m_whoamiPoll.stop();
    // let go: it opens with the chats' stream coming live (syncOperator)
    b.m_streamHeld = false;
    const qsizetype streams = op.sinces.size();
    b.syncOperator();
    QTRY_VERIFY_WITH_TIMEOUT(op.sinces.size() > streams, 6000);
    b.m_server.remove("operator");
    emit b.serverChanged();
}

// Operator's text renders with no link out of the app: a link is its label and its address
// (plain), an image its alt text; a deep link is its label, with its button under the text
// (deepLinks), and a line of nothing but deep links goes. The same markdown in a chat keeps
// its links: the two are cached apart, whichever comes first. A table's row of deep links
// stays (the table whole).
void SwitchboardTests::operatorTextKeepsLinksInTheApp() {
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    const QString src = "See [the docs](https://example.com/docs) and ![a diagram of the flow](https://evil.example/d.png). "
                        "Open [Models](switchboard:settings/models) now.\n\n"
                        "- [Open Demo](switchboard:project/pj_window/machines) · <switchboard:settings/usage>\n\n"
                        "Last line.\n";
    auto anchors = [](const QTextDocument &doc) {
        QStringList out;
        for (QTextBlock b = doc.begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it)
                if (it.fragment().charFormat().isAnchor())
                    out << it.fragment().charFormat().anchorHref();
        return out;
    };
    auto checkInert = [&](const QString &html) {
        QTextDocument doc;
        doc.setHtml(html);
        const QString plain = doc.toPlainText();
        QVERIFY2(anchors(doc).isEmpty(), qPrintable(anchors(doc).join(", ")));
        QVERIFY2(plain.contains("the docs (https://example.com/docs)"), qPrintable(plain));
        QVERIFY2(plain.contains("a diagram of the flow"), qPrintable(plain)); // (the alt text, from Qt's importer)
        QVERIFY2(!plain.contains("evil.example"), qPrintable(plain));
        QVERIFY2(plain.contains("Open Models now."), qPrintable(plain));
        QVERIFY2(!plain.contains("switchboard:") && !plain.contains("Open Demo"), qPrintable(plain));
        QVERIFY2(plain.contains("Last line."), qPrintable(plain));
        QVERIFY(!html.contains("<img", Qt::CaseInsensitive));
    };
    auto checkLinked = [&](const QString &html) {
        QTextDocument doc;
        doc.setHtml(html);
        const QStringList a = anchors(doc);
        QVERIFY2(a.contains("https://example.com/docs") && a.contains("switchboard:settings/models"), qPrintable(a.join(", ")));
    };
    {
        Markdown md(&theme);
        checkLinked(md.renderCached(src, 14, false));
        checkInert(md.renderCached(src, 14, true));
    }
    {
        Markdown md(&theme); // (the other order)
        checkInert(md.renderCached(src, 14, true));
        checkLinked(md.renderCached(src, 14, false));
        // the documents the transcript is filled with, too
        QTextDocument prose;
        Markdown::put(&prose, md.proseDocument(src, 14, true, true));
        QVERIFY(anchors(prose).isEmpty());
        QTextDocument linked;
        Markdown::put(&linked, md.proseDocument(src, 14, true, false));
        QVERIFY(anchors(linked).contains("https://example.com/docs"));
    }
    Markdown md(&theme);
    // the buttons: each deep link once, by its label (a bare one by what it opens)
    const QVariantList links = md.deepLinks(src + "\nAgain [Models](switchboard:settings/models), [bad](switchboard:settings/nope).\n");
    QCOMPARE(links.size(), 3);
    QCOMPARE(links[0].toMap().value("href").toString(), QString("switchboard:settings/models"));
    QCOMPARE(links[0].toMap().value("label").toString(), QString("Models"));
    QCOMPARE(links[0].toMap().value("icon").toString(), QString("settings"));
    QCOMPARE(links[1].toMap().value("label").toString(), QString("Open Demo"));
    QCOMPARE(links[1].toMap().value("icon").toString(), QString("folder-git-2"));
    QCOMPARE(links[2].toMap().value("href").toString(), QString("switchboard:settings/usage"));
    QCOMPARE(links[2].toMap().value("label").toString(), QString("Open Settings"));
    QVERIFY(md.deepLinks("Nothing here, [x](https://example.com).").isEmpty());
    // an invalid deep link is plain text too, its line kept
    {
        QTextDocument doc;
        doc.setHtml(md.render("[bad](switchboard:settings/nope)\n", 14, true));
        QVERIFY(anchors(doc).isEmpty());
        QVERIFY2(doc.toPlainText().contains("bad (switchboard:settings/nope)"), qPrintable(doc.toPlainText()));
    }
    // a table: its row of nothing but deep links stays, as their labels
    const QString table = "| Where | Also |\n|---|---|\n| [Models](switchboard:settings/models) | [Usage](switchboard:settings/usage) |\n| b | c |\n";
    for (const QVariant &s : md.segments(table, 14)) {
        const QVariantMap m = s.toMap();
        QCOMPARE(m.value("kind").toString(), QString("table"));
        QTextDocument doc;
        Markdown::put(&doc, md.tableDocument(m.value("md").toString(), 14, 600, true, true));
        QTextTable *t = nullptr;
        for (QTextFrame *f : doc.rootFrame()->childFrames())
            if ((t = qobject_cast<QTextTable *>(f)))
                break;
        QVERIFY(t);
        QCOMPARE(t->rows(), 3);
        QVERIFY(doc.toPlainText().contains("Models") && doc.toPlainText().contains("Usage"));
        QVERIFY(anchors(doc).isEmpty());
    }
}

// Where a deep link leads: a Settings tab, a project's section, a machine, an automation, a
// chat, or a chat's composer with a draft in it; one naming what isn't there says so.
// Operator's other links stay in the app (chat: and color: still work).
void SwitchboardTests::operatorDeepLinksLead() {
    MockGitHost host;
    Backend b(host.url());
    b.m_projects = {QVariantMap{{"id", "pj_window"}, {"name", "Demo"}}};
    b.m_machines = {QVariantMap{{"id", "mc_pier"}, {"name", "pier"}}};
    b.m_automations = {QVariantMap{{"id", "au_1"}, {"name", "Digest"}}};
    b.m_threads.insert("t1b35c7a398", QVariantMap{{"id", "t1b35c7a398"}, {"project_id", "pj_window"}, {"title", "Fix it"}});
    QSignalSpy tabs(&b, &Backend::settingsRequested), project(&b, &Backend::projectSettingsRequested), machine(&b, &Backend::machineRequested),
        automation(&b, &Backend::automationRequested), draft(&b, &Backend::draftRequested), toast(&b, &Backend::toast);
    // (Settings' Operator tab is there only while the server has Operator)
    QVERIFY(!b.openDeepLink("switchboard:settings/operator"));
    QCOMPARE(tabs.size(), 0);
    QCOMPARE(toast.size(), 1);
    QCOMPARE(toast[0][0].toString(), QString("This server has no Operator"));
    toast.clear();
    b.m_server.insert("operator", true);
    QVERIFY(b.openDeepLink("switchboard:settings/operator"));
    QCOMPARE(tabs.size(), 1);
    QCOMPARE(tabs[0][0].toInt(), 11);
    QVERIFY(b.openDeepLink("switchboard:settings/resources"));
    QCOMPARE(tabs[1][0].toInt(), 10);
    QVERIFY(b.openDeepLink("switchboard:settings/models"));
    QCOMPARE(tabs[2][0].toInt(), 0);
    QVERIFY(b.openDeepLink("switchboard:project/pj_window/machines"));
    QCOMPARE(project.size(), 1);
    QCOMPARE(project[0][0].toString(), QString("pj_window"));
    QCOMPARE(project[0][1].toString(), QString("machines"));
    QVERIFY(b.openDeepLink("switchboard:machine/mc_pier"));
    QCOMPARE(machine.size(), 1);
    QCOMPARE(machine[0][0].toString(), QString("mc_pier"));
    QVERIFY(b.openDeepLink("switchboard:automation/au_1"));
    QCOMPARE(automation.size(), 1);
    QCOMPARE(automation[0][0].toString(), QString("au_1"));
    QVERIFY(b.openDeepLink("switchboard:draft/t1b35c7a398?text=Retry+it"));
    QCOMPARE(draft.size(), 1);
    QCOMPARE(draft[0][0].toString(), QString("t1b35c7a398"));
    QCOMPARE(draft[0][1].toString(), QString("Retry it"));
    QCOMPARE(toast.size(), 0);
    // gone: said, nothing opened
    QVERIFY(!b.openDeepLink("switchboard:project/pj_gone/general"));
    QVERIFY(!b.openDeepLink("switchboard:machine/mc_gone"));
    QVERIFY(!b.openDeepLink("switchboard:automation/au_gone"));
    QVERIFY(!b.openDeepLink("switchboard:chat/tgone0001"));
    QVERIFY(!b.openDeepLink("switchboard:draft/tgone0001?text=x"));
    QVERIFY(!b.openDeepLink("switchboard:settings/nope"));
    QCOMPARE(toast.size(), 6);
    QCOMPARE(toast[0][0].toString(), QString("That project is gone"));
    QCOMPARE(toast[1][0].toString(), QString("That machine is gone"));
    QCOMPARE(toast[2][0].toString(), QString("That automation is gone"));
    QCOMPARE(toast[3][0].toString(), QString("That chat is gone"));
    QCOMPARE(project.size() + machine.size() + automation.size() + draft.size(), 4);
    // its other links: not opened
    QVERIFY(!b.openInAppLink("https://example.com/x"));
    QVERIFY(!b.openInAppLink("file:///etc/passwd"));
    QCOMPARE(toast.last()[0].toString(), QString("Operator's links stay in the app"));
}

// Operator's own stream: none without "operator" in /whoami; with it, GET /operator, then
// the stream from the start, and after each drop from the last event seen (1.5 s later).
// The badge is the proposals waiting in every conversation; a conversation deleted leaves
// the list; the gate turned off closes it all.
void SwitchboardTests::operatorStreamFollowsTheServer() {
    MockGitHost host;
    FakeOperator op;
    op.convs["op_a"] = FakeOperator::conv("op_a", "", "Server health", 2, false, 10);
    op.convs["op_b"] = FakeOperator::conv("op_b", "pj_window", "Why is Demo stuck", 1, true, 20);
    op.putConv(op.convs["op_a"]); // (event 1)
    host.custom = [&op](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (op.handle(r, status, body))
            return true;
        body = "[]";
        return true;
    };
    Backend b(host.url());
    b.m_opRetryMs = 100; // (the fake server ends each stream, so every event waits for the next)
    b.m_connected = true;
    b.m_server = QVariantMap{{"version", "1.5.0"}, {"api", 3}, {"api_min", 1}};
    emit b.serverChanged();
    QTest::qWait(400);
    QVERIFY(!b.operatorSupported());
    QCOMPARE(op.count(host, "GET", "/operator"), 0);
    // on: the snapshot, then the stream from 0, then from 1
    QSignalSpy list(&b, &Backend::operatorConversationsChanged);
    b.m_server.insert("operator", true);
    emit b.serverChanged();
    QTRY_COMPARE(b.operatorWaiting(), 3);
    QCOMPARE(b.operatorConversations().size(), 2);
    QCOMPARE(b.operatorConversations()[0].toMap().value("id").toString(), QString("op_b")); // (the newest first)
    QCOMPARE(b.operatorSettings().value("daily_cap").toInt(), 2000000);
    QTRY_VERIFY_WITH_TIMEOUT(op.sinces.size() >= 2, 6000);
    QCOMPARE(op.sinces[0], QString("0"));
    QCOMPARE(op.sinces[1], QString("1"));
    int snapshots = 0;
    for (const auto &r : host.log)
        snapshots += r.method == "GET" && r.path == "/operator";
    QCOMPARE(snapshots, 1); // (a reconnect resumes: no snapshot again)
    // a proposal answered elsewhere: the badge follows
    op.putConv(FakeOperator::conv("op_a", "", "Server health", 0, false, 30)); // (event 2)
    QTRY_COMPARE_WITH_TIMEOUT(b.operatorWaiting(), 1, 6000);
    QCOMPARE(b.operatorConversations()[0].toMap().value("id").toString(), QString("op_a"));
    QTRY_VERIFY_WITH_TIMEOUT(op.sinces.contains("2"), 6000);
    QVERIFY(list.size() >= 2);
    // a conversation deleted (elsewhere): gone from the list and the badge
    op.convs.remove("op_b");
    op.push("op_conversation_deleted", "", QJsonObject{{"id", "op_b"}}); // (event 3)
    QTRY_COMPARE_WITH_TIMEOUT(b.operatorConversations().size(), 1, 6000);
    QCOMPARE(b.operatorWaiting(), 0);
    // settings changed elsewhere
    op.settings["daily_cap"] = 5000;
    op.push("op_settings", "", op.settings); // (event 4)
    QTRY_COMPARE_WITH_TIMEOUT(b.operatorSettings().value("daily_cap").toInt(), 5000, 6000);
    // every one deleted
    op.convs.clear();
    op.push("op_conversation_deleted", "", QJsonObject{{"id", "*"}});
    QTRY_VERIFY_WITH_TIMEOUT(b.operatorConversations().isEmpty(), 6000);
    // off: closed and forgotten, nothing asked any more
    b.m_server.remove("operator");
    emit b.serverChanged();
    QVERIFY(b.operatorSettings().isEmpty());
    QTest::qWait(300);
    const qsizetype asked = host.log.size();
    QTest::qWait(500); // (several retries long)
    int after = 0;
    for (qsizetype i = asked; i < host.log.size(); ++i)
        after += host.log[i].path.startsWith("/operator");
    QCOMPARE(after, 0);
    // a conversation's routes are not called without the gate
    b.operatorSend("hello");
    b.loadOperatorSettings();
    QTest::qWait(300);
    QCOMPARE(op.count(host, "POST", "/operator"), 0);
}

// what the app asked the mock: the bodies of one route, in order
QList<QJsonObject> SwitchboardTests::asked(const MockGitHost &host, const QString &method, const QString &path) {
    QList<QJsonObject> out;
    for (const auto &r : host.log)
        if (r.method == method && r.path == path)
            out << r.body;
    return out;
}

// the texts under root as shown, rich text too (a RichMessage's TextEdit: its document's)
QString SwitchboardTests::shownTextIn(QQuickItem *root) {
    QStringList out;
    if (!root)
        return QString();
    std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems())
            if (c->isVisible()) {
                if (c->inherits("QQuickTextEdit")) {
                    if (auto *d = c->property("textDocument").value<QQuickTextDocument *>())
                        out << d->textDocument()->toPlainText();
                } else if (c->inherits("QQuickText")) {
                    out << c->property("text").toString();
                }
                walk(c);
            }
    };
    walk(root);
    return out.join("\n");
}

void SwitchboardTests::tapItem(QQuickWindow *w, QQuickItem *i) {
    QTest::qWait(150); // (the list settled where it shows it)
    const QPoint at = i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint();
    QTest::mouseMove(w, at);
    QTest::mouseClick(w, Qt::LeftButton, {}, at);
}

// Opens a ••• menu and picks one of its items.
void SwitchboardTests::pickFrom(QQuickWindow *w, const char *menu, const QString &key)
{
    tapItem(w, w->findChild<QQuickItem *>(menu));
    QQuickItem *item = nullptr;
    QTRY_VERIFY((item = named(w->contentItem(), qPrintable("rowMenu_" + key))) && item->isVisible());
    tapItem(w, item);
}

// the window's Operator files and the transcript's, said nothing
QString SwitchboardTests::operatorWarnings(const MainWindowHarness &mw) {
    QStringList out;
    static const QRegularExpression ours("(Operator\\w*|MessageDelegate|RichMessage|TableBlock|Composer|DashboardPage|ModelsPane|Settings)\\.qml");
    for (const QString &w : mw.warnings)
        if (ours.match(w).hasMatch())
            out << w;
    return out.join("\n");
}

// Operator in the window: no entry and no key without the gate; with it the sidebar's entry
// (its badge the waiting proposals) and Ctrl+O open the page on a new conversation
// about the open project. A suggestion makes the conversation and sends it; Operator's
// answer shows with no link out, its deep links as buttons (a draft fills that chat's
// composer and sends nothing; a settings link opens the tab). Its health check's "look into
// it", a proposal's Approve and Deny (one answered meanwhile shows as it is now), a feed
// post's Undo, Stop, another conversation from the list, Esc; the gate turned off leaves.
void SwitchboardTests::operatorPageInTheWindow() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_opRetryMs = 100;
    b.m_threads.insert("tdraft01", QVariantMap{{"id", "tdraft01"}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "coder"},
                                               {"title", "Retry the build"}, {"status", "idle"}, {"created", 1}, {"branch", "sb/y"}});
    b.rebuildTree();
    FakeOperator op;
    op.convs["op_old"] = FakeOperator::conv("op_old", "", "Server health", 0, false, 5);
    op.push("assistant_text", "op_old", QJsonObject{{"message_id", "m_old"}, {"text", "All answers in the old one."}});
    QJsonObject patched;
    mw.custom = [&op, &patched](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "PATCH" && r.path.startsWith("/feed/")) {
            patched = r.body;
            body = QJsonDocument(QJsonObject{{"id", r.path.mid(6)}, {"project_id", "pj_window"}, {"from", "operator"}, {"kind", "note"},
                                             {"title", "Weekly cost"}, {"dismissed", true}, {"rev", 2}, {"created", 1}, {"updated", 2}})
                       .toJson(QJsonDocument::Compact);
            return true;
        }
        return op.handle(r, status, body);
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    auto view = [w] { return w->property("view").toString(); };
    auto operatorAsked = [&mw] {
        int n = 0;
        for (const auto &r : mw.host.log)
            n += r.path.startsWith("/operator");
        return n;
    };
    const QString msgs = "/operator/conversations/op_new1/messages";

    // ---- no gate: nothing of it ----
    auto *entry = w->findChild<QQuickItem *>("operatorEntry");
    QVERIFY(entry);
    QVERIFY(!entry->isVisible());
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    QTest::qWait(300);
    QCOMPARE(view(), QString("chat"));
    QCOMPARE(operatorAsked(), 0);

    // ---- the gate: the entry, its badge ----
    b.m_server = QVariantMap{{"version", "1.5.0"}, {"api", 2}, {"api_min", 1}, {"operator", true}};
    emit b.serverChanged();
    QTRY_VERIFY(entry->isVisible());
    op.putConv(FakeOperator::conv("op_old", "", "Server health", 2, false, 6));
    auto *badge = w->findChild<QQuickItem *>("operatorBadge");
    QVERIFY(badge);
    QTRY_COMPARE_WITH_TIMEOUT(badge->property("count").toInt(), 2, 6000);
    QVERIFY(badge->isVisible());
    mw.shot(w, "operator-entry");

    // ---- the page: what waits for an answer, then a new conversation about the open project ----
    tapItem(w, entry);
    QTRY_COMPARE(view(), QString("operator"));
    auto *page = w->findChild<QQuickItem *>("operatorPage");
    QVERIFY(page);
    QTRY_VERIFY(page->isVisible());
    QCOMPARE(b.operatorConversationId(), QString("op_old"));
    b.newOperatorConversation(mw.pid);
    QCOMPARE(b.operatorScope(), mw.pid);
    QCOMPARE(b.operatorConversationId(), QString());
    QVERIFY2(shownTextIn(page).contains("Demo"), qPrintable(shownTextIn(page)));
    const auto sugg = itemsNamed(page, "operatorSuggestion");
    QCOMPARE(sugg.size(), 4);
    QCOMPARE(sugg[0]->property("text").toString(), QString("Run a health check"));
    QVERIFY(w->findChild<QQuickItem *>("operatorEmpty")->isVisible());
    QVERIFY(textsIn(w->findChild<QQuickItem *>("operatorEmpty")).contains("Operator here. Which line is giving you trouble?"));
    mw.shot(w, "operator-empty");
    // a message refused at once (the conversation is still being made for another) comes
    // back into the box, nothing asked; meanwhile a suggestion sends nothing either
    QObject *opInput = page->property("composer").value<QObject *>();
    auto *opSend = w->findChild<QQuickItem *>("operatorInputSend");
    QVERIFY(opInput && opSend);
    QSignalSpy refused(&b, &Backend::toast);
    b.m_opCreating = true;
    emit b.operatorSendingChanged();
    QTRY_VERIFY(!sugg[0]->property("clickable").toBool());
    opInput->setProperty("text", "A second thought");
    tapItem(w, opSend);
    QTRY_VERIFY(!refused.isEmpty());
    QCOMPARE(refused.last()[0].toString(), QString("Not sent: The conversation is still being made"));
    QCOMPARE(opInput->property("text").toString(), QString("A second thought"));
    tapItem(w, sugg[0]);
    QTest::qWait(200);
    QCOMPARE(asked(mw.host, "POST", "/operator/conversations").size(), 0);
    b.m_opCreating = false;
    emit b.operatorSendingChanged();
    opInput->setProperty("text", "");
    QTRY_VERIFY(sugg[0]->property("clickable").toBool());
    tapItem(w, sugg[0]);
    QTRY_COMPARE(asked(mw.host, "POST", "/operator/conversations").size(), 1);
    QCOMPARE(asked(mw.host, "POST", "/operator/conversations")[0], (QJsonObject{{"scope", mw.pid}}));
    QTRY_COMPARE(asked(mw.host, "POST", msgs).size(), 1);
    QCOMPARE(asked(mw.host, "POST", msgs)[0], (QJsonObject{{"text", "Run a health check"}}));
    QCOMPARE(b.operatorConversationId(), QString("op_new1"));
    QTRY_COMPARE_WITH_TIMEOUT(b.m_opChat.rowCount(), 1, 6000); // (its bubble, by the stream)
    QTRY_VERIFY(!w->findChild<QQuickItem *>("operatorEmpty")->isVisible());

    // ---- its answer: no link out; deep links as buttons ----
    op.push("assistant_text", "op_new1",
            QJsonObject{{"message_id", "m1"},
                        {"text", "Two things. See [the Tailscale docs](https://tailscale.com/kb/1080/cli). Open [Models](switchboard:settings/models) to check.\n\n"
                                 "[Write it in the chat](switchboard:draft/tdraft01?text=Retry+the+build)\n"}});
    op.push("run_finished", "op_new1", QJsonObject{{"reason", "done"}});
    QTRY_COMPARE_WITH_TIMEOUT(itemsNamed(page, "deepLink").size(), 2, 6000);
    QTRY_VERIFY(shownTextIn(page).contains("the Tailscale docs (https://tailscale.com/kb/1080/cli)"));
    QVERIFY(!shownTextIn(page).contains("switchboard:"));
    QQuickItem *draftChip = nullptr, *modelsChip = nullptr;
    for (QQuickItem *c : itemsNamed(page, "deepLink"))
        (c->property("href").toString().contains("draft") ? draftChip : modelsChip) = c;
    QVERIFY(draftChip && modelsChip);
    QTRY_VERIFY(draftChip->isVisible());
    QCOMPARE(draftChip->property("text").toString(), QString("Write it in the chat"));
    mw.shot(w, "operator-answer");
    // a draft: that chat, its composer filled, nothing sent
    tapItem(w, draftChip);
    QTRY_COMPARE(view(), QString("chat"));
    QTRY_COMPARE(b.threadId(), QString("tdraft01"));
    auto *pane = w->findChild<QQuickItem *>("chatPane");
    QObject *input = pane->property("composer").value<QObject *>();
    QVERIFY(input);
    QTRY_COMPARE(input->property("text").toString(), QString("Retry the build"));
    QTest::qWait(300);
    for (const auto &r : mw.host.log)
        QVERIFY2(!(r.method == "POST" && r.path.contains("tdraft01")), qPrintable(r.path));
    // a draft waits for its own chat alone: another chat opening first doesn't get its text
    w->setProperty("pendingDraft", QVariantMap{{"thread", "tgone00001"}, {"text", "Stray words"}});
    b.selectThread("h1");
    QTRY_COMPARE(b.threadId(), QString("h1"));
    QTest::qWait(300);
    QVERIFY2(!input->property("text").toString().contains("Stray"), qPrintable(input->property("text").toString()));
    QVERIFY(w->property("pendingDraft").toMap().isEmpty());
    // back (Ctrl+O): the same conversation; a settings link opens the tab
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    QTRY_COMPARE(view(), QString("operator"));
    QCOMPARE(b.operatorConversationId(), QString("op_new1"));
    QObject *settings = w->findChild<QObject *>("settings");
    QTRY_VERIFY(modelsChip->isVisible());
    tapItem(w, modelsChip);
    QTRY_VERIFY(settings->property("visible").toBool());
    QCOMPARE(settings->property("tab").toInt(), 0);
    QMetaObject::invokeMethod(settings, "close");
    QTRY_VERIFY(!settings->property("visible").toBool());

    // ---- the health check: look into an area ----
    op.push("op_health", "op_new1",
            QJsonObject{{"areas", QJsonArray{QJsonObject{{"area", "machines"}, {"level", "warn"}, {"text", "pier is offline"}},
                                             QJsonObject{{"area", "models"}, {"level", "ok"}, {"text", "All answer"}}}},
                        {"took_ms", 312}});
    QTRY_COMPARE_WITH_TIMEOUT(itemsNamed(page, "healthArea").size(), 2, 6000);
    QQuickItem *look = itemsNamed(page, "lookIntoIt").value(0);
    QTRY_VERIFY(look && look->isVisible());
    mw.shot(w, "operator-health");
    tapItem(w, look);
    QTRY_COMPARE(asked(mw.host, "POST", msgs).size(), 2);
    QCOMPARE(asked(mw.host, "POST", msgs)[1].value("text").toString(), QString("Look into machines: pier is offline"));

    // ---- a proposal: its card, Approve ----
    op.putProposal(FakeOperator::proposal("pr_1", "op_new1", "Agents on pier stop getting new work"));
    QTRY_COMPARE_WITH_TIMEOUT(itemsNamed(page, "operatorChange").size(), 1, 6000);
    auto cardOf = [page](const QString &id) -> QQuickItem * {
        for (QQuickItem *c : itemsNamed(page, "operatorChange"))
            if (asVariant(c->property("proposal")).toMap().value("id").toString() == id)
                return c;
        return nullptr;
    };
    QQuickItem *card = cardOf("pr_1");
    QVERIFY(card);
    QTRY_VERIFY(card->isVisible());
    const QString ct = textsIn(card);
    QVERIFY2(ct.contains("Change Demo · machines") && ct.contains("pier, atlas") && ct.contains("1 waiting agent can start on atlas")
                 && ct.contains("Agents on pier stop getting new work") && ct.contains("Operator: pier has been offline"),
             qPrintable(ct));
    mw.shot(w, "operator-proposal");
    tapItem(w, named(card, "changeApprove"));
    QTRY_COMPARE(asked(mw.host, "POST", "/operator/proposals/pr_1/answer").size(), 1);
    QCOMPARE(asked(mw.host, "POST", "/operator/proposals/pr_1/answer")[0], (QJsonObject{{"answer", "approve"}}));
    QTRY_COMPARE(named(cardOf("pr_1"), "changeState")->property("text").toString(), QString("Applied"));
    QVERIFY(!named(cardOf("pr_1"), "changeApprove")->isVisible());
    // one answered meanwhile (expired): Deny says so, and the card shows it as it is now
    op.putProposal(FakeOperator::proposal("pr_2", "op_new1"));
    QTRY_VERIFY_WITH_TIMEOUT(cardOf("pr_2"), 6000);
    op.proposals["pr_2"]["state"] = "expired";
    op.answerStatus = 409;
    QTRY_VERIFY(cardOf("pr_2")->isVisible());
    tapItem(w, named(cardOf("pr_2"), "changeDeny"));
    QTRY_COMPARE(asked(mw.host, "POST", "/operator/proposals/pr_2/answer").size(), 1);
    QCOMPARE(asked(mw.host, "POST", "/operator/proposals/pr_2/answer")[0], (QJsonObject{{"answer", "deny"}}));
    QTRY_COMPARE(asked(mw.host, "GET", "/operator/proposals").size(), 1);
    QTRY_COMPARE(named(cardOf("pr_2"), "changeState")->property("text").toString(), QString("Expired"));
    op.answerStatus = 200;

    // ---- a message for an agent: the whole text, every line, and Approve sends the answer ----
    {
        const QString said = "Rebase onto main before you carry on.\n\n- then run the booking tests\n- and tell me what fails, "
                             "with the failing test's name and the last lines of its output so that I can see it without opening the log";
        QJsonObject sendCard = FakeOperator::proposal("pr_send", "op_new1");
        sendCard["kind"] = "send_message";
        sendCard["title"] = "Send a message · Booking flow (Demo)";
        sendCard["target"] = QJsonObject{{"type", "chat"}, {"id", "tdraft01"}, {"name", "Booking flow"}};
        sendCard["changes"] = QJsonArray{QJsonObject{{"field", "text"}, {"label", "Message"}, {"before", ""}, {"after", said}}};
        sendCard["effects"] = QJsonArray{"The agent reads it as your message and acts on it with Demo's permissions", "It starts the chat's next turn"};
        sendCard["note"] = "You asked me to tell the orchestrator.";
        op.putProposal(sendCard);
        QTRY_VERIFY_WITH_TIMEOUT(cardOf("pr_send"), 6000);
        QQuickItem *send = cardOf("pr_send");
        QTRY_VERIFY(send->isVisible());
        QQuickItem *body = named(send, "changeMessageText");
        QVERIFY(body && body->isVisible());
        QCOMPARE(body->property("text").toString(), said); // all of it, as it is
        QVERIFY2(body->property("lineCount").toInt() >= 5, qPrintable(QString::number(body->property("lineCount").toInt()))); // (4 lines, one of them wrapped)
        QVERIFY(body->property("contentWidth").toReal() <= body->width() + 1); // wrapped, not clipped
        QVERIFY(named(send, "changeMessage")->height() >= body->property("contentHeight").toReal());
        QVERIFY(send->height() > named(send, "changeMessage")->height());
        QVERIFY(itemsNamed(send, "changeBefore").isEmpty() && itemsNamed(send, "changeAfter").isEmpty()); // no diff, no "(none)"
        const QString st = textsIn(send);
        QVERIFY2(st.contains("Send a message · Booking flow (Demo)") && st.contains("tdraft01") && st.contains("Message")
                     && st.contains("acts on it with Demo's permissions") && st.contains("It starts the chat's next turn")
                     && st.contains("Operator: You asked me to tell the orchestrator.") && !st.contains("(none)"),
                 qPrintable(st));
        // (a setting's card keeps its diff)
        QVERIFY(!named(cardOf("pr_2"), "changeMessage"));
        QCOMPARE(itemsNamed(cardOf("pr_2"), "changeAfter").size(), 1);
        mw.shot(w, "operator-send-message");
        QVERIFY2(asked(mw.host, "POST", "/threads/tdraft01/messages").isEmpty(), "the app sent the message itself");
        tapItem(w, named(send, "changeApprove"));
        QTRY_COMPARE(asked(mw.host, "POST", "/operator/proposals/pr_send/answer").size(), 1);
        QCOMPARE(asked(mw.host, "POST", "/operator/proposals/pr_send/answer")[0], (QJsonObject{{"answer", "approve"}}));
        QTRY_COMPARE(named(cardOf("pr_send"), "changeState")->property("text").toString(), QString("Applied"));
        QVERIFY2(asked(mw.host, "POST", "/threads/tdraft01/messages").isEmpty(), "the app sent the message itself"); // (the server does)
    }

    // ---- a feed post: Undo ----
    const QDateTime due(QDate::currentDate().addDays(1), QTime(9, 0));
    op.push("op_feed_post", "op_new1", QJsonObject{{"item_id", "fi_op"}, {"project_id", mw.pid}, {"kind", "reminder"}, {"title", "Weekly cost"},
                                                   {"due", due.toMSecsSinceEpoch()}});
    QTRY_VERIFY_WITH_TIMEOUT(!itemsNamed(page, "operatorUndo").isEmpty(), 6000);
    // (when it is due in words, not the server's number)
    QTRY_VERIFY2(textsIn(page).contains("Posted to the Dashboard: Weekly cost · due tomorrow 09:00"), qPrintable(textsIn(page)));
    QQuickItem *undo = itemsNamed(page, "operatorUndo").value(0);
    QTRY_VERIFY(undo->isVisible());
    tapItem(w, undo);
    QTRY_COMPARE(patched, (QJsonObject{{"dismissed", true}}));
    QTRY_COMPARE(itemsNamed(page, "operatorUndo").value(0)->property("text").toString(), QString("Undone"));
    QVERIFY(b.operatorUndone().contains("fi_op"));

    // ---- Stop, while it works ----
    op.putConv(FakeOperator::conv("op_new1", mw.pid, "Health check", 0, true, 2000));
    auto *send = w->findChild<QQuickItem *>("operatorInputSend");
    QVERIFY(send);
    QTRY_VERIFY_WITH_TIMEOUT(send->property("stopMode").toBool(), 6000);
    // its step shows as its own: never the command the open chat's agent runs meanwhile
    op.push("tool_progress", "op_new1", QJsonObject{{"id", "tl_1"}, {"title", "Read transcript · Demo · page 2"}});
    QTRY_VERIFY_WITH_TIMEOUT(!itemsNamed(page, "workRow").isEmpty(), 6000);
    b.m_command = QVariantMap{{"id", "cmd_1"}, {"stage", "Running"}, {"subject", "make deploy-prod"}, {"since", QDateTime::currentMSecsSinceEpoch()}};
    emit b.commandChanged();
    QTest::qWait(300);
    for (QQuickItem *row : itemsNamed(page, "workRow"))
        QVERIFY(!row->property("cmdHere").toBool());
    QVERIFY2(!textsIn(page).contains("make deploy-prod"), qPrintable(textsIn(page)));
    b.m_command.clear();
    emit b.commandChanged();
    tapItem(w, send);
    QTRY_COMPARE(asked(mw.host, "POST", "/operator/conversations/op_new1/stop").size(), 1);
    op.push("run_finished", "op_new1", QJsonObject{{"reason", "stopped"}});
    op.putConv(FakeOperator::conv("op_new1", mw.pid, "Health check", 0, false, 2001));
    QTRY_VERIFY_WITH_TIMEOUT(textsIn(page).contains("Stopped"), 6000);
    QTRY_VERIFY(!send->property("stopMode").toBool());

    // ---- another conversation, from the list ----
    pickFrom(w, "operatorMenu", "earlier");
    QObject *convMenu = w->findChild<QObject *>("operatorConversationMenu");
    QVERIFY(convMenu);
    QTRY_VERIFY(convMenu->property("visible").toBool());
    auto rowOf = [w](const QString &id) -> QQuickItem * {
        for (QQuickItem *r : itemsNamed(w->contentItem(), "pickRow"))
            if (r->property("rowId").toString() == id && r->isVisible())
                return r;
        return nullptr;
    };
    QQuickItem *oldRow = nullptr;
    QTRY_VERIFY((oldRow = rowOf("op_old")));
    mw.shot(w, "operator-conversations");
    { // one row lit: the pointer's, then the keys'
        const auto lit = [w] {
            const auto rows = litRows(w->contentItem());
            return rows.size() == 1 ? rows[0]->parentItem() : nullptr;
        };
        QTRY_VERIFY(convMenu->property("activeFocus").toBool());
        QVERIFY(settledOn(*w, oldRow));
        QTest::mouseMove(w, oldRow->mapToScene(QPointF(oldRow->width() / 2, oldRow->height() / 2)).toPoint());
        QTRY_COMPARE(lit(), oldRow);
        QTest::keyClick(w, oldRow->property("index").toInt() == 0 ? Qt::Key_Down : Qt::Key_Up);
        QTRY_VERIFY(lit() && lit() != oldRow);
    }
    tapItem(w, oldRow);
    QTRY_COMPARE(b.operatorConversationId(), QString("op_old"));
    QCOMPARE(b.operatorScope(), QString());
    QTRY_VERIFY(!b.operatorHistoryLoading());
    QTRY_VERIFY(shownTextIn(page).contains("All answers in the old one."));
    QVERIFY(!asked(mw.host, "GET", "/operator/conversations/op_old/events").isEmpty());

    // ---- Esc: an open menu first, then the page; the gate turned off leaves too ----
    QTRY_VERIFY(!convMenu->property("visible").toBool());
    pickFrom(w, "operatorMenu", "earlier");
    QTRY_VERIFY(convMenu->property("opened").toBool());
    pressEscapeOnPopup(w, convMenu);
    QTRY_VERIFY(!convMenu->property("visible").toBool());
    QCOMPARE(view(), QString("operator"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_COMPARE(view(), QString("chat"));
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    QTRY_COMPARE(view(), QString("operator"));
    b.m_server.remove("operator");
    emit b.serverChanged();
    QTRY_COMPARE(view(), QString("chat"));
    QTRY_VERIFY(!entry->isVisible());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    QVERIFY2(operatorWarnings(mw).isEmpty(), qPrintable(operatorWarnings(mw)));
}

// A server whose conversations are over every project (operator_global): no scope anywhere, the
// model and effort in the message box, the chats Operator follows with a way to stop, their
// news as rows that open the chat, a card that asks for a confirmation on Approve alone, the
// texts of a new chat's card whole, and an old project conversation that is only read.
void SwitchboardTests::operatorOverEveryProject() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_opRetryMs = 100;
    b.m_providers = {QVariantMap{{"id", "pv"}, {"name", "Local"}, {"kind", "ollama"}, {"base_url", "http://127.0.0.1:11434"}},
                     QVariantMap{{"id", "pv_s"}, {"name", "Max"}, {"kind", "claude-subscription"}}};
    b.m_models = {QVariantMap{{"id", "pv/nomic-embed"}, {"name", "nomic-embed"}, {"provider_id", "pv"}, {"tested", true}, {"caps", QVariantMap()}},
                  QVariantMap{{"id", "pv/qwen"}, {"name", "qwen"}, {"provider_id", "pv"}, {"tested", true},
                              {"caps", QVariantMap{{"tools", true}, {"efforts", QStringList{"low", "medium", "high"}}}}},
                  QVariantMap{{"id", "pv_s/opus"}, {"name", "opus"}, {"provider_id", "pv_s"}, {"tested", true}, {"caps", QVariantMap{{"tools", true}}}}};
    b.m_modelsLoaded = true;
    const QVariantList models = b.m_models, providers = b.m_providers;
    FakeOperator op;
    op.settings["model_id"] = "pv/qwen";
    op.settings["efforts"] = QJsonArray{"low", "medium", "high"};
    op.settings["effort"] = "";
    op.settings["context"] = 0;
    op.settings["context_default"] = 100000;
    op.settings["context_model"] = 262144;
    op.settings["proposable"] = QJsonArray{"send_message", "start_chat", "edit_automation", "edit_memory"};
    QJsonObject legacy = FakeOperator::conv("op_legacy", mw.pid, "Why is Demo stuck", 0, false, 5);
    legacy["read_only"] = true;
    op.convs["op_legacy"] = legacy;
    QJsonObject c = FakeOperator::conv("op_all", "", "Get both launches moving", 0, false, 100);
    auto followed = [](const QString &chat, const QString &title, const QString &project, const QString &state) {
        return QJsonObject{{"chat", chat}, {"title", title}, {"project", "pj_x"}, {"project_name", project}, {"state", state}, {"since", 1}};
    };
    c["following"] = QJsonArray{followed("h1", "Booking flow", "Harbor Lights", "working"), followed("t2", "Price import", "Tide Tables", "asks")};
    op.convs["op_all"] = c;
    mw.custom = [&op, &b, models, providers](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "GET" && r.path == "/whoami") {
            body = QJsonDocument(QJsonObject::fromVariantMap(b.m_server)).toJson(QJsonDocument::Compact);
            return true;
        }
        if (r.method == "GET" && (r.path == "/models" || r.path == "/providers")) {
            body = QJsonDocument(QJsonArray::fromVariantList(r.path == "/models" ? models : providers)).toJson(QJsonDocument::Compact);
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
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    auto *page = w->findChild<QQuickItem *>("operatorPage");
    QVERIFY(page);
    QTRY_VERIFY(page->isVisible());

    // ---- new: no scope, the model and its effort in the box ----
    QCOMPARE(b.operatorScope(), QString());
    QVERIFY(!w->findChild<QQuickItem *>("operatorScope")->isVisible());
    for (QQuickItem *s : itemsNamed(page, "composerScope"))
        QVERIFY(!s->isVisible());
    QQuickItem *chip = named(page, "modelChip");
    QVERIFY(chip && chip->isVisible());
    QVERIFY2(textsIn(chip).contains("qwen") && textsIn(chip).contains("Default"), qPrintable(textsIn(chip)));
    QVERIFY(!named(page, "operatorFollowing")->isVisible());
    mw.shot(w, "operator-global-new");
    QObject *picker = w->findChild<QObject *>("operatorModelPicker");
    QVERIFY(picker);
    QStringList offered;
    for (const QVariant &m : asVariant(picker->property("models")).toList())
        offered << m.toMap().value("id").toString();
    QCOMPARE(offered, QStringList{"pv/qwen"}); // (a Claude subscription's can't run it, nor an embedding one)
    tapItem(w, chip);
    QTRY_VERIFY(picker->property("opened").toBool());
    mw.shot(w, "operator-global-model");
    picker->setProperty("effort", "high");
    QMetaObject::invokeMethod(picker, "chooseModel", Q_ARG(QVariant, picker->property("target")));
    QTRY_COMPARE(asked(mw.host, "PUT", "/operator/settings").size(), 1);
    QCOMPARE(asked(mw.host, "PUT", "/operator/settings")[0], (QJsonObject{{"model_id", "pv/qwen"}, {"effort", "high"}}));
    QTRY_VERIFY(textsIn(chip).contains("High"));
    QTRY_VERIFY(!picker->property("visible").toBool());

    // ---- following ----
    b.openOperatorConversation("op_all");
    QTRY_VERIFY(!b.operatorHistoryLoading());
    QQuickItem *line = named(page, "operatorFollowingLine");
    QTRY_VERIFY(line && line->isVisible());
    QCOMPARE(named(page, "operatorFollowingText")->property("text").toString(), QString("Following 2 chats"));
    tapItem(w, line);
    QObject *list = w->findChild<QObject *>("operatorFollowingList");
    QTRY_VERIFY(list && list->property("opened").toBool());
    QTRY_COMPARE(itemsNamed(w->contentItem(), "operatorFollowed").size(), 2);
    const QString rows = textsIn(w->contentItem());
    QVERIFY2(rows.contains("Booking flow") && rows.contains("Tide Tables") && rows.contains("needs you"), qPrintable(rows));
    mw.shot(w, "operator-global-following");
    pointerLightsRows(w, list);
    tapItem(w, itemsNamed(w->contentItem(), "operatorUnfollow").value(1));
    QTRY_COMPARE(op.count(mw.host, "DELETE", "/operator/conversations/op_all/following/t2"), 1);
    QTRY_VERIFY(named(page, "operatorFollowingText")->property("text").toString().startsWith("Following 1 chat")); // (no translator here: "1 chats")
    QVERIFY(page->isVisible()); // (the button's click isn't the row's)
    pressEscapeOnPopup(w, list);
    QTRY_VERIFY(!list->property("visible").toBool());
    // a click on one opens it, with the keyboard in its message box
    tapItem(w, line);
    QTRY_VERIFY(list->property("opened").toBool());
    tapItem(w, itemsNamed(w->contentItem(), "operatorFollowed").value(0));
    QTRY_COMPARE(w->property("view").toString(), QString("chat"));
    QTRY_VERIFY(!list->property("visible").toBool());
    QTRY_VERIFY(w->findChild<QQuickItem *>("composerInput")->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    QTRY_VERIFY(page->isVisible());
    c = op.convs["op_all"];
    c["following_paused"] = true;
    c["updated"] = 500;
    op.putConv(c);
    QTRY_VERIFY_WITH_TIMEOUT(named(page, "operatorFollowingText")->property("text").toString().contains("paused"), 6000);

    // ---- a card Settings would confirm ----
    QJsonObject guarded = FakeOperator::proposal("pr_c", "op_all");
    guarded["confirm"] = true;
    op.putProposal(guarded);
    auto cardOf = [page](const QString &id) -> QQuickItem * {
        for (QQuickItem *i : itemsNamed(page, "operatorChange"))
            if (asVariant(i->property("proposal")).toMap().value("id").toString() == id)
                return i;
        return nullptr;
    };
    QTRY_VERIFY_WITH_TIMEOUT(cardOf("pr_c") && cardOf("pr_c")->isVisible(), 6000);
    QVERIFY(named(cardOf("pr_c"), "changeConfirm")->isVisible());
    mw.shot(w, "operator-global-confirm-card");
    QSignalSpy toast(&b, &Backend::toast);
    tapItem(w, named(cardOf("pr_c"), "changeApprove"));
    QTRY_VERIFY(b.confirmWaiting());
    QCOMPARE(b.confirmPurpose(), QString("Operator: Change Demo · machines"));
    QCOMPARE(b.confirmPath(), QString("/operator/proposals/pr_c/answer"));
    // given up: the card waits on, nothing said
    b.cancelConfirmWait();
    QTRY_VERIFY(!cardOf("pr_c")->property("busy").toBool());
    QVERIFY(cardOf("pr_c")->property("waiting").toBool());
    QCOMPARE(toast.size(), 0);
    QTRY_VERIFY(!w->findChild<QObject *>("confirmDialog") || !w->findChild<QObject *>("confirmDialog")->property("visible").toBool());
    QTest::qWait(300); // (the dialog's fade: it takes the clicks until it is gone)
    tapItem(w, named(cardOf("pr_c"), "changeApprove"));
    QTRY_VERIFY(b.confirmWaiting());
    b.confirmWithSecret("right");
    QTRY_VERIFY(!b.confirmWaiting());
    QTRY_COMPARE(named(cardOf("pr_c"), "changeState")->property("text").toString(), QString("Applied"));
    QCOMPARE(toast.size(), 0);
    QTest::qWait(300);

    // ---- a new chat's card: its fields as lines, its message whole, the chat it started ----
    QJsonObject start = FakeOperator::proposal("pr_s", "op_all", "Lets the agent push its branch to Harbor Lights' repositories");
    start["kind"] = "start_chat";
    start["title"] = "Start a chat · Fix the tide import (Harbor Lights)";
    start["changes"] = QJsonArray{QJsonObject{{"field", "title"}, {"label", "Chat"}, {"before", ""}, {"after", "Fix the tide import"}},
                                  QJsonObject{{"field", "text"}, {"label", "First message"}, {"before", ""}, {"after", "Find why the import stops.\nThen fix it."}, {"text", true}},
                                  QJsonObject{{"field", "push"}, {"label", "May push its branch"}, {"before", ""}, {"after", "yes"}}};
    start["chat"] = "h1";
    op.putProposal(start);
    QTRY_VERIFY_WITH_TIMEOUT(cardOf("pr_s") && cardOf("pr_s")->isVisible(), 6000);
    QQuickItem *sc = cardOf("pr_s");
    QCOMPARE(named(sc, "changeMessageText")->property("text").toString(), QString("Find why the import stops.\nThen fix it."));
    QVERIFY(itemsNamed(sc, "changeBefore").isEmpty());
    QVERIFY2(textsIn(sc).contains("May push its branch") && !textsIn(sc).contains("(none)"), qPrintable(textsIn(sc)));
    QVERIFY(!named(sc, "changeConfirm")->isVisible());
    QVERIFY(!named(sc, "changeOpenChat")->isVisible());
    mw.shot(w, "operator-global-start-chat");
    tapItem(w, named(sc, "changeApprove"));
    QTRY_VERIFY(named(cardOf("pr_s"), "changeOpenChat")->isVisible());

    // ---- news of a followed chat: a line that opens it ----
    op.push("op_news", "op_all", QJsonObject{{"chat", "h1"}, {"title", "Booking flow"}, {"project", mw.pid}, {"project_name", "Harbor Lights"}, {"news", "finished"}, {"held", true}});
    QTRY_VERIFY_WITH_TIMEOUT(!itemsNamed(page, "operatorNews").isEmpty(), 6000);
    QQuickItem *news = itemsNamed(page, "operatorNews").value(0);
    QCOMPARE(named(news, "operatorNewsText")->property("text").toString(),
             QString("Booking flow (Harbor Lights) finished · Operator looks at it with your next message"));
    mw.shot(w, "operator-global-news");
    tapItem(w, news);
    QTRY_COMPARE(w->property("view").toString(), QString("chat"));
    QTRY_COMPARE(b.threadId(), QString("h1"));

    // ---- an old project conversation: only read ----
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    QTRY_VERIFY(page->isVisible());
    b.openOperatorConversation("op_legacy");
    QTRY_VERIFY(!b.operatorHistoryLoading());
    QQuickItem *old = named(page, "operatorReadOnly");
    QTRY_VERIFY(old && old->isVisible());
    QVERIFY(!w->findChild<QQuickItem *>("operatorInputSend")->isVisible());
    mw.shot(w, "operator-global-read-only");
    tapItem(w, named(old, "operatorReadOnlyNew"));
    QTRY_COMPARE(b.operatorConversationId(), QString());
    QVERIFY(!old->isVisible());
    b.operatorSend("What is running?");
    QTRY_COMPARE(asked(mw.host, "POST", "/operator/conversations").size(), 1);
    QCOMPARE(asked(mw.host, "POST", "/operator/conversations")[0], (QJsonObject{{"scope", ""}}));

    // ---- Settings → Operator: effort, context, who sees it all ----
    QObject *settings = w->findChild<QObject *>("settings");
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 11));
    auto *effort = w->findChild<QQuickItem *>("operatorEffort");
    QTRY_VERIFY(effort && effort->isVisible());
    QTRY_COMPARE(effort->property("currentIndex").toInt(), 3);
    QMetaObject::invokeMethod(effort, "activated", Q_ARG(int, 1));
    QTRY_COMPARE(asked(mw.host, "PUT", "/operator/settings").size(), 2);
    QCOMPARE(asked(mw.host, "PUT", "/operator/settings")[1], (QJsonObject{{"effort", "low"}}));
    auto *context = w->findChild<QQuickItem *>("operatorContext");
    QCOMPARE(asVariant(context->property("sizes")).toList(), (QVariantList{0, 32000, 64000, 100000, 200000})); // (the model takes 262,144)
    QMetaObject::invokeMethod(context, "activated", Q_ARG(int, 4));
    QTRY_COMPARE(asked(mw.host, "PUT", "/operator/settings").size(), 3);
    QCOMPARE(asked(mw.host, "PUT", "/operator/settings")[2], (QJsonObject{{"context", 200000}}));
    QTRY_COMPARE(context->property("currentIndex").toInt(), 4);
    QVERIFY(textsIn(w->findChild<QQuickItem *>("operatorProviderNote")).isEmpty()
            || w->findChild<QQuickItem *>("operatorProviderNote")->isVisible());
    const QString note = w->findChild<QQuickItem *>("operatorProviderNote")->property("text").toString();
    QVERIFY2(note.contains("text from every project") && note.contains("Claude subscription"), qPrintable(note));
    const QString yours = textsIn(w->findChild<QQuickItem *>("operatorYours"));
    QVERIFY2(!yours.contains("Starting agents") && !yours.contains("Turning automations on"), qPrintable(yours));
    QVERIFY(textsIn(w->findChild<QQuickItem *>("operatorProposable")).contains("Editing a project's memory"));
    mw.shot(w, "operator-global-settings");
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    QVERIFY2(operatorWarnings(mw).isEmpty(), qPrintable(operatorWarnings(mw)));
}

// Settings → Operator (on/off, its model with the notice of where a remote one sends what
// it reads, the cap, what it may propose, Clear all); a model's display name in Models
// (PATCH label, only at API level 3); Ask Operator in a chat's menu; and Operator's post on
// the Dashboard (its headset, "from Operator", no link out).
void SwitchboardTests::operatorSettingsAndEntryPoints() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_opRetryMs = 100;
    b.m_providers = {QVariantMap{{"id", "pv"}, {"name", "Local"}, {"kind", "ollama"}, {"base_url", "http://127.0.0.1:11434"}},
                     QVariantMap{{"id", "pv_r"}, {"name", "Lab"}, {"kind", "openai"}, {"base_url", "https://llm.example.net:8443/v1"}}};
    b.m_models = {QVariantMap{{"id", "pv/qwen"}, {"name", "qwen"}, {"provider_id", "pv"}, {"tested", true}, {"caps", QVariantMap{{"tools", true}}}},
                  QVariantMap{{"id", "pv_r/big"}, {"name", "big-model"}, {"provider_id", "pv_r"}, {"tested", true},
                              {"caps", QVariantMap{{"tools", true}, {"label_user", "Lab big"}}}},
                  QVariantMap{{"id", "pv_r/raw"}, {"name", "raw-model"}, {"provider_id", "pv_r"}, {"tested", false}, {"caps", QVariantMap{{"tools", true}}}}};
    b.m_modelsLoaded = true;
    FakeOperator op;
    op.settings["model_id"] = "pv_r/big";
    op.settings["model_local"] = false;
    op.convs["op_old"] = FakeOperator::conv("op_old", "", "Server health", 0, false, 5);
    QList<QPair<QString, QJsonObject>> modelPatches;
    const QVariantList models = b.m_models, providers = b.m_providers; // (what a reload reads again)
    mw.custom = [&op, &modelPatches, &b, models, providers](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "GET" && r.path == "/whoami") {
            body = QJsonDocument(QJsonObject::fromVariantMap(b.m_server)).toJson(QJsonDocument::Compact);
            return true;
        }
        if (r.method == "GET" && r.path == "/feed") { // (the Dashboard's page of the feed: what the test put in)
            body = QJsonDocument(QJsonObject{{"items", QJsonArray::fromVariantList(b.m_feed)}, {"unread", int(b.m_feed.size())}})
                       .toJson(QJsonDocument::Compact);
            return true;
        }
        if (r.method == "PATCH" && r.path.startsWith("/models/")) {
            modelPatches << qMakePair(r.path, r.body);
            body = "{}";
            return true;
        }
        if (r.method == "GET" && (r.path == "/models" || r.path == "/providers")) {
            body = QJsonDocument(QJsonArray::fromVariantList(r.path == "/models" ? models : providers)).toJson(QJsonDocument::Compact);
            return true;
        }
        return op.handle(r, status, body);
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    auto shownNamed = [w](const char *n) -> QQuickItem * {
        for (QQuickItem *i : itemsNamed(w->contentItem(), n))
            if (i->isVisible())
                return i;
        return nullptr;
    };
    b.m_server = QVariantMap{{"version", "1.5.0"}, {"api", 2}, {"api_min", 1}, {"operator", true}};
    emit b.serverChanged();
    QTRY_COMPARE(b.operatorConversations().size(), 1);

    // ---- Settings → Operator ----
    QObject *settings = w->findChild<QObject *>("settings");
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 11));
    QTRY_VERIFY(settings->property("visible").toBool());
    QCOMPARE(settings->property("tab").toInt(), 11);
    QObject *pane = nullptr;
    QTRY_VERIFY((pane = w->findChild<QObject *>("operatorPane")));
    QTRY_VERIFY(pane->property("loaded").toBool());
    auto *sw = w->findChild<QQuickItem *>("operatorEnabled");
    QVERIFY(sw && sw->property("checked").toBool());
    auto *remote = w->findChild<QQuickItem *>("operatorRemote");
    QTRY_VERIFY(remote && remote->isVisible());
    QVERIFY2(textsIn(remote).contains("Operator sends what it reads (masked) to Lab · llm.example.net:8443"), qPrintable(textsIn(remote)));
    QObject *sel = w->findChild<QObject *>("operatorModel");
    QVERIFY(sel);
    QStringList offered;
    for (const QVariant &m : asVariant(sel->property("models")).toList())
        offered << m.toMap().value("id").toString();
    QCOMPARE(offered, (QStringList{"pv/qwen", "pv_r/big"})); // (tested, with tools)
    QCOMPARE(sel->property("value").toString(), QString("pv_r/big"));
    const QString kinds = textsIn(w->findChild<QQuickItem *>("operatorProposable"));
    QVERIFY2(kinds.contains("A model's display name") && kinds.contains("Which machines a project's agents run on") && kinds.contains("Shiny thing"),
             qPrintable(kinds));
    QVERIFY(textsIn(w->findChild<QQuickItem *>("operatorYours")).contains("Keys, tokens and passwords"));
    // stop/restart are proposals, so "yours only" never lists them (only messaging and starting)
    QVERIFY(textsIn(w->findChild<QQuickItem *>("operatorYours")).contains("Messaging or starting agents (it writes drafts)"));
    QVERIFY(!textsIn(w->findChild<QQuickItem *>("operatorYours")).contains("Starting agents"));
    mw.shot(w, "operator-settings");
    // a server that proposes messages (send_message): messaging is under what it may propose,
    // and only starting agents stays the user's
    op.settings["proposable"] = QJsonArray{"set_model_label", "stop_chat", "send_message"};
    QMetaObject::invokeMethod(sw, "flip");
    QTRY_COMPARE(asked(mw.host, "PUT", "/operator/settings").size(), 1);
    QCOMPARE(asked(mw.host, "PUT", "/operator/settings")[0], (QJsonObject{{"enabled", false}}));
    QTRY_VERIFY(!sw->property("checked").toBool());
    QTRY_VERIFY2(textsIn(w->findChild<QQuickItem *>("operatorProposable")).contains("Sending a message to an agent"),
                 qPrintable(textsIn(w->findChild<QQuickItem *>("operatorProposable"))));
    QVERIFY(textsIn(w->findChild<QQuickItem *>("operatorProposable")).contains("Stopping an agent"));
    {
        const QString yours = textsIn(w->findChild<QQuickItem *>("operatorYours"));
        w->resize(900, 560); // (its lines wrap: none runs past its card)
        QTest::qWait(300);
        for (const char *column : {"operatorProposable", "operatorYours"}) {
            auto *c = w->findChild<QQuickItem *>(column);
            for (QQuickItem *t : c->findChildren<QQuickItem *>())
                if (t->inherits("QQuickText"))
                    QVERIFY2(t->mapToItem(c, QPointF(t->property("contentWidth").toReal(), 0)).x() <= c->width() + 1, qPrintable(t->property("text").toString()));
            QVERIFY(c->mapToItem(c->parentItem(), QPointF(c->width(), 0)).x() <= c->parentItem()->width() + 1);
        }
        QVERIFY2(yours.contains("Starting agents") && !yours.contains("Messaging"), qPrintable(yours));
    }
    mw.shot(w, "operator-settings-messages");
    auto *cap = w->findChild<QQuickItem *>("operatorCap");
    auto *capSet = w->findChild<QQuickItem *>("operatorCapSet");
    QVERIFY(cap && capSet);
    QCOMPARE(cap->property("text").toString(), QString("2000000"));
    QVERIFY(!capSet->property("enabled").toBool()); // (nothing changed)
    cap->setProperty("text", "5000");
    QTRY_VERIFY(capSet->property("enabled").toBool());
    QMetaObject::invokeMethod(capSet, "clicked");
    QTRY_COMPARE(asked(mw.host, "PUT", "/operator/settings").size(), 2);
    QCOMPARE(asked(mw.host, "PUT", "/operator/settings")[1].keys(), QStringList{"daily_cap"});
    QCOMPARE(asked(mw.host, "PUT", "/operator/settings")[1].value("daily_cap").toInt(), 5000);
    auto *clear = w->findChild<QQuickItem *>("operatorClear");
    QVERIFY(clear && clear->property("enabled").toBool());
    QMetaObject::invokeMethod(clear, "confirmed");
    QTRY_COMPARE(asked(mw.host, "DELETE", "/operator/conversations").size(), 1);
    QTRY_VERIFY(b.operatorConversations().isEmpty());
    QMetaObject::invokeMethod(settings, "close");
    QTRY_VERIFY(!settings->property("visible").toBool());

    // ---- a chat's menu: Ask Operator about this chat ----
    auto *ov = w->findChild<QQuickItem *>("chatOverflow");
    QVERIFY(ov);
    tapItem(w, ov);
    QObject *menu = w->findChild<QObject *>("overflowMenu");
    QTRY_VERIFY(menu->property("visible").toBool());
    QQuickItem *ask = nullptr;
    QTRY_VERIFY((ask = shownNamed("ovOperator")));
    QCOMPARE(ask->property("label").toString(), QString("Ask Operator about this chat"));
    tapItem(w, ask);
    QTRY_COMPARE(asked(mw.host, "POST", "/operator/conversations").size(), 1);
    QCOMPARE(asked(mw.host, "POST", "/operator/conversations")[0], (QJsonObject{{"scope", mw.pid}, {"chat", "main"}}));
    QTRY_COMPARE(w->property("view").toString(), QString("operator"));
    QTRY_COMPARE(b.operatorConversationId(), QString("op_new1"));
    QCOMPARE(b.operatorAbout(), QString("main"));
    QTRY_VERIFY(!b.operatorHistoryLoading());
    // without the gate: no row
    b.m_server.remove("operator");
    emit b.serverChanged();
    QTRY_COMPARE(w->property("view").toString(), QString("chat"));
    tapItem(w, ov);
    QTRY_VERIFY(menu->property("visible").toBool());
    QTest::qWait(200);
    QVERIFY(!shownNamed("ovOperator"));
    QMetaObject::invokeMethod(menu, "close");
    QTRY_VERIFY(!menu->property("visible").toBool());

    // ---- the Dashboard: Operator's post ----
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    b.m_feed = {QVariantMap{{"id", "fi_op"}, {"project_id", mw.pid}, {"from", "operator"}, {"source", "Operator"}, {"kind", "note"},
                            {"severity", "info"}, {"title", "Weekly cost"}, {"body", "Spent [a lot](https://example.com/cost)."},
                            {"labels", QVariantList{}}, {"read", false}, {"pinned", false}, {"dismissed", false}, {"rev", 1},
                            {"created", now}, {"updated", now}, {"url", "https://example.com/x"}}};
    b.m_feedLoaded = true;
    b.m_server.insert("feed", true);
    emit b.serverChanged();
    emit b.feedChanged();
    w->setProperty("view", "dashboard");
    QQuickItem *icon = nullptr;
    QTRY_VERIFY((icon = shownNamed("feedIcon")));
    QCOMPARE(icon->property("name").toString(), QString("headset"));
    auto *dash = w->findChild<QQuickItem *>("dashboardPage");
    QVERIFY(dash);
    const QString dt = shownTextIn(dash);
    QVERIFY2(dt.contains("from Operator") && dt.contains("Weekly cost"), qPrintable(dt));
    QVERIFY2(dt.contains("Spent a lot (https://example.com/cost)."), qPrintable(dt));
    QVERIFY(!dt.contains("Open the link"));
    mw.shot(w, "dashboard-operator-post");

    // ---- Models: a model's display name ----
    // (last: a saved model reloads everything; the mock answers /whoami as it stands)
    // A server with Operator takes a model's display name (they came at the same level).
    w->resize(1320, 860); // (the price editor's five columns want the room the modal gave it)
    b.m_server.insert("operator", true);
    emit b.serverChanged();
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 0));
    QTRY_VERIFY(settings->property("visible").toBool());
    QTRY_COMPARE(settings->property("tab").toInt(), 0);
    QObject *mp = nullptr;
    for (QObject *o : w->findChildren<QObject *>())
        if (o->property("priceFor").isValid())
            mp = o;
    QVERIFY(mp);
    QTRY_VERIFY(mp->property("active").toBool());
    QVERIFY(mp->property("labelsSupported").toBool());
    QMetaObject::invokeMethod(mp, "editPrices", Q_ARG(QVariant, models[1]));
    QQuickItem *nameField = nullptr;
    QTRY_VERIFY((nameField = shownNamed("modelDisplayName")));
    QCOMPARE(nameField->property("text").toString(), QString("Lab big"));
    tapItem(w, nameField);
    QTRY_VERIFY(nameField->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier);
    mw.type(w, "Big one");
    QCOMPARE(nameField->property("text").toString(), QString("Big one"));
    mw.shot(w, "models-display-name");
    tapItem(w, shownNamed("priceSave"));
    QTRY_COMPARE(modelPatches.size(), 1);
    QCOMPARE(modelPatches[0].first, QString("/models/pv_r/big"));
    QCOMPARE(modelPatches[0].second.value("label").toString(), QString("Big one"));
    QVERIFY(modelPatches[0].second.contains("price_in"));
    // unchanged: no label sent
    QTRY_COMPARE(mp->property("priceFor").toString(), QString());
    QMetaObject::invokeMethod(mp, "editPrices", Q_ARG(QVariant, models[1]));
    QTRY_VERIFY(shownNamed("priceSave"));
    tapItem(w, shownNamed("priceSave"));
    QTRY_COMPARE(modelPatches.size(), 2);
    QVERIFY(!modelPatches[1].second.contains("label"));
    // an older server (no Operator): no field, no label
    QTRY_COMPARE(mp->property("priceFor").toString(), QString());
    b.m_server.remove("operator");
    emit b.serverChanged();
    QTRY_VERIFY(!mp->property("labelsSupported").toBool());
    QMetaObject::invokeMethod(mp, "editPrices", Q_ARG(QVariant, models[0]));
    QTRY_VERIFY(shownNamed("priceSave"));
    QVERIFY(!shownNamed("modelDisplayName"));
    tapItem(w, shownNamed("priceSave"));
    QTRY_COMPARE(modelPatches.size(), 3);
    QVERIFY(!modelPatches[2].second.contains("label"));
    QMetaObject::invokeMethod(settings, "close");
    QTRY_VERIFY(!settings->property("visible").toBool());

    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    QVERIFY2(operatorWarnings(mw).isEmpty(), qPrintable(operatorWarnings(mw)));
}

// The page's other paths: the scope menu, a refused send (the daily cap) giving its text
// back, New conversation, a conversation deleted from the list and the open one deleted
// elsewhere; Deny, and a change that went stale or failed; the blocker's Open Settings; no
// @ or / pickers in its composer; a draft into the chat already open, and a chat link.
void SwitchboardTests::operatorConversationsAndStates() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_opRetryMs = 100;
    for (const char *id : {"tdraft01", "tother01"})
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "coder"},
                                           {"title", QString("Agent ") + id}, {"status", "idle"}, {"created", 1}, {"branch", "sb/y"}});
    b.rebuildTree();
    FakeOperator op;
    op.convs["op_old"] = FakeOperator::conv("op_old", "", "Server health", 0, false, 5);
    op.convs["op_two"] = FakeOperator::conv("op_two", mw.pid, "Demo stuck", 0, false, 6);
    bool capReached = false;
    mw.custom = [&op, &capReached](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (capReached && r.method == "POST" && r.path.endsWith("/messages")) {
            status = 429;
            body = "{\"error\":\"The daily token cap is reached\"}"; // (no raw string with a quote mark in the class: moc misreads it)
            return true;
        }
        return op.handle(r, status, body);
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    auto view = [w] { return w->property("view").toString(); };
    auto rowOf = [w](const QString &id) -> QQuickItem * {
        for (QQuickItem *r : itemsNamed(w->contentItem(), "pickRow"))
            if (r->property("rowId").toString() == id && r->isVisible())
                return r;
        return nullptr;
    };
    QSignalSpy toasts(&b, &Backend::toast);
    b.m_server = QVariantMap{{"version", "1.5.0"}, {"api", 2}, {"api_min", 1}, {"operator", true}};
    emit b.serverChanged();
    QTRY_COMPARE(b.operatorConversations().size(), 2);
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    QTRY_COMPARE(view(), QString("operator"));
    auto *page = w->findChild<QQuickItem *>("operatorPage");
    QTRY_VERIFY(page->isVisible());
    QCOMPARE(b.operatorScope(), mw.pid);

    // ---- the scope menu: the server ----
    auto *scopeChip = w->findChild<QQuickItem *>("operatorScope");
    tapItem(w, scopeChip);
    QObject *scopeMenu = w->findChild<QObject *>("operatorScopeMenu");
    QTRY_VERIFY(scopeMenu->property("opened").toBool());
    QQuickItem *serverRow = nullptr;
    QTRY_VERIFY((serverRow = rowOf("")));
    QVERIFY(rowOf(mw.pid) && rowOf("pj_two"));
    mw.shot(w, "operator-scope-menu");
    tapItem(w, serverRow);
    QTRY_COMPARE(b.operatorScope(), QString());
    QCOMPARE(scopeChip->property("text").toString(), QString("Server"));
    QTRY_VERIFY(!scopeMenu->property("visible").toBool());

    // ---- no project's pickers in its composer ----
    auto *input = w->findChild<QQuickItem *>("operatorInput");
    QVERIFY(input);
    tapItem(w, input);
    QTRY_VERIFY(input->hasActiveFocus());
    mw.type(w, "/@");
    QTest::qWait(200);
    QVERIFY(itemsNamed(page, "skillPicker").isEmpty());
    QVERIFY(itemsNamed(w->contentItem(), "mentionPanel").isEmpty() || !itemsNamed(w->contentItem(), "mentionPanel").value(0)->isVisible());
    input->setProperty("text", "");

    // ---- a refused send: said, and its text back ----
    capReached = true;
    mw.type(w, "How much today");
    tapItem(w, w->findChild<QQuickItem *>("operatorInputSend"));
    QTRY_COMPARE(asked(mw.host, "POST", "/operator/conversations").size(), 1);
    QCOMPARE(asked(mw.host, "POST", "/operator/conversations")[0], (QJsonObject{{"scope", ""}}));
    QTRY_COMPARE(asked(mw.host, "POST", "/operator/conversations/op_new1/messages").size(), 1);
    QTRY_COMPARE(input->property("text").toString(), QString("How much today"));
    QVERIFY(!toasts.isEmpty() && toasts.last()[0].toString().contains("daily token cap"));
    capReached = false;
    input->setProperty("text", "");

    // ---- New conversation; one deleted from the list ----
    QCOMPARE(b.operatorConversationId(), QString("op_new1"));
    pickFrom(w, "operatorMenu", "new");
    QTRY_COMPARE(b.operatorConversationId(), QString());
    QCOMPARE(b.operatorScope(), QString()); // (in the same scope)
    QTRY_VERIFY(w->findChild<QQuickItem *>("operatorEmpty")->isVisible());
    pickFrom(w, "operatorMenu", "earlier");
    QObject *convMenu = w->findChild<QObject *>("operatorConversationMenu");
    QTRY_VERIFY(convMenu->property("opened").toBool());
    QQuickItem *twoRow = nullptr;
    QTRY_VERIFY((twoRow = rowOf("op_two")));
    QQuickItem *del = named(twoRow, "deleteConversation");
    QVERIFY(del);
    QMetaObject::invokeMethod(del, "confirmed");
    QTRY_COMPARE(asked(mw.host, "DELETE", "/operator/conversations/op_two").size(), 1);
    auto listed = [&b](const QString &id) {
        const QVariantList list = b.operatorConversations();
        return std::any_of(list.cbegin(), list.cend(), [&id](const QVariant &c) { return c.toMap().value("id").toString() == id; });
    };
    QTRY_VERIFY(!listed("op_two"));
    QMetaObject::invokeMethod(convMenu, "close");
    QTRY_VERIFY(!convMenu->property("visible").toBool());

    // ---- the open one deleted elsewhere: the page starts a new one ----
    b.openOperatorConversation("op_old");
    QTRY_VERIFY(!b.operatorHistoryLoading());
    QCOMPARE(b.operatorConversationId(), QString("op_old"));
    op.convs.remove("op_old");
    op.push("op_conversation_deleted", "", QJsonObject{{"id", "op_old"}});
    QTRY_COMPARE_WITH_TIMEOUT(b.operatorConversationId(), QString(), 6000);
    QTRY_VERIFY(w->findChild<QQuickItem *>("operatorEmpty")->isVisible());

    // ---- Deny; a change gone stale, one that failed ----
    b.operatorSend("Check the machines");
    QTRY_COMPARE(b.operatorConversationId(), QString("op_new2"));
    op.putProposal(FakeOperator::proposal("pr_d", "op_new2"));
    op.putConv(FakeOperator::conv("op_new2", "", "Machines", 1, false, 3000));
    QQuickItem *elsewhere = w->findChild<QQuickItem *>("operatorElsewhere");
    QTRY_COMPARE(b.operatorWaiting(), 1);
    QVERIFY(!elsewhere->isVisible()); // (it's the open one)
    b.newOperatorConversation({});
    QTRY_VERIFY(elsewhere->isVisible());
    QVERIFY(textsIn(elsewhere).contains("1 change waits for your answer in “Machines”"));
    mw.shot(w, "operator-elsewhere");
    tapItem(w, w->findChild<QQuickItem *>("operatorElsewhereOpen"));
    QTRY_COMPARE(b.operatorConversationId(), QString("op_new2"));
    QTRY_VERIFY(!b.operatorHistoryLoading());
    QJsonObject stale = FakeOperator::proposal("pr_s", "op_new2");
    stale["state"] = "stale";
    op.putProposal(stale);
    QJsonObject failed = FakeOperator::proposal("pr_f", "op_new2");
    failed["state"] = "failed";
    failed["error"] = "The machine refused the change";
    op.putProposal(failed);
    auto cardOf = [page](const QString &id) -> QQuickItem * {
        for (QQuickItem *c : itemsNamed(page, "operatorChange"))
            if (asVariant(c->property("proposal")).toMap().value("id").toString() == id)
                return c;
        return nullptr;
    };
    QTRY_VERIFY_WITH_TIMEOUT(cardOf("pr_d") && cardOf("pr_s") && cardOf("pr_f"), 6000);
    QTRY_COMPARE(named(cardOf("pr_s"), "changeState")->property("text").toString(), QString("Not applied: something changed since"));
    QCOMPARE(named(cardOf("pr_f"), "changeState")->property("text").toString(), QString("Failed"));
    QVERIFY2(textsIn(cardOf("pr_f")).contains("The machine refused the change"), qPrintable(textsIn(cardOf("pr_f"))));
    QVERIFY(!named(cardOf("pr_s"), "changeApprove")->isVisible());
    QQuickItem *deny = named(cardOf("pr_d"), "changeDeny");
    QTRY_VERIFY(deny->isVisible());
    // (the list ends on the failed card: Deny is pressed by its signal, wherever it shows)
    QMetaObject::invokeMethod(deny, "clicked");
    QTRY_COMPARE(asked(mw.host, "POST", "/operator/proposals/pr_d/answer").size(), 1);
    QCOMPARE(asked(mw.host, "POST", "/operator/proposals/pr_d/answer")[0], (QJsonObject{{"answer", "deny"}}));
    QTRY_COMPARE(named(cardOf("pr_d"), "changeState")->property("text").toString(), QString("Denied"));
    mw.shot(w, "operator-states");

    // ---- off: the blocker, and its way to Settings → Operator ----
    op.settings["enabled"] = false;
    op.push("op_settings", "", op.settings);
    auto *blocked = w->findChild<QQuickItem *>("operatorBlocked");
    QVERIFY(blocked);
    QTRY_VERIFY_WITH_TIMEOUT(blocked->isVisible(), 6000);
    QVERIFY(textsIn(blocked).contains("Operator is off"));
    mw.shot(w, "operator-blocked");
    tapItem(w, w->findChild<QQuickItem *>("operatorBlockedOpen"));
    QObject *settings = w->findChild<QObject *>("settings");
    QTRY_VERIFY(settings->property("visible").toBool());
    QCOMPARE(settings->property("tab").toInt(), 11);
    QMetaObject::invokeMethod(settings, "close");
    QTRY_VERIFY(!settings->property("visible").toBool());

    // ---- a draft into the chat already open; a chat link ----
    b.selectThread("tdraft01");
    QTRY_COMPARE(view(), QString("chat"));
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    QTRY_COMPARE(view(), QString("operator"));
    QVERIFY(b.openDeepLink("switchboard:draft/tdraft01?text=Second+try"));
    QTRY_COMPARE(view(), QString("chat"));
    QObject *chatInput = w->findChild<QQuickItem *>("chatPane")->property("composer").value<QObject *>();
    QTRY_COMPARE(chatInput->property("text").toString(), QString("Second try"));
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    QTRY_COMPARE(view(), QString("operator"));
    QVERIFY(b.openDeepLink("switchboard:chat/tother01"));
    QTRY_COMPARE(view(), QString("chat"));
    QCOMPARE(b.threadId(), QString("tother01"));
    for (const auto &r : mw.host.log)
        QVERIFY2(!(r.method == "POST" && (r.path.contains("tdraft01") || r.path.contains("tother01"))), qPrintable(r.path));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    QVERIFY2(operatorWarnings(mw).isEmpty(), qPrintable(operatorWarnings(mw)));
}

// Files in Operator's box: a new conversation is made with the first one, a removed one leaves
// the server, one never sent takes its conversation with it, a refused message gives them back.
void SwitchboardTests::operatorFilesInTheWindow() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_opRetryMs = 100;
    FakeOperator op;
    op.settings["model_local"] = false;
    op.convs["op_old"] = FakeOperator::conv("op_old", "", "Server health", 0, false, 5);
    QByteArray png;
    mw.custom = [&op, &png](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "GET" && r.path.startsWith("/blobs/")) {
            body = png;
            return true;
        }
        return op.handle(r, status, body);
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    QVariantMap server{{"version", "1.20.0"}, {"api", 4}, {"api_min", 1}, {"operator", true}, {"operator_global", true}};
    b.m_server = server;
    emit b.serverChanged();
    QTRY_COMPARE(b.operatorConversations().size(), 1);
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    auto *page = w->findChild<QQuickItem *>("operatorPage");
    QTRY_VERIFY(page && page->isVisible());
    QObject *input = page->property("composer").value<QObject *>();
    auto *box = page->findChild<QQuickItem *>("operatorComposer");
    QVERIFY(input && box);
    QObject *strip = box->property("strip").value<QObject *>();
    QVERIFY(strip);

    QTemporaryDir dir;
    QImage img(320, 200, QImage::Format_RGB32);
    img.fill(QColor("#33bb77"));
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    auto file = [&dir, &png](const QString &name) {
        QFile f(dir.path() + "/" + name);
        if (!f.open(QIODevice::WriteOnly))
            return QString();
        f.write(name.endsWith(".png") ? png : QByteArray("hello"));
        return QUrl::fromLocalFile(f.fileName()).toString();
    };
    auto add = [box](const QStringList &urls) { QMetaObject::invokeMethod(box, "addFiles", Q_ARG(QVariant, QVariant(urls))); };
    auto count = [strip] { return strip->property("count").toInt(); };
    auto uploaded = [&](int n) { return count() == n && strip->property("uploading").toInt() == 0 && strip->property("failed").toInt() == 0; };
    const QString convs = "/operator/conversations";

    // ---- a server without files: none taken ----
    add({file("notes.txt")});
    QCOMPARE(count(), 0);
    server["operator_files"] = true;
    b.m_server = server;
    emit b.serverChanged();

    // ---- the first file makes the conversation; Earlier conversations doesn't list it ----
    QCOMPARE(b.operatorConversationId(), QString());
    input->setProperty("text", "Pass these on");
    add({file("notes.txt"), file("shot.png"), file("logs.zip")});
    QCOMPARE(count(), 3);
    QTRY_VERIFY(uploaded(3));
    QCOMPARE(op.count(mw.host, "POST", convs + "/op_new1/attachments"), 3);
    QCOMPARE(asked(mw.host, "POST", convs).size(), 1);
    QCOMPARE(b.operatorConversationId(), QString("op_new1"));
    QCOMPARE(b.operatorConversations().size(), 1);
    QCOMPARE(input->property("text").toString(), QString("Pass these on"));
    QQuickItem *notes = named(page, "operatorFileNotes");
    QTRY_VERIFY(notes && notes->isVisible());
    QVERIFY2(textsIn(notes).contains("goes to") && textsIn(notes).contains("logs.zip: Operator can't open this file"), qPrintable(textsIn(notes)));
    mw.shot(w, "operator-files-waiting");

    // ---- one removed goes from the server; the last one takes the conversation ----
    auto removeFirst = [&] {
        QObject *files = strip->property("files").value<QObject *>();
        QJSValue row;
        QMetaObject::invokeMethod(files, "get", Q_RETURN_ARG(QJSValue, row), Q_ARG(int, 0));
        QMetaObject::invokeMethod(strip, "remove", Q_ARG(QVariant, row.property("uid").toInt()));
    };
    removeFirst();
    QTRY_COMPARE(op.count(mw.host, "DELETE", convs + "/op_new1/attachments/"), 1);
    removeFirst();
    removeFirst();
    QTRY_VERIFY(!op.convs.contains("op_new1"));
    QCOMPARE(b.operatorConversationId(), QString());
    QCOMPARE(input->property("text").toString(), QString("Pass these on"));

    // ---- left without sending: gone too ----
    add({file("notes.txt")});
    QTRY_VERIFY(uploaded(1));
    QCOMPARE(b.operatorConversationId(), QString("op_new2"));
    b.openOperatorConversation("op_old");
    QTRY_VERIFY(!op.convs.contains("op_new2"));
    QCOMPARE(count(), 0);
    b.newOperatorConversation({});
    QCOMPARE(count(), 0);

    // ---- left while the conversation is still being made ----
    add({file("notes.txt")});
    b.openOperatorConversation("op_old");
    QTRY_VERIFY(op.made == 3 && !op.convs.contains("op_new3"));
    QCOMPARE(b.operatorConversationId(), QString("op_old"));
    b.newOperatorConversation({});

    // ---- Enter while they upload sends once they're there; refused, they come back ----
    op.messageStatus = 429;
    input->setProperty("text", "Read these");
    add({file("notes.txt"), file("shot.png")});
    QMetaObject::invokeMethod(box, "send", Q_ARG(QVariant, false));
    QTRY_COMPARE(asked(mw.host, "POST", convs + "/op_new4/messages").size(), 1);
    QTRY_VERIFY(uploaded(2));
    QCOMPARE(input->property("text").toString(), QString("Read these"));
    op.messageStatus = 200;

    // ---- files alone: sent, shown in the transcript, and still there when opened again ----
    input->setProperty("text", "");
    QMetaObject::invokeMethod(box, "send", Q_ARG(QVariant, false));
    QTRY_COMPARE(asked(mw.host, "POST", convs + "/op_new4/messages").size(), 2);
    const QJsonObject sent = asked(mw.host, "POST", convs + "/op_new4/messages")[1];
    QCOMPARE(sent["text"].toString(), QString());
    QCOMPARE(sent["attachments"].toArray().size(), 2);
    QCOMPARE(sent["attachments"][0].toObject().keys(), (QStringList{"name", "sha"}));
    QCOMPARE(count(), 0);
    auto shown = [&b] { return b.m_opChat.items().isEmpty() ? 0 : b.m_opChat.items().first().meta.value("attachments").toList().size(); };
    QTRY_COMPARE_WITH_TIMEOUT(shown(), 2, 6000);
    b.openOperatorConversation("op_old");
    QVERIFY(op.convs.contains("op_new4"));
    b.openOperatorConversation("op_new4");
    QTRY_COMPARE(shown(), 2);
    mw.shot(w, "operator-files-sent");

    // ---- each conversation keeps its own waiting files ----
    add({file("notes.txt")});
    QTRY_VERIFY(uploaded(1));
    b.openOperatorConversation("op_old");
    QCOMPARE(count(), 0);
    b.openOperatorConversation("op_new4");
    QCOMPARE(count(), 1);
    b.deleteOperatorConversation("op_new4");
    QTRY_COMPARE(b.operatorConversationId(), QString());
    QCOMPARE(count(), 0);

    // ---- every one deleted elsewhere: the files waiting in one that isn't open go too ----
    b.openOperatorConversation("op_old");
    add({file("notes.txt")});
    QTRY_VERIFY(uploaded(1));
    b.newOperatorConversation({});
    QSignalSpy dropped(&b, &Backend::operatorFilesDropped);
    op.convs.clear();
    op.push("op_conversation_deleted", "", QJsonObject{{"id", "*"}});
    QTRY_VERIFY(std::any_of(dropped.cbegin(), dropped.cend(), [](const QVariantList &a) { return a[0] == "op_old"; }));
    QVERIFY2(mw.warnings.isEmpty(), qPrintable(mw.warnings.join("\n")));
}

// A conversation an earlier run made for files and never sent to is deleted at the next start;
// one that was sent to since stays.
void SwitchboardTests::operatorUnsentConversationGoesAtTheNextStart() {
    for (const QString &title : {QString(), QString("notes.txt")}) {
        MockGitHost host;
        FakeOperator op;
        op.convs["op_left"] = FakeOperator::conv("op_left", "", title, 0, false, 10);
        host.custom = [&op](const MockGitHost::Req &r, int &status, QByteArray &body) {
            if (!op.handle(r, status, body))
                body = "[]";
            return true;
        };
        QSettings().setValue("operator/draft", "op_left");
        Backend b(host.url());
        b.m_connected = true;
        b.m_server = QVariantMap{{"version", "1.20.0"}, {"api", 4}, {"api_min", 1}, {"operator", true}, {"operator_global", true}, {"operator_files", true}};
        emit b.serverChanged();
        QTRY_VERIFY(!QSettings().contains("operator/draft"));
        if (title.isEmpty())
            QTRY_VERIFY(!op.convs.contains("op_left"));
        else // (the delete would have gone out with the snapshot, before the record went)
            QCOMPARE(op.count(host, "DELETE", "/operator/conversations/op_left"), 0);
    }
}
