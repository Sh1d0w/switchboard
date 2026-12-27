#include "switchboard_tests.h"

void SwitchboardTests::toolProgressUpdatesInPlace() {
    ChatModel m;
    m.setTidy(false); // the debug view: one row per call
    m.apply(ev(0, "tool_progress", {{"id", "c1"}, {"title", "bash"}, {"status", "in_progress"}}));
    m.apply(ev(9, "tool_call", {{"id", "c1"}, {"title", "go test"}, {"status", "completed"}, {"output", "ok"}}));
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.items()[0].status, QString("completed"));
    QCOMPARE(m.items()[0].detail, QString("ok"));
}

// Tidy view: a run of tool calls and thoughts is one row; text ends it.
void SwitchboardTests::stepsFoldIntoOneWorkRow() {
    ChatModel m;
    m.apply(ev(0, "reasoning_delta", {{"message_id", "r1"}, {"text", "hmm"}}));
    m.apply(ev(1, "reasoning", {{"message_id", "r1"}, {"text", "hmm."}}));
    m.apply(ev(0, "tool_progress", {{"id", "c1"}, {"kind", "read"}, {"title", "src/ChatPane.qml"}, {"status", "in_progress"}}));
    m.apply(ev(2, "tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "src/ChatPane.qml"}, {"status", "completed"}, {"output", "…"}}));
    m.apply(ev(0, "tool_progress", {{"id", "c2"}, {"kind", "search"}, {"title", "PutBlob"}, {"status", "in_progress"}}));
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.items()[0].kind, QString("work"));
    QVERIFY(m.tailWorking());
    QCOMPARE(m.items()[0].meta.value("steps").toInt(), 2);
    QCOMPARE(m.items()[0].meta.value("read").toInt(), 1);
    QCOMPARE(m.items()[0].meta.value("search").toInt(), 1);
    QCOMPARE(m.items()[0].meta.value("stage").toString(), ChatModel::stage("search", "PutBlob"));
    QCOMPARE(m.items()[0].meta.value("subject").toString(), QString("PutBlob"));
    QVERIFY(m.items()[0].text.isEmpty()); // thoughts aren't kept
    m.apply(ev(3, "tool_call", {{"id", "c2"}, {"kind", "search"}, {"title", "PutBlob"}, {"status", "completed"}}));
    QCOMPARE(m.items()[0].meta.value("steps").toInt(), 2); // an update is not a new step
    m.apply(ev(4, "assistant_text", {{"message_id", "a1"}, {"text", "Found it."}}));
    QVERIFY(!m.tailWorking()); // text ends the run…
    QCOMPARE(m.rowCount(), 2);
    m.apply(ev(0, "tool_progress", {{"id", "c3"}, {"kind", "execute"}, {"title", "go test ./..."}, {"status", "in_progress"}}));
    // …and when more steps follow it, it was narration: it joins the run, which goes on
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.items()[0].kind, QString("work"));
    QVERIFY(m.tailWorking());
    QCOMPARE(m.items()[0].meta.value("caption").toString(), QString("Found it."));
    QCOMPARE(m.items()[0].meta.value("steps").toInt(), 3);
    m.endStreaming();
    QCOMPARE(m.items()[0].status, QString("done"));
    QVERIFY(!m.tailWorking());
    // the same steps and text with a user's message between: the text is the answer
    ChatModel two;
    two.apply(ev(1, "tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "a"}, {"status", "completed"}}));
    two.apply(ev(2, "assistant_text", {{"message_id", "a1"}, {"text", "Found it."}}));
    two.apply(ev(3, "user_message", {{"text", "and b?"}}));
    two.apply(ev(4, "tool_call", {{"id", "c2"}, {"kind", "read"}, {"title", "b"}, {"status", "completed"}}));
    QCOMPARE(two.rowCount(), 4);
    QCOMPARE(two.items()[1].kind, QString("assistant"));
}

// A small model's turn: the lines it writes before its tool calls fold into one work row
// (the newest as its caption, all of them in order between the steps when opened); the line
// right before its report stays; its report is a card, and the short line after it a dim
// line under the card. Live and replayed alike; the debug view shows every text as before.
void SwitchboardTests::narrationFoldsIntoTheWorkRow() {
    ChatModel history;
    history.load(narratedTurn());
    history.endStreaming();
    const QStringList shape = narrationShape(history);
    QCOMPARE(shape.size(), 4);
    QVERIFY2(shape[0].startsWith("agent | task | Add an `abs_`"), qPrintable(shape[0]));
    QCOMPARE(shape[1], QString("work | done |  | 8 | 4 | All 6 tests pass including test_abs. Let me verify my diff touches only abs_ (nothing related to neg), then commit. | "
                               "Reading/calc.py > Reading/test_calc.py > "
                               "note:Repo is clear: `calc.py` with simple functions, `test_calc.py` with pytest tests. I'll extend both. > "
                               "Editing/calc.py > "
                               "note:Now the test. I'll extend the existing `test_calc.py` following its conventions. > "
                               "Editing/test_calc.py > Running/pip install pytest > "
                               "note:pytest installed. Running the tests now. > Running/pytest -q > "
                               "note:All 6 tests pass including `test_abs`. Let me verify my diff touches only abs_ (nothing related to neg), then commit. > "
                               "Running/git diff --stat > Running/git commit -am \"Add abs_\""));
    QCOMPARE(shape[2], QString("assistant |  | Tree is clean, tests pass. Reporting now. |  |  |  | ")); // (right before the report)
    QVERIFY2(shape[3].startsWith("agent | report | Added `abs_(x)` to `calc.py`") && // (its own report: a card)
                 shape[3].endsWith("committed on `sb/th_h` |  |  |  |  | said:Task complete — reported to the orchestrator."),
             qPrintable(shape[3]));

    ChatModel live;
    applyLive(live, narratedTurn());
    QCOMPARE(narrationShape(live), shape);
    QVERIFY(!live.tailWorking());

    // load then live: the turn's first half from history, the rest as it streams
    const QVariantList all = narratedTurn();
    ChatModel both;
    both.load(all.mid(0, 8)); // (up to "Now the test.", its place still undecided)
    applyLive(both, all.mid(8));
    QCOMPARE(narrationShape(both), shape);

    // the debug view: every text a message, as before
    ChatModel debug;
    debug.setTidy(false);
    debug.load(narratedTurn());
    int texts = 0;
    for (const auto &it : debug.items()) {
        texts += it.kind == "assistant";
        QVERIFY(!it.meta.contains("notes"));
    }
    QCOMPARE(texts, 6);
}

// Live, the line is a message while it streams and until the next step's progress; then it
// joins the work row (the row before it opens again) and its message row goes, and the
// step's stored call confirms that. A step's later title updates its line in the log. (The
// runner stores the text before any update of a call: assistant_text, then tool_progress.)
void SwitchboardTests::narrationFoldsLiveWhenTheStepArrives() {
    ChatModel m;
    m.apply(ev(1, "user_message", {{"text", "go"}}));
    m.apply(ev(0, "tool_progress", {{"id", "c1"}, {"kind", "read"}, {"title", "read"}, {"status", "in_progress"}}));
    m.apply(ev(2, "tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "a.go"}, {"status", "completed"}}));
    m.apply(ev(0, "assistant_delta", {{"message_id", "m1"}, {"text", "Reading the "}}));
    m.apply(ev(0, "assistant_delta", {{"message_id", "m1"}, {"text", "tests next."}}));
    QCOMPARE(m.rowCount(), 3);
    QCOMPARE(m.items()[2].kind, QString("assistant"));
    QVERIFY(m.items()[2].streaming);
    QCOMPARE(m.items()[1].status, QString("done")); // (text ended the run, for now)
    m.apply(ev(3, "assistant_text", {{"message_id", "m1"}, {"text", "Reading the tests next."}}));
    QSignalSpy removed(&m, &QAbstractItemModel::rowsRemoved);
    m.apply(ev(0, "tool_progress", {{"id", "c2"}, {"kind", "read"}, {"title", "read"}, {"status", "in_progress"}}));
    QCOMPARE(removed.count(), 1); // (the text: its step joins the row before it)
    QCOMPARE(m.rowCount(), 2);
    QCOMPARE(m.items()[1].kind, QString("work"));
    QVERIFY(m.items()[1].status.isEmpty()); // open again
    QVERIFY(m.tailWorking());
    QCOMPARE(m.items()[1].meta.value("caption").toString(), QString("Reading the tests next."));
    m.apply(ev(4, "tool_call", {{"id", "c2"}, {"kind", "read"}, {"title", "a_test.go"}, {"status", "completed"}}));
    QCOMPARE(m.rowCount(), 2);
    const QVariantList log = m.items()[1].meta.value("log").toList();
    QCOMPARE(log.size(), 3);
    QCOMPARE(log[2].toMap().value("subject").toString(), QString("a_test.go"));
    // a later text with the same message id is a new row (the folded one isn't found by it)
    m.apply(ev(5, "assistant_text", {{"message_id", "m1"}, {"text", "Both read."}}));
    QCOMPARE(m.rowCount(), 3);
    QCOMPARE(m.items()[2].text, QString("Both read."));
    QCOMPARE(m.items()[1].meta.value("caption").toString(), QString("Reading the tests next."));
    // the turn's first text, with no run before it: its row becomes the work row in place
    ChatModel first;
    first.apply(ev(1, "user_message", {{"text", "go"}}));
    first.apply(ev(2, "assistant_text", {{"message_id", "m1"}, {"text", "Looking around first."}}));
    QSignalSpy changed(&first, &QAbstractItemModel::dataChanged);
    first.apply(ev(3, "tool_call", {{"id", "c1"}, {"kind", "search"}, {"title", "grep x"}, {"status", "completed"}}));
    QCOMPARE(first.rowCount(), 2);
    QCOMPARE(first.items()[1].kind, QString("work"));
    QCOMPARE(first.items()[1].meta.value("notes").toInt(), 1);
    QCOMPARE(first.items()[1].meta.value("steps").toInt(), 1);
    QCOMPARE(first.rowOf(2), 1); // (the row the text made)
    QVERIFY(changed.count() > 0);
}

// What stays a message: the turn's answer, a long or structured text, and a text right
// before a question, the chat's own report, a new agent or another card (in live order and
// stored order: the card's call comes before its row live, after it stored).
void SwitchboardTests::narrationKeepsWhatMatters() {
    // rule 1, case by case: the client contract's "Narration" has this same table
    static const struct { const char *text; bool narration; } cases1[] = {
        {"pytest installed. Running the tests now.", true},
        {"Now `calc.py`: **two** functions.\nThen the tests.", true},
        {"Costs 5 - 3 = 2, see #12 and 1.5x faster.", true},
        {"#tag and a|b are fine", true},
        {"Is it fine? Yes, going on.", true},
        {"Found:\n- a bug in a.go", false},
        {"Found:\n* a bug", false},
        {"Then:\n\t+ more", false},
        {"Steps:\n1. build\n2. test", false},
        {"1)\tbuild", false},
        {"## Status", false},
        {"#\nStatus", false},
        {"Run:\n```\nmake\n```", false},
        {"~~~\nmake\n~~~", false},
        {"> quoted", false},
        {"| a | b |", false},
        {"a | b\n---|---\n1 | 2", false},
        {"a | b\n:--- | ---:", false},
        {"a|b\nx |  :---", false},
        {"Shall I also update the docs?", false},
        {"   ", false},
    };
    for (const auto &c : cases1)
        QVERIFY2(ChatModel::narration(QString::fromUtf8(c.text)) == c.narration, c.text);
    QVERIFY(ChatModel::narration(QString(280, 'a')));
    QVERIFY(!ChatModel::narration(QString(281, 'a')));
    QVERIFY(ChatModel::narration("  " + QString(280, 'a') + "\n")); // (trimmed first)
    QVERIFY(ChatModel::mayMakeRow("other", "switchboard_ask_user"));
    QVERIFY(ChatModel::mayMakeRow("other", "switchboard_spawn_agent"));
    QVERIFY(ChatModel::mayMakeRow("other", "switchboard_advise"));
    QVERIFY(!ChatModel::mayMakeRow("other", "switchboard_wait_for_messages"));
    QVERIFY(!ChatModel::mayMakeRow("other", "switchboard_read_mail"));
    QVERIFY(!ChatModel::mayMakeRow("execute", "switchboard_spawn_agent")); // (a command's wording)
    QVERIFY(!ChatModel::mayMakeRow("other", "todowrite"));

    auto turn = [](const QVariantList &middle) {
        QVariantList out{QVariantMap{{"id", 1}, {"thread_id", "th_h"}, {"type", "user_message"}, {"payload", QVariantMap{{"text", "go"}}}, {"ts", 1}},
                         QVariantMap{{"id", 2}, {"thread_id", "th_h"}, {"type", "tool_call"}, {"ts", 2},
                                     {"payload", QVariantMap{{"id", "c1"}, {"kind", "read"}, {"title", "a.go"}, {"status", "completed"}}}}};
        qint64 id = 2;
        for (const QVariant &v : middle) {
            QVariantMap e = v.toMap();
            e.insert("id", ++id);
            e.insert("ts", id);
            e.insert("thread_id", "th_h");
            out << e;
        }
        out << QVariantMap{{"id", ++id}, {"thread_id", "th_h"}, {"type", "run_finished"}, {"payload", QVariantMap{}}, {"ts", id}};
        return out;
    };
    auto e = [](const QString &type, const QVariantMap &p) { return QVariantMap{{"type", type}, {"payload", p}}; };
    auto say = [&](const QString &t) { return e("assistant_text", {{"message_id", "m" + QString::number(qHash(t))}, {"text", t}}); };
    auto call = [&](const char *id, const char *kind, const char *title) {
        return e("tool_call", {{"id", id}, {"kind", kind}, {"title", title}, {"status", "completed"}});
    };
    const QString longText = "I looked at the failing test. " + QString("The cache is evicted before the read finishes. ").repeated(6);
    const QString listText = "Two things:\n- the cache\n- the lock";
    const QString stands = "Here's where things stand: the fix works. How would you like to proceed?";
    struct Case { const char *name; QVariantList middle; QString kept; };
    const QList<Case> cases{
        {"answer", {say("Fixed it.")}, "Fixed it."},
        {"long", {say(longText), call("c2", "execute", "go test")}, longText},
        {"list", {say(listText), call("c2", "execute", "go test")}, listText},
        {"question", {say(stands), e("question", {{"id", "q1"}, {"text", "Proceed?"}}), call("c2", "other", "switchboard_ask_user")}, stands},
        {"question, call first", {say(stands), call("c2", "other", "switchboard_ask_user"), e("question", {{"id", "q1"}, {"text", "Proceed?"}})}, stands},
        {"spawn", {say("Starting a tester."), e("subagent_started", {{"child", "th_t"}, {"role", "tester"}}), call("c2", "other", "switchboard_spawn_agent")}, "Starting a tester."},
        {"own report", {say("Reporting now."), e("agent_message", {{"from", "th_h"}, {"to", "th_lead"}, {"kind", "report"}, {"text", "Done: …"}}),
                        call("c2", "other", "switchboard_report")}, "Reporting now."},
        {"advice", {say("Asking the advisor."), e("advice", {{"situation", "plan"}, {"question", "?"}, {"advice", "!"}}), call("c2", "other", "switchboard_advise")}, "Asking the advisor."},
        {"then a turn of its own", {say("Done."), e("run_finished", {}), e("run_started", {}), call("c2", "execute", "go test")}, "Done."},
        {"long after the report", {e("agent_message", {{"from", "th_h"}, {"to", "th_lead"}, {"kind", "report"}, {"text", "Done: …"}}),
                                   call("c2", "other", "switchboard_report"), say(longText)}, longText},
    };
    for (const Case &c : cases) {
        const QVariantList evs = turn(c.middle);
        ChatModel history;
        history.load(evs);
        history.endStreaming();
        ChatModel live;
        applyLive(live, evs);
        QCOMPARE(narrationShape(live), narrationShape(history));
        bool kept = false;
        for (const auto &it : history.items())
            kept |= it.kind == "assistant" && it.text == c.kept;
        QVERIFY2(kept, qPrintable(QString(c.name) + ": " + narrationShape(history).join("\n")));
    }

    // a call that may make a row decides nothing; the next plain call folds the text, its
    // step after the line; thinking after the text joins the run too (the turn's answer
    // after it: without one, its last line is its answer)
    for (const QVariantList &middle : {QVariantList{say("Attaching the shot."), call("c2", "other", "switchboard_attach"), call("c3", "execute", "git status"), say("Done.")},
                                       QVariantList{say("Attaching the shot."), e("reasoning", {{"message_id", "r2"}}), call("c3", "execute", "git status"), say("Done.")}}) {
        const QVariantList evs = turn(middle);
        ChatModel history;
        history.load(evs);
        history.endStreaming();
        ChatModel live;
        applyLive(live, evs);
        QCOMPARE(narrationShape(live), narrationShape(history));
        const QStringList shape = narrationShape(history);
        QCOMPARE(shape.size(), 3);
        QVERIFY2(shape[1].contains("Reading/a.go > note:Attaching the shot. > ") && shape[1].endsWith("Running/git status"), qPrintable(shape[1]));
    }

    // a compaction's summary is never narration: it still becomes the compaction row
    ChatModel m;
    m.apply(ev(1, "tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "a"}, {"status", "completed"}}));
    m.apply(ev(2, "assistant_text", {{"message_id", "msg_s"}, {"text", "## Objective\n- x\n## Work State\n- y"}}));
    m.apply(ev(3, "tool_call", {{"id", "c2"}, {"kind", "read"}, {"title", "b"}, {"status", "completed"}}));
    QStringList kinds;
    for (const auto &it : m.items())
        kinds << it.kind;
    QCOMPARE(kinds, (QStringList{"work", "compaction", "work"}));
}

// A short line after the chat's own question, as its turn ends ("Asked — the question is
// above…"), shows as a dim line under the question's card, not as a message; a long one
// stays a message. The same live (the ask's step before the card) and replayed (after it).
void SwitchboardTests::narrationAfterTheQuestionGoesUnderItsCard() {
    const QString restated = "Asked — the question is above: should `div` switch to true division (`/`, so 7/2 = 3.5) or keep floor division "
                             "(`//`, 7/2 = 3)? I've changed nothing; once you pick, I'll act on it.";
    const QString longer = restated + " " + QString("Here is more of what I found about division in this module. ").repeated(4);
    auto turn = [](const QString &after) {
        QVariantList out;
        qint64 id = 0;
        auto add = [&](const QString &type, const QVariantMap &p) {
            ++id;
            out << QVariantMap{{"id", id}, {"thread_id", "th_lead"}, {"type", type}, {"payload", p}, {"ts", id}};
        };
        add("user_message", {{"text", "Should div change?"}});
        add("run_started", {});
        add("tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "calc.py"}, {"status", "completed"}});
        add("question", {{"id", "q1"}, {"text", "True division or floor division for div?"}});
        add("tool_call", {{"id", "c2"}, {"kind", "other"}, {"title", "switchboard_ask_user"}, {"status", "completed"}});
        add("assistant_text", {{"message_id", "m1"}, {"text", after}});
        add("status", {{"status", "idle"}});
        add("run_finished", {});
        return out;
    };
    for (const QString &after : {restated, longer}) {
        const bool brief = after == restated;
        QVERIFY(ChatModel::narration(after) == brief);
        ChatModel history;
        history.load(turn(after));
        history.endStreaming();
        ChatModel live; // (live, the ask's call shows before its card)
        QVariantList streamed = turn(after);
        streamed.insert(3, QVariantMap{{"type", "tool_progress"}, {"thread_id", "th_lead"},
                                       {"payload", QVariantMap{{"id", "c2"}, {"kind", "other"}, {"title", "switchboard_ask_user"}, {"status", "in_progress"}}}});
        applyLive(live, streamed);
        for (const ChatModel *m : {&history, &live}) {
            int texts = 0, card = -1;
            for (int i = 0; i < m->items().size(); ++i) {
                texts += m->items()[i].kind == "assistant";
                if (m->items()[i].kind == "question")
                    card = i;
            }
            QVERIFY(card >= 0);
            QCOMPARE(texts, brief ? 0 : 1);
            QCOMPARE(m->items()[card].meta.value("said_after").toString(), brief ? after : QString());
        }
        ChatModel debug; // (the debug view: a message, as before)
        debug.setTidy(false);
        debug.load(turn(after));
        debug.endStreaming();
        QCOMPARE(debug.items().last().kind, QString("assistant"));
    }
    // a short text after a question that more steps follow is narration, as anywhere; when
    // nothing is said after those steps it is the turn's answer, a message again (and not
    // under the card: it isn't right after it)
    QVariantList more = turn(restated);
    more.insert(6, QVariantMap{{"id", 6}, {"thread_id", "th_lead"}, {"type", "tool_call"}, {"ts", 6},
                               {"payload", QVariantMap{{"id", "c3"}, {"kind", "execute"}, {"title", "git status"}, {"status", "completed"}}}});
    for (int i = 6; i < more.size(); ++i) { // (ids after the text, in order)
        QVariantMap e = more[i].toMap();
        e.insert("id", i + 1);
        more[i] = e;
    }
    ChatModel m;
    m.load(more);
    QCOMPARE(m.items().last().kind, QString("work"));
    QCOMPARE(m.items().last().meta.value("notes").toInt(), 0);
    QCOMPARE(m.items()[m.items().size() - 2].kind, QString("assistant"));
    QCOMPARE(m.items()[m.items().size() - 2].text, restated);
    QVariantList answered = more;
    answered.insert(7, QVariantMap{{"id", 7}, {"thread_id", "th_lead"}, {"type", "assistant_text"}, {"ts", 7},
                                   {"payload", QVariantMap{{"message_id", "m2"}, {"text", "Tree is clean meanwhile."}}}});
    for (int i = 7; i < answered.size(); ++i) {
        QVariantMap e = answered[i].toMap();
        e.insert("id", i + 1);
        answered[i] = e;
    }
    ChatModel withAnswer;
    withAnswer.load(answered);
    QCOMPARE(withAnswer.items()[withAnswer.items().size() - 2].kind, QString("work"));
    QCOMPARE(withAnswer.items()[withAnswer.items().size() - 2].meta.value("notes").toInt(), 1);
    // only right after the card: an agent that asks, works on and ends with a short answer
    // keeps its answer (live and stored alike)
    QVariantList worked = turn("Done: the tests pass either way.");
    worked.insert(5, QVariantMap{{"id", 6}, {"thread_id", "th_lead"}, {"type", "tool_call"}, {"ts", 6},
                                 {"payload", QVariantMap{{"id", "c3"}, {"kind", "execute"}, {"title", "pytest -q"}, {"status", "completed"}}}});
    for (int i = 6; i < worked.size(); ++i) {
        QVariantMap e = worked[i].toMap();
        e.insert("id", i + 1);
        worked[i] = e;
    }
    ChatModel workedHistory, workedLive;
    workedHistory.load(worked);
    workedHistory.endStreaming();
    applyLive(workedLive, worked);
    for (const ChatModel *c : {&workedHistory, &workedLive}) {
        QCOMPARE(c->items().last().kind, QString("assistant"));
        QCOMPARE(c->items().last().text, QString("Done: the tests pass either way."));
    }

    // the card shows the line, dim and selectable, under it
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QmlHarness h(760, 520);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    h.view.rootContext()->setContextProperty("markdown", md);
    h.backend.m_chat.load(turn(restated));
    h.backend.m_chat.endStreaming();
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.margins: 20; spacing: 6; model: backend.chat; delegate: MessageDelegate { columnWidth: 700 } } }"),
             qPrintable(h.warnings.join("\n")));
    QTRY_COMPARE(itemsNamed(h.view.contentItem(), "saidAfter").size(), 1);
    QQuickItem *line = itemsNamed(h.view.contentItem(), "saidAfter").first();
    QVERIFY(line->isVisible());
    const QString shown = line->property("text").toString(); // (without the code marks)
    QVERIFY2(shown.startsWith("Asked — the question is above: should div switch to true division (/, so 7/2 = 3.5)") && shown.endsWith("I'll act on it."),
             qPrintable(shown));
    QVERIFY(line->property("selectByMouse").toBool());
    h.shot("desktop-fold-after-question-dark");
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The chat's own report is a card in the tidy view too (what it told its coordinator), and a
// short line right after it, as the turn ends ("Task complete — reported."), a dim line under
// that card; a long one stays a message. Another agent's report or message still folds into
// the run. Live (the report's call before the card) and replayed (after it) alike.
void SwitchboardTests::narrationAfterTheReportGoesUnderItsCard() {
    const QString closing = "Task complete — reported to the orchestrator.";
    const QString longer = closing + " " + QString("Here is more of what I did and why, at some length. ").repeated(6);
    auto turn = [](const QVariantList &middle) {
        QVariantList out;
        qint64 id = 0;
        auto add = [&](const QString &type, const QVariantMap &p) {
            ++id;
            out << QVariantMap{{"id", id}, {"thread_id", "th_h"}, {"type", type}, {"payload", p}, {"ts", id}};
        };
        add("run_started", {});
        add("tool_call", {{"id", "c1"}, {"kind", "execute"}, {"title", "pytest -q"}, {"status", "completed"}});
        for (const QVariant &v : middle)
            add(v.toMap().value("type").toString(), v.toMap().value("payload").toMap());
        add("status", {{"status", "idle"}});
        add("run_finished", {});
        return out;
    };
    auto e = [](const QString &type, const QVariantMap &p) { return QVariantMap{{"type", type}, {"payload", p}}; };
    const QVariantMap report = e("agent_message", {{"from", "th_h"}, {"to", "th_lead"}, {"kind", "report"}, {"text", "Done:\n\n- tests pass"}});
    const QVariantMap reportCall = e("tool_call", {{"id", "c9"}, {"kind", "other"}, {"title", "switchboard_report"}, {"status", "completed"}});
    auto say = [&](const QString &t) { return e("assistant_text", {{"message_id", "m" + QString::number(qHash(t))}, {"text", t}}); };
    auto both = [&](const QVariantList &evs, const std::function<void(const ChatModel &)> &check) {
        ChatModel history;
        history.load(evs);
        history.endStreaming();
        ChatModel live;
        applyLive(live, evs);
        QCOMPARE(narrationShape(live), narrationShape(history));
        check(history);
    };
    auto rows = [](const ChatModel &m, const QString &kind) {
        QList<int> out;
        for (int i = 0; i < m.items().size(); ++i)
            if (m.items()[i].kind == kind)
                out << i;
        return out;
    };

    // short: under the card; the report's call makes no row (no "1 message between agents")
    both(turn({report, reportCall, say(closing)}), [&](const ChatModel &m) {
        QCOMPARE(rows(m, "agent").size(), 1);
        const auto &card = m.items()[rows(m, "agent").first()];
        QCOMPARE(card.status, QString("report"));
        QCOMPARE(card.text, QString("Done:\n\n- tests pass"));
        QCOMPARE(card.meta.value("said_after").toString(), closing);
        QVERIFY(rows(m, "assistant").isEmpty());
        QCOMPARE(rows(m, "work").size(), 1);
        QCOMPARE(m.items()[rows(m, "work").first()].meta.value("steps").toInt(), 1); // (only pytest)
        QVERIFY(!m.items()[rows(m, "work").first()].meta.contains("message"));
    });
    // long: a message, as any answer
    both(turn({report, reportCall, say(longer)}), [&](const ChatModel &m) {
        QCOMPARE(rows(m, "assistant").size(), 1);
        QVERIFY(!m.items()[rows(m, "agent").first()].meta.contains("said_after"));
    });
    // only right after it: a step between, and the short answer stays a message
    both(turn({report, reportCall, e("tool_call", {{"id", "c2"}, {"kind", "execute"}, {"title", "git status"}, {"status", "completed"}}), say("All clean.")}),
         [&](const ChatModel &m) {
             QCOMPARE(m.items().last().kind, QString("assistant"));
             QVERIFY(!m.items()[rows(m, "agent").first()].meta.contains("said_after"));
         });
    // more steps after it: the line is narration of the next run, as anywhere (and the
    // turn's answer again when nothing is said after those steps)
    both(turn({report, reportCall, say(closing), e("tool_call", {{"id", "c2"}, {"kind", "execute"}, {"title", "git status"}, {"status", "completed"}}),
               say("All clean.")}),
         [&](const ChatModel &m) {
             QCOMPARE(rows(m, "assistant").size(), 1);
             QCOMPARE(m.items()[m.items().size() - 2].kind, QString("work"));
             QCOMPARE(m.items()[m.items().size() - 2].meta.value("caption").toString(), closing);
         });
    both(turn({report, reportCall, say(closing), e("tool_call", {{"id", "c2"}, {"kind", "execute"}, {"title", "git status"}, {"status", "completed"}})}),
         [&](const ChatModel &m) {
             QCOMPARE(rows(m, "assistant").size(), 1);
             QCOMPARE(m.items()[rows(m, "assistant").first()].text, closing);
             QVERIFY(!m.items()[rows(m, "agent").first()].meta.contains("said_after"));
         });
    // another agent's report (in a coordinator's chat) still folds into the run, and so does
    // the text before it
    both(turn({say("Waiting on the tester."), e("agent_message", {{"from", "th_t"}, {"to", "th_h"}, {"kind", "report"}, {"text", "Tests pass."}}),
               e("tool_call", {{"id", "c2"}, {"kind", "execute"}, {"title", "git status"}, {"status", "completed"}}), say("Merged.")}),
         [&](const ChatModel &m) {
             QVERIFY(rows(m, "agent").isEmpty());
             QCOMPARE(rows(m, "work").size(), 1);
             const QStringList shape = narrationShape(m);
             QVERIFY2(shape.join("\n").contains("note:Waiting on the tester. > Hearing back from an agent/"), qPrintable(shape.join("\n")));
             QCOMPARE(m.items().last().text, QString("Merged."));
         });
    // the debug view: the line a message, as before
    ChatModel debug;
    debug.setTidy(false);
    debug.load(turn({report, reportCall, say(closing)}));
    debug.endStreaming();
    QCOMPARE(debug.items().last().kind, QString("assistant"));

    // the card renders the report as markdown, the line dim and selectable under it
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QmlHarness h(760, 420);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    h.view.rootContext()->setContextProperty("markdown", md);
    h.backend.m_chat.load(turn({report, reportCall, say(closing)}));
    h.backend.m_chat.endStreaming();
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.margins: 20; spacing: 6; model: backend.chat; delegate: MessageDelegate { columnWidth: 700 } } }"),
             qPrintable(h.warnings.join("\n")));
    QTRY_COMPARE(itemsNamed(h.view.contentItem(), "saidAfter").size(), 1);
    QQuickItem *line = itemsNamed(h.view.contentItem(), "saidAfter").first();
    QVERIFY(line->isVisible());
    QCOMPARE(line->property("text").toString(), closing);
    QVERIFY(line->property("selectByMouse").toBool());
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Every narration decision rests on stored events, so a live chat and its history build the
// same rows. Each case is a live sequence as it streams (the runner stores a text before any
// update of a call, and the turn's last text at its end; progress and deltas aren't stored;
// the server stamps its own events between the agent's); history is its stored events.
void SwitchboardTests::narrationFollowsStoredEvents() {
    using P = QPair<QString, QVariantMap>;
    auto progress = [](const char *id, const char *kind, const char *title) {
        return P{"tool_progress", {{"id", id}, {"kind", kind}, {"title", title}, {"status", "in_progress"}}};
    };
    auto call = [](const char *id, const char *kind, const char *title, const char *status = "completed") {
        return P{"tool_call", {{"id", id}, {"kind", kind}, {"title", title}, {"status", status}}};
    };
    auto delta = [](const char *mid, const QString &t) { return P{"assistant_delta", {{"message_id", mid}, {"text", t}}}; };
    auto said = [](const char *mid, const QString &t) { return P{"assistant_text", {{"message_id", mid}, {"text", t}}}; };
    auto event = [](const char *type, const QVariantMap &p = {}) { return P{type, p}; };
    const P start = event("run_started"), finish = event("run_finished"), idle = event("status", {{"status", "idle"}}),
            stopped = event("status", {{"status", "stopped"}});
    const P fromTester = event("agent_message", {{"from", "th_t"}, {"to", "th_h"}, {"kind", "message"}, {"text", "fyi: I rebased"}});
    const P userTypes = event("user_message", {{"text", "also check b.py"}});
    auto check = [](const char *name, const QVariantList &live, bool sameRows) {
        ChatModel history;
        history.load(storedOf(live));
        ChatModel streamed;
        runLive(streamed, live);
        const QString why = QString(name) + "\nlive:\n" + narrationShape(streamed).join("\n") + "\nhistory:\n" + narrationShape(history).join("\n");
        if (sameRows && narrationShape(streamed) != narrationShape(history))
            QTest::qFail(qPrintable("rows differ: " + why), __FILE__, __LINE__);
        if (saidShape(streamed) != saidShape(history))
            QTest::qFail(qPrintable("what was said differs: " + why), __FILE__, __LINE__);
        return saidShape(history);
    };
    auto has = [](const QStringList &said, const QString &line) { return said.contains(line); };

    // H1: another agent's message while the answer streams decides nothing (the answer stays
    // whole), and goes in the run before the answer, where history has it
    const QString longAnswer = "Merged both branches. " + QString("The cache now evicts after the read finishes, and the lock is held across the swap. ").repeated(24);
    QStringList s = check("H1 long answer", liveSeq({start, progress("c1", "execute", "bash"), call("c1", "execute", "pytest -q"), delta("m9", longAnswer.left(400)),
                                                     fromTester, delta("m9", longAnswer.mid(400)), said("m9", longAnswer), finish, idle}), true);
    QVERIFY(has(s, "assistant: " + longAnswer));
    s = check("H1 short line", liveSeq({start, progress("c1", "execute", "bash"), call("c1", "execute", "pytest -q"), delta("m1", "Rebasing on main"), fromTester,
                                        delta("m1", " now."), said("m1", "Rebasing on main now."), progress("c2", "execute", "bash"),
                                        call("c2", "execute", "git rebase main"), said("m2", "Rebased; tests pass."), finish, idle}), true);
    QVERIFY(has(s, "note: Rebasing on main now."));

    // H2: a stored row between a call's progress and its stored call keeps the text a message
    // (live, the progress folded it for the time being); so does a Stop before the call
    const QList<P> before{start, progress("c1", "read", "read"), call("c1", "read", "calc.py"), said("m1", "Running the tests now."), progress("c2", "execute", "bash")};
    for (const P &between : {userTypes, event("egress_blocked", {{"host", "pypi.org"}, {"reason", "not allowed"}}), event("error", {{"message", "disk full"}})}) {
        const QVariantList live = liveSeq(QList<P>(before) << between << call("c2", "execute", "pytest -q") << said("m2", "Tests pass.") << finish << idle);
        ChatModel midway;
        runLive(midway, live, before.size());
        QVERIFY(has(saidShape(midway), "note: Running the tests now.")); // (folded for now)
        s = check(qPrintable("H2 " + between.first), live, false); // (the running step: see below)
        QVERIFY2(has(s, "assistant: Running the tests now."), qPrintable(s.join("\n")));
    }
    s = check("H2 stop mid-command", liveSeq(QList<P>(before) << stopped << finish << idle), false);
    QVERIFY(has(s, "assistant: Running the tests now."));
    s = check("H2 the call confirms", liveSeq(QList<P>(before) << call("c2", "execute", "pytest -q") << said("m2", "All 6 pass.") << finish << idle), true);
    QVERIFY(has(s, "note: Running the tests now."));

    // H3: a turn that ends with a step keeps its last line as its answer; a question is never
    // narration
    for (const char *tool : {"todowrite", "switchboard_memory_read"}) {
        s = check("H3 ends with a step", liveSeq({start, progress("c1", "execute", "bash"), call("c1", "execute", "git merge sb/th_t"), said("m1", "Done: merged, 6 tests pass."),
                                                  progress("c2", "other", tool), call("c2", "other", tool), finish, idle}), true);
        QVERIFY2(has(s, "assistant: Done: merged, 6 tests pass."), qPrintable(s.join("\n")));
    }
    s = check("H3 a question", liveSeq({start, progress("c1", "read", "read"), call("c1", "read", "calc.py"), said("m1", "Shall I also update the docs?"),
                                        progress("c2", "read", "read"), call("c2", "read", "README.md"), said("m2", "Updated."), finish, idle}), true);
    QVERIFY(has(s, "assistant: Shall I also update the docs?"));

    // M1: Stop while the closing line after the report streams: one line, never two
    const P report = event("agent_message", {{"from", "th_h"}, {"to", "th_lead"}, {"kind", "report"}, {"text", "Done."}});
    s = check("M1 stop in the closing line", liveSeq({start, progress("c1", "execute", "bash"), call("c1", "execute", "pytest -q"), progress("c9", "other", "switchboard_report"),
                                                      report, call("c9", "other", "switchboard_report"), delta("m6", "Task complete"), stopped,
                                                      said("m6", "Task complete"), finish, idle}), true);
    QCOMPARE(s.filter("Task complete").size(), 1);
    s = check("M1 closing line", liveSeq({start, progress("c9", "other", "switchboard_report"), report, call("c9", "other", "switchboard_report"),
                                          delta("m6", "Task complete"), delta("m6", "."), said("m6", "Task complete."), finish, idle}), true);
    QVERIFY(has(s, "agent: Done. | under: Task complete."));

    // M2: a call that ends after a Stop, or a new one after it, decides nothing
    s = check("M2 call after the stop", liveSeq(QList<P>(before) << stopped << call("c2", "execute", "pytest -q", "failed") << finish << idle), true);
    QVERIFY(has(s, "assistant: Running the tests now."));
    s = check("M2 new call after the stop", liveSeq({start, said("m1", "Stopping here."), stopped, progress("c2", "execute", "bash"), call("c2", "execute", "ls"), finish, idle}), true);
    QVERIFY(has(s, "assistant: Stopping here."));

    // M3: a message id used again (the runner's fallback "m") makes a new row each time
    s = check("M3 reused id", liveSeq({start, delta("m", "Looking at calc.py first."), said("m", "Looking at calc.py first."), progress("c1", "read", "read"),
                                       call("c1", "read", "calc.py"), delta("m", "No abs_ yet; adding it."), said("m", "No abs_ yet; adding it."),
                                       progress("c2", "edit", "edit"), call("c2", "edit", "calc.py"), delta("m", "Added abs_."), said("m", "Added abs_."), finish, idle}),
              true);
    QCOMPARE(s, (QStringList{"note: Looking at calc.py first.", "note: No abs_ yet; adding it.", "assistant: Added abs_."}));
    // M4: and a compaction's summary under a folded text's id still becomes its row
    s = check("M4 summary", liveSeq({start, said("m", "Reading."), progress("c1", "read", "read"), call("c1", "read", "calc.py"),
                                     said("m", "## Objective\n- x\n## Work State\n- y"), finish, idle}), true);
    QVERIFY2(!s.filter("compaction: ").isEmpty() && s.filter("Objective").size() == 0, qPrintable(s.join("\n")));

    // the user types while the agent's line streams: their message goes before the line
    // (stored before it), and the line is still narration of the step after it
    s = check("user while streaming", liveSeq({start, progress("c1", "read", "read"), call("c1", "read", "calc.py"), delta("m1", "Running"), userTypes,
                                               delta("m1", " the tests now."), said("m1", "Running the tests now."), progress("c2", "execute", "bash"),
                                               call("c2", "execute", "pytest -q"), said("m2", "Both pass."), finish, idle}),
              true);
    QCOMPARE(s, (QStringList{"user: also check b.py", "note: Running the tests now.", "assistant: Both pass."}));

    // the runner dies mid-line (no stored text, the chat errors): the partial line stays a
    // message where it was (history never has it), and never folds into the next turn
    {
        ChatModel m;
        runLive(m, liveSeq({start, progress("c1", "read", "read"), call("c1", "read", "calc.py"), delta("m1", "Running the te"), event("status", {{"status", "error"}}),
                            userTypes, start, progress("c2", "execute", "bash"), call("c2", "execute", "pytest -q"), said("m2", "Tests pass."), finish, idle}));
        QCOMPARE(saidShape(m), (QStringList{"assistant: Running the te", "user: also check b.py", "assistant: Tests pass."}));
    }

    // H-new-1: a blank text (the runner stores none) goes once the runner moves on: the steps
    // after it show live (stage, spinner), and the next line folds live as anywhere
    {
        const QVariantList live = liveSeq({start, delta("mA", "\n\n"), progress("c1", "read", "read"), call("c1", "read", "calc.py"), delta("mB", "Running the tests."),
                                           said("mB", "Running the tests."), progress("c2", "execute", "bash"), call("c2", "execute", "pytest -q"),
                                           said("m3", "All pass."), finish, idle});
        ChatModel midway;
        runLive(midway, live, 3); // (through c1's progress)
        QCOMPARE(midway.items().size(), 1);
        QCOMPARE(midway.items().last().kind, QString("work"));
        QVERIFY(midway.tailWorking());
        runLive(midway, live.mid(3), 4); // (through c2's progress)
        QVERIFY(has(saidShape(midway), "note: Running the tests."));
        QVERIFY(midway.tailWorking());
        s = check("H-new-1 blank text", live, true);
        QCOMPARE(s, (QStringList{"note: Running the tests.", "assistant: All pass."}));
        // and with another agent's message after the blank text: one run, as history has it
        s = check("H-new-1 blank text, then a message", liveSeq({start, progress("c0", "read", "read"), call("c0", "read", "a.py"), delta("mA", "  "), fromTester,
                                                                 progress("c1", "read", "read"), call("c1", "read", "calc.py"), said("m3", "Read both."), finish, idle}),
                  true);
        QCOMPARE(s, (QStringList{"assistant: Read both."}));
        // at the turn's end: no empty message
        s = check("H-new-1 blank text at the end", liveSeq({start, progress("c1", "read", "read"), call("c1", "read", "calc.py"), delta("mA", "\n\n"), finish, idle}), true);
        QVERIFY(s.isEmpty());
        // a text that starts blank, then says something after another agent's message: one run
        s = check("H-new-1 blank start", liveSeq({start, progress("c1", "execute", "bash"), call("c1", "execute", "pytest -q"), delta("m1", "\n\n"), fromTester,
                                                  delta("m1", "Rebasing on main now."), said("m1", "\n\nRebasing on main now."), progress("c2", "execute", "bash"),
                                                  call("c2", "execute", "git rebase main"), said("m2", "Rebased; tests pass."), finish, idle}),
                  true);
        QVERIFY2(has(s, "note: \n\nRebasing on main now."), qPrintable(s.join("|")));
        // a blank text after a line doesn't decide that line
        s = check("H-new-1 blank after a line", liveSeq({start, said("m1", "Running the tests now."), delta("mA", "\n\n"), progress("c1", "execute", "bash"),
                                                         call("c1", "execute", "pytest -q"), said("m2", "Pass."), finish, idle}),
                  true);
        QVERIFY(has(s, "note: Running the tests now."));
    }

    // L1: a line folded for now into a run of thinking only, then undone: the "Thought" row
    // stays, as history has it
    {
        const QVariantList live = liveSeq({start, event("reasoning_delta", {{"message_id", "r1"}, {"text", "…"}}), event("reasoning", {{"message_id", "r1"}, {"text", "…"}}),
                                           said("m1", "Running the tests now."), progress("c1", "execute", "bash"), userTypes,
                                           call("c1", "execute", "pytest -q"), said("m2", "Pass."), finish, idle});
        s = check("L1 thinking run", live, false);
        ChatModel streamed;
        runLive(streamed, live);
        QCOMPARE(streamed.items()[0].kind, QString("work"));
        QCOMPARE(streamed.items()[0].meta.value("steps").toInt(), 0); // ("Thought")
        QCOMPARE(streamed.items()[1].text, QString("Running the tests now."));
    }

    // L2: undone without a stored event (the client ended streaming), the line folds again
    // at its stored call into the run it really joined, not the previous turn's
    {
        // (the first turn ends with its steps: the line comes right after a done run)
        const QVariantList live = liveSeq({start, progress("c0", "read", "read"), call("c0", "read", "a.py"), finish, idle,
                                           start, said("m1", "Running the tests now."), progress("c1", "execute", "bash")});
        const QVariantList rest = liveSeq({call("c1", "execute", "pytest -q"), said("m2", "Pass."), finish, idle});
        QVariantList all = live;
        for (QVariant v : rest) { // (numbered after the first part)
            QVariantMap e = v.toMap();
            if (e.value("id").toLongLong() > 0) {
                e["id"] = e.value("id").toLongLong() + 6;
                e["ts"] = 1700000000000 + e.value("id").toLongLong() * 1000;
            }
            all << e;
        }
        ChatModel streamed;
        runLive(streamed, all, live.size());
        streamed.endStreaming(); // (the chat's state said it stopped; nothing stored yet)
        runLive(streamed, all.mid(live.size()));
        ChatModel history;
        history.load(storedOf(all));
        QCOMPARE(narrationShape(streamed), narrationShape(history));
    }

    // L4: stopped while a line streams, then something stored, then the line's stored
    // version: it goes after that row, as history has it
    s = check("L4 stop mid-line", liveSeq({start, progress("c1", "read", "read"), call("c1", "read", "calc.py"), delta("m1", "Looking at"), stopped, userTypes,
                                           said("m1", "Looking at it."), finish, idle}),
              true);
    QCOMPARE(s, (QStringList{"user: also check b.py", "assistant: Looking at it."}));

    // a memory tidy's question (about a rule) isn't the agent's own: the line after it stays
    s = check("tidy question", liveSeq({start, event("question", {{"id", "q7"}, {"text", "Your rule may be out of date."}, {"ask", QVariantMap{{"kind", "choice"}, {"rule", "- old"}}}}),
                                        said("m1", "Carrying on with the rest."), finish, idle}),
              true);
    QVERIFY(has(s, "assistant: Carrying on with the rest."));
}

// The opened work row shows each line of narration, rendered and selectable, between its
// steps; the closed row shows the newest line as its caption.
void SwitchboardTests::narrationOpensInTheWorkRow() {
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QmlHarness h(760, 700);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    h.view.rootContext()->setContextProperty("markdown", md);
    h.backend.m_chat.load(narratedTurn());
    h.backend.m_chat.endStreaming();
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.margins: 20; spacing: 6; model: backend.chat; delegate: MessageDelegate { columnWidth: 700 } } }"),
             qPrintable(h.warnings.join("\n")));
    QTRY_COMPARE(itemsNamed(h.view.contentItem(), "workRow").size(), 1); // (the report is a card)
    QQuickItem *row = itemsNamed(h.view.contentItem(), "workRow").first();
    const QList<QQuickItem *> captions = itemsNamed(row, "workCaption");
    QCOMPARE(captions.size(), 1);
    QVERIFY(captions.first()->isVisible());
    QVERIFY(captions.first()->property("text").toString().startsWith("All 6 tests pass including test_abs."));
    QVERIFY(!h.texts().contains("Repo is clear")); // (folded: only the newest line shows)
    const qreal closed = row->height();
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, row->mapToScene(QPointF(40, 15)).toPoint());
    QTRY_COMPARE(itemsNamed(row, "narrationText").size(), 4);
    QVERIFY(row->height() > closed + 100);
    QStringList said;
    for (QQuickItem *t : itemsNamed(row, "narrationText")) {
        QVERIFY(t->property("selectByMouse").toBool());
        said << t->property("text").toString();
    }
    QVERIFY2(said[0].contains("Repo is clear") && said[3].contains("All 6 tests pass"), qPrintable(said.join("\n")));
    QVERIFY(!captions.first()->isVisible()); // (open, the lines themselves show)
    h.shot("narration-open");
    // screen readers: the row is a button named by what ran and the agent's newest line,
    // its description saying whether it is open (Accessible.expanded needs Qt 6.12; the image runs 6.11.3);
    // each line is named by its text
    QAccessibleInterface *button = nullptr;
    std::function<void(QQuickItem *)> walk = [&](QQuickItem *it) {
        QAccessibleInterface *ai = QAccessible::queryAccessibleInterface(it);
        if (ai && ai->role() == QAccessible::Button && ai->text(QAccessible::Name).startsWith("Read 2 files"))
            button = ai;
        for (QQuickItem *c : it->childItems())
            walk(c);
    };
    walk(row);
    QVERIFY(button);
    QVERIFY2(button->text(QAccessible::Name).contains("All 6 tests pass including test_abs."), qPrintable(button->text(QAccessible::Name)));
    QVERIFY2(button->text(QAccessible::Description).contains("expanded"), qPrintable(button->text(QAccessible::Description)));
    QAccessibleInterface *line = QAccessible::queryAccessibleInterface(itemsNamed(row, "narrationText").first());
    QVERIFY(line && line->text(QAccessible::Name).startsWith("Repo is clear"));
    // the model keeps it open: rebuilt (older history loaded, say), it is still open
    h.backend.m_chat.load(narratedTurn());
    QTRY_COMPARE(itemsNamed(h.view.contentItem(), "narrationText").size(), 4);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// L3: an opened work row stays open when its first line or step changes live (a line folded
// in before its steps, a step taking its stored place) and when it splits (a fold undone),
// and after the transcript is rebuilt from history. L7: a turn's end that only turns a line
// back into a message (the row count stays) still says the transcript changed.
void SwitchboardTests::narrationRowsKeepTheirState() {
    using P = QPair<QString, QVariantMap>;
    auto progress = [](const char *id, const char *kind, const char *title) {
        return P{"tool_progress", {{"id", id}, {"kind", kind}, {"title", title}, {"status", "in_progress"}}};
    };
    auto call = [](const char *id, const char *kind, const char *title) {
        return P{"tool_call", {{"id", id}, {"kind", kind}, {"title", title}, {"status", "completed"}}};
    };
    auto said = [](const char *mid, const QString &t) { return P{"assistant_text", {{"message_id", mid}, {"text", t}}}; };
    const P start{"run_started", {}}, finish{"run_finished", {}};
    auto workWith = [](const ChatModel &m, const QString &stage) {
        for (int r = 0; r < m.items().size(); ++r)
            for (const QVariant &v : m.items()[r].meta.value("log").toList())
                if (m.items()[r].kind == "work" && v.toMap().value("subject").toString() == stage)
                    return r;
        return -1;
    };

    // a line folded in before the steps of an opened row
    {
        const QVariantList live = liveSeq({start, said("m1", "Attaching the shot."), progress("c1", "other", "switchboard_attach"),
                                           call("c1", "other", "switchboard_attach"), progress("c2", "execute", "bash"), call("c2", "execute", "git status"),
                                           said("m2", "Done."), finish});
        ChatModel m;
        runLive(m, live, 4);
        const int row = m.items().size() - 1;
        QCOMPARE(m.items()[row].kind, QString("work"));
        m.setWorkOpen(row, true);
        runLive(m, live.mid(4));
        const int folded = workWith(m, "git status");
        QCOMPARE(m.items()[folded].meta.value("notes").toInt(), 1);
        QVERIFY(m.items()[folded].meta.value("open").toBool());
        m.load(storedOf(live));
        QVERIFY(m.items()[workWith(m, "git status")].meta.value("open").toBool());
    }
    // an opened row split by an undone fold: both parts stay open, also rebuilt
    {
        const QVariantList live = liveSeq({start, progress("c1", "read", "read"), call("c1", "read", "calc.py"), said("m1", "Running the tests now."),
                                           progress("c2", "execute", "bash"), P{"user_message", {{"text", "also b.py"}}}, call("c2", "execute", "pytest -q"),
                                           said("m2", "Pass."), finish});
        ChatModel m;
        runLive(m, live, 5);
        QCOMPARE(m.items().size(), 1);
        m.setWorkOpen(0, true);
        runLive(m, live.mid(5));
        QVERIFY(m.items()[workWith(m, "calc.py")].meta.value("open").toBool());
        QVERIFY(m.items()[workWith(m, "pytest -q")].meta.value("open").toBool());
        m.load(storedOf(live));
        QVERIFY(m.items()[workWith(m, "calc.py")].meta.value("open").toBool());
        QVERIFY(m.items()[workWith(m, "pytest -q")].meta.value("open").toBool());
    }
    // L7
    {
        ChatModel m;
        runLive(m, liveSeq({start, said("m1", "Sending it to the tester."), progress("c1", "other", "switchboard_send_message"),
                            call("c1", "other", "switchboard_send_message")}));
        QCOMPARE(m.items().size(), 1);
        QCOMPARE(m.items()[0].kind, QString("work")); // (the line, folded: the call has no step of its own)
        m.endStreaming(); // (the chat's state said it stopped: the run is closed, nothing else changes)
        QVERIFY(!m.tailWorking());
        QVERIFY(m.apply({{"id", 99}, {"type", "run_finished"}, {"thread_id", "th_h"}, {"payload", QVariantMap{}}}));
        QCOMPARE(m.items().size(), 1);
        QCOMPARE(m.items()[0].kind, QString("assistant")); // (the turn's answer)
    }
}

// M-new-1: a long chat with narration loads in time that grows with its length, not faster
// (folds and unfolds touch the rows after them, not the whole transcript).
void SwitchboardTests::narrationLoadScales() {
    auto turns = [](int count, int pairs) {
        QVariantList out;
        qint64 id = 0;
        auto add = [&](const QString &type, const QVariantMap &p) {
            ++id;
            out << QVariantMap{{"id", id}, {"thread_id", "th_h"}, {"type", type}, {"payload", p}, {"ts", 1700000000000 + id * 1000}};
        };
        for (int t = 0; t < count; ++t) {
            add("user_message", {{"text", "next"}});
            add("run_started", {});
            for (int i = 0; i < pairs; ++i) {
                add("assistant_text", {{"message_id", QString("m%1_%2").arg(t).arg(i)}, {"text", "Running the next step now."}});
                add("tool_call", {{"id", QString("c%1_%2").arg(t).arg(i)}, {"kind", "execute"}, {"title", "make test"}, {"status", "completed"}});
            }
            if (t % 2) // (half the turns end with a step: their last line is unfolded)
                add("assistant_text", {{"message_id", QString("a%1").arg(t)}, {"text", "Done."}});
            add("run_finished", {});
        }
        return out;
    };
    auto time = [](const QList<QVariantList> &chats) { // (in microseconds of the time the loads themselves ran: cpuMicros)
        std::vector<std::unique_ptr<ChatModel>> kept;
        for (int i = 0; i < chats.size(); ++i)
            kept.push_back(std::make_unique<ChatModel>());
        const qint64 t0 = cpuMicros();
        for (int i = 0; i < chats.size(); ++i)
            kept[size_t(i)]->load(chats[i]);
        return cpuMicros() - t0;
    };
    // (many turns; one long run of 2,500 texts and steps: 5,000 events at the largest)
    for (const bool oneRun : {false, true}) {
        auto chat = [&](int scale) { return oneRun ? turns(1, 625 * scale) : turns(250 * scale, 4); };
        // One long chat against four a quarter its length, all kept: the same events in the same
        // memory, so a busy machine's caches slow both alike and only the length differs.
        const QList<QVariantList> four = {chat(1), chat(1), chat(1), chat(1)}, one = {chat(4)};
        time(four); // (warm up)
        qint64 a = time(four), b = time(one);
        for (int i = 0; i < 4; ++i) // (the best of five: the machine may be busy)
            a = qMin(a, time(four)), b = qMin(b, time(one));
        qInfo("narration load: 4 x %lld events in %lld us, %lld events in %lld us", qint64(four[0].size()), a, qint64(one[0].size()), b);
        QVERIFY2(one[0].size() >= 5000, qPrintable(QString::number(one[0].size())));
        // about the same time (quadratic would be 4x; a log copied per fold was 2.5x)
        QVERIFY2(b <= 2 * a, qPrintable(QString("%1 us for 4 x %2 events, %3 us for %4").arg(a).arg(four[0].size()).arg(b).arg(one[0].size())));
    }
}

// M-new-2: an opened work row keeps its lines while the agent works: a new step adds a line,
// the lines above stay the same items (their selection and hover stay).
void SwitchboardTests::narrationOpenRowKeepsItsLines() {
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QmlHarness h(760, 900);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    h.view.rootContext()->setContextProperty("markdown", md);
    h.backend.m_chat.load(narratedTurn().mid(0, 11)); // (up to "pytest installed. Running the tests now.")
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.margins: 20; spacing: 6; model: backend.chat; delegate: MessageDelegate { columnWidth: 700 } } }"),
             qPrintable(h.warnings.join("\n")));
    int row = -1;
    for (int r = 0; r < h.backend.m_chat.rowCount(); ++r)
        if (h.backend.m_chat.items()[r].kind == "work")
            row = r;
    h.backend.m_chat.setWorkOpen(row, true);
    QTRY_COMPARE(itemsNamed(h.view.contentItem(), "narrationText").size(), 2);
    QPointer<QQuickItem> first = itemsNamed(h.view.contentItem(), "narrationText").first();
    QMetaObject::invokeMethod(first, "select", Q_ARG(int, 0), Q_ARG(int, 4));
    QCOMPARE(first->property("selectedText").toString(), QString("Repo"));
    h.backend.m_chat.apply({{"type", "tool_progress"}, {"thread_id", "th_h"},
                            {"payload", QVariantMap{{"id", "c6"}, {"kind", "execute"}, {"title", "bash"}, {"status", "in_progress"}}}});
    QTRY_COMPARE(itemsNamed(h.view.contentItem(), "narrationText").size(), 3); // ("pytest installed…" joined)
    h.backend.m_chat.apply({{"id", 12}, {"type", "tool_call"}, {"thread_id", "th_h"}, {"ts", qint64(1700000012000)},
                            {"payload", QVariantMap{{"id", "c6"}, {"kind", "execute"}, {"title", "pytest -q"}, {"status", "completed"}}}});
    QTest::qWait(50);
    QVERIFY(first); // (the same item, not made again)
    QCOMPARE(itemsNamed(h.view.contentItem(), "narrationText").first(), first.data());
    QCOMPARE(first->property("selectedText").toString(), QString("Repo"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Pictures (SB_SHOTS) of an agent's narrated turn (narratedTurn) in the chat pane, dark and
// light: its lines before tool calls folded into the work row, then the row opened.
// SB_SHOT_TAG names them (desktop-fold-<tag>-<look>[-open].png; "after" by default).
void SwitchboardTests::transcriptNarrationShots() {
    const QString dir = qEnvironmentVariable("SB_SHOTS");
    if (dir.isEmpty())
        QSKIP("set SB_SHOTS");
    const QString tag = qEnvironmentVariable("SB_SHOT_TAG", "after");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QTemporaryDir themeDir;
    QDir(themeDir.path()).mkpath("theme");
    for (const QString look : {"dark", "light"}) {
        QFile colors(themeDir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly));
        colors.write(paletteToml(look));
        colors.close();
        Theme theme(themeDir.path());
        Markdown md(&theme);
        PreviewSandbox preview;
        Clipboard clipboard;
        Backend backend("http://127.0.0.1:1");
        backend.m_threads.insert("th_h", QVariantMap{{"id", "th_h"}, {"project_id", "p"}, {"parent_id", "th_lead"}, {"role", "implementer"},
                                                     {"title", "Add abs_ to calc"}, {"status", "idle"}});
        QQuickView view;
        QStringList warnings;
        QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) {
            for (const auto &w : ws)
                warnings << w.toString();
        });
        view.engine()->addImageProvider("icon", new IconProvider);
        for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
                 {"theme", &theme}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", &md}, {"preview", &preview}, {"clipboard", &clipboard}})
            view.rootContext()->setContextProperty(name, obj);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.setSource(QUrl("qrc:/ChatPane.qml"));
        QCOMPARE(view.status(), QQuickView::Ready);
        view.resize(900, 1000);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        backend.m_chat.setTidy(true);
        backend.m_chat.load(narratedTurn());
        backend.m_chat.endStreaming();
        backend.m_threadId = "th_h";
        emit backend.threadSelected();
        QTest::qWait(600);
        QDir().mkpath(dir);
        const QString name = QString("desktop-fold-%1-%2").arg(tag, look);
        QVERIFY(view.grabWindow().save(dir + "/" + name + ".png"));
        // the first work row opened: the agent's lines between its steps
        QList<QQuickItem *> rows = itemsNamed(view.contentItem(), "workRow");
        std::sort(rows.begin(), rows.end(), [](QQuickItem *a, QQuickItem *b) { return a->mapToScene({0, 0}).y() < b->mapToScene({0, 0}).y(); });
        if (!rows.isEmpty()) {
            QQuickItem *row = rows.first(); // (the topmost)
            QTest::mouseClick(&view, Qt::LeftButton, {}, row->mapToScene(QPointF(40, 15)).toPoint());
            QTest::mouseMove(&view, QPoint(5, 990)); // (no hover tint in the picture)
            QTest::qWait(600);
            QVERIFY(view.grabWindow().save(dir + "/" + name + "-open.png"));
        }
        // working: "pytest installed. Running the tests now." folded live as the tests start
        // (closed again first: the model keeps a row open across a rebuild)
        for (int r = 0; r < backend.m_chat.rowCount(); ++r)
            if (backend.m_chat.items()[r].kind == "work")
                backend.m_chat.setWorkOpen(r, false);
        QVariantMap running = backend.m_threads.value("th_h").toMap();
        running.insert("status", "running");
        backend.m_threads.insert("th_h", running);
        emit backend.threadChanged();
        backend.m_chat.load(narratedTurn(QDateTime::currentMSecsSinceEpoch() - 20000).mid(0, 11)); // (up to that line, 20 s ago)
        backend.m_chat.apply({{"type", "tool_progress"}, {"thread_id", "th_h"},
                              {"payload", QVariantMap{{"id", "c6"}, {"kind", "execute"}, {"title", "pytest -q"}, {"status", "in_progress"}}}});
        QTest::qWait(900);
        QVERIFY(view.grabWindow().save(dir + "/" + name + "-live.png"));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
    }
}
