#include "switchboard_tests.h"

// ===== @model mentions, effort, providers (MENTIONS-TESTS) =====


// Where "@" opens the mention picker: at the start, after a space or an opening bracket or
// quote; not in an address, a code span or a fence; the query may hold spaces.
void SwitchboardTests::mentionTriggerRules() {
    auto at = [](const QString &text, int cursor = -1) { return Mentions::queryAt(text, cursor < 0 ? int(text.size()) : cursor).value("at").toInt(); };
    auto q = [](const QString &text) { return Mentions::queryAt(text, int(text.size())).value("query").toString(); };
    QCOMPARE(at("@"), 0);
    QCOMPARE(at("ask @op"), 4);
    QCOMPARE(q("ask @op"), QString("op"));
    QCOMPARE(at("(@op"), 1);
    QCOMPARE(at("[@op"), 1);
    QCOMPARE(at("\"@op"), 1);
    QCOMPARE(at("'@op"), 1);
    QCOMPARE(at("mail me@host"), -1);   // after a letter: an address
    QCOMPARE(at("v2@x"), -1);           // after a digit
    QCOMPARE(at("run `a @op"), -1);     // in a code span
    QCOMPARE(at("run `a` @op"), 6 + 2); // after one
    QCOMPARE(at("```\ncode @op"), -1);  // in a fence
    QCOMPARE(at("```\ncode\n```\n@op"), 13);
    QCOMPARE(at("@claude opus 5"), 0);  // spaces in the query
    QCOMPARE(q("hi @claude opus 5"), QString("claude opus 5"));
    QCOMPARE(at("@a\nb"), -1);          // a new line closes it
    QCOMPARE(at("@ x"), -1);            // "@ " is just an at sign
    QCOMPARE(at("@" + QString(40, 'a')), 0);
    QCOMPARE(at("@" + QString(41, 'a')), -1); // too far back
    QCOMPARE(at("ask @op now", 7), 4);  // the cursor, not the end
    QCOMPARE(at("ask @op now", 3), -1);
}

// A token is "@label", with " · account" only when another account has that label; the
// label is the vendor's name without OpenRouter's "Vendor: ".
void SwitchboardTests::mentionTokenText() {
    QCOMPARE(Mentions::tokenFor("pv_w/claude-opus-5-5", "Claude Opus 5.5", "Work", false), QString("@Claude Opus 5.5"));
    QCOMPARE(Mentions::tokenFor("pv_w/claude-opus-5-5", "Claude Opus 5.5", "Work", true), QString("@Claude Opus 5.5 · Work"));
    QCOMPARE(Mentions::labelOf({{"name", "claude-opus-5-5"}, {"caps", QVariantMap{{"label", "Claude Opus 5.5"}}}}), QString("Claude Opus 5.5"));
    QCOMPARE(Mentions::labelOf({{"name", "anthropic/claude-opus-5.5"}, {"caps", QVariantMap{{"label", "Anthropic: Claude Opus 5.5"}}}}), QString("Claude Opus 5.5"));
    QCOMPARE(Mentions::labelOf({{"name", "qwen3-coder"}, {"caps", QVariantMap{}}}), QString("qwen3-coder"));
    // the user's display name is the label whole (the server reads it into caps.label too):
    // the same vectors as Android's MentionsTest.theUsersDisplayNameIsKeptWhole
    const auto named = [](const QString &own, const QString &vendor = QStringLiteral("Claude Opus 5.5")) {
        return QVariantMap{{"id", "pv_p/claude-opus-5-5"}, {"provider_id", "pv_p"}, {"name", "claude-opus-5-5"},
                           {"caps", QVariantMap{{"tools", true}, {"label", own.isEmpty() ? vendor : own}, {"label_user", own}}}};
    };
    QCOMPARE(Mentions::labelOf(named("Team: Opus")), QString("Team: Opus"));
    QCOMPARE(Mentions::labelOf(named("A: B: C")), QString("A: B: C"));
    QCOMPARE(Mentions::labelOf(named("Lab  big")), QString("Lab  big")); // (as the server keeps it: nothing collapsed)
    QCOMPARE(Mentions::labelOf(named("", "Anthropic: Claude Opus 5.5")), QString("Claude Opus 5.5"));
    {
        const QVariantList accounts{QVariant(QVariantMap{{"id", "pv_p"}, {"name", "Personal"}, {"kind", "anthropic"}}),
                                    QVariant(QVariantMap{{"id", "pv_w"}, {"name", "Work"}, {"kind", "anthropic"}})};
        const QVariantMap haiku{{"id", "pv_p/claude-haiku-5"}, {"provider_id", "pv_p"}, {"name", "claude-haiku-5"},
                                {"caps", QVariantMap{{"tools", true}, {"label", "Claude Haiku 5"}}}};
        QVariantList rows = Mentions::rowsFor(QVariantList{QVariant(named("Team: Opus")), QVariant(haiku)}, accounts, "team", 50);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows[0].toMap().value("token").toString(), QString("@Team: Opus"));
        // two models named alike on two accounts: the account is named, the name still whole
        const QVariantMap other{{"id", "pv_w/claude-opus-5-5"}, {"provider_id", "pv_w"}, {"name", "claude-opus-5-5"},
                                {"caps", QVariantMap{{"tools", true}, {"label", "team: opus"}, {"label_user", "team: opus"}}}};
        rows = Mentions::rowsFor(QVariantList{QVariant(named("Team: Opus")), QVariant(other)}, accounts, "team", 50);
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows[0].toMap().value("token").toString(), QString("@Team: Opus · Personal"));
    }
    QVERIFY(Mentions::holds("@Opus 5 now", "@Opus 5", 0));
    QVERIFY(Mentions::holds("@Opus 5.", "@Opus 5", 0));     // a full stop after it
    QVERIFY(!Mentions::holds("@Opus 5.5", "@Opus 5", 0));   // another model's name
    QVERIFY(!Mentions::holds("@Opus 5x", "@Opus 5", 0));
    QVERIFY(!Mentions::holds("a@Opus 5", "@Opus 5", 1));
}

// The table the server and Android test with too (switchboard-core: docs/site/reference/fixtures/
// mentions.json, copied by hand): where a token is whole, each model's token, and which
// mentions a drafted message sends, from the composer and through Backend::messageBody (the
// canvas's comments and the video notes go out through it).
void SwitchboardTests::mentionsTable() {
    QFile f(MENTIONS_TABLE);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray raw = f.readAll();
    QCOMPARE(QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex(), QByteArray("db6a5205163ff3d18fa8701722359860a92744256af70af235e0d36d34260acd"));
    const QVariantMap table = QJsonDocument::fromJson(raw).toVariant().toMap();
    const QVariantList whole = table.value("whole").toList(), sets = table.value("tokens").toList();
    QVERIFY(whole.size() >= 40 && sets.size() >= 10);
    for (const QVariant &v : whole) {
        const QVariantMap c = v.toMap();
        const QString before = c.value("before").toString(), token = c.value("token").toString(), text = before + token + c.value("after").toString();
        QVERIFY2(Mentions::holds(text, token, int(before.size())) == c.value("whole").toBool(), qPrintable(text));
    }
    // (a label is in the model's caps, as GET /models answers)
    const auto models = [](const QVariant &list) {
        QVariantList out;
        for (const QVariant &v : list.toList()) {
            QVariantMap m = v.toMap();
            m.insert("caps", QVariantMap{{"tools", true}, {"label", m.value("label")}, {"label_user", m.value("label_user")}});
            out << m;
        }
        return out;
    };
    for (const QVariant &v : sets) {
        const QVariantMap set = v.toMap();
        QVariantMap got, want;
        for (const QVariant &r : Mentions::rowsFor(models(set.value("models")), set.value("accounts").toList(), ""))
            got.insert(r.toMap().value("id").toString(), r.toMap().value("token"));
        for (const QVariant &m : set.value("models").toList())
            want.insert(m.toMap().value("id").toString(), m.toMap().value("token"));
        QVERIFY2(got == want, qPrintable(set.value("name").toString() + "\n" + QJsonDocument::fromVariant(got).toJson() + QJsonDocument::fromVariant(want).toJson()));
    }
    const QVariantList messages = table.value("sends").toMap().value("messages").toList();
    QVERIFY(messages.size() >= 11);
    for (const QVariant &v : messages) {
        const QVariantMap c = v.toMap();
        const QString text = c.value("text").toString();
        const QVariantList drafted = c.value("drafted").toList(), want = c.value("mentions").toList();
        // a restored draft: the text and its mentions, found in it again
        Mentions tokens;
        QTextDocument doc;
        doc.documentLayout();
        doc.setPlainText(text);
        tokens.setTextDocument(&doc);
        tokens.setMentions(drafted);
        QVERIFY2(tokens.payload(text) == want, qPrintable(c.value("name").toString()));
        QVERIFY2(Backend::messageBody(text, false, false, {}, drafted).value("mentions").toList() == want, qPrintable(c.value("name").toString()));
    }
}

// The picker's rows: grouped by account in the accounts' order, filtered on every word of
// the query (label, name, account), what can't run an agent dimmed with why.
void SwitchboardTests::mentionPickerRows() {
    const QVariantList models = twoAccounts(), providers = twoAccountProviders();
    QVariantList rows = Mentions::rowsFor(models, providers, "");
    QCOMPARE(rows.size(), 7);
    QStringList groups, tokens;
    for (const auto &r : rows) { groups << r.toMap().value("provider").toString(); tokens << r.toMap().value("token").toString(); }
    QCOMPARE(groups, QStringList({"Work", "Work", "Personal", "Personal", "OpenRouter", "OpenRouter", "OpenRouter"}));
    QCOMPARE(tokens[0], QString("@Claude Opus 5.5 · Work"));   // on two accounts: the account says which
    QCOMPARE(tokens[1], QString("@Claude Haiku 5"));           // on one: the label alone
    QCOMPARE(tokens[2], QString("@Claude Opus 5.5 · Personal"));
    QCOMPARE(tokens[4], QString("@GPT-6"));
    QCOMPARE(rows[5].toMap().value("usable").toBool(), false);
    QCOMPARE(rows[5].toMap().value("reason").toString(), QString("embedding model"));
    QCOMPARE(rows[6].toMap().value("reason").toString(), QString("can't use tools"));
    QVERIFY(rows[0].toMap().value("usable").toBool());
    // filtering: every word, anywhere in label, name and account
    rows = Mentions::rowsFor(models, providers, "opus per");
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows[0].toMap().value("id").toString(), QString("pv_p/claude-opus-5-5"));
    rows = Mentions::rowsFor(models, providers, "Opus 5.5 · Work"); // (the token typed out)
    QCOMPARE(rows.size(), 1);
    QCOMPARE(Mentions::rowsFor(models, providers, "gpt").size(), 1);
    QCOMPARE(Mentions::rowsFor(models, providers, "openrouter").size(), 3);
    QCOMPARE(Mentions::rowsFor(models, providers, "nothing like it").size(), 0);
    QCOMPARE(Mentions::rowsFor(models, providers, "", 3).size(), 3); // the cap
    // one account with two models of a label (vendors stripped): their names tell them apart,
    // and another account having it adds the account as well
    QVariantList same = models;
    same << QVariantMap{{"id", "pv_o/amazon/claude-opus-5.5"}, {"provider_id", "pv_o"}, {"name", "amazon/claude-opus-5.5"},
                        {"caps", QVariantMap{{"label", "Amazon: Claude Opus 5.5"}, {"tools", true}}}}
         << QVariantMap{{"id", "pv_o/anthropic/claude-opus-5.5"}, {"provider_id", "pv_o"}, {"name", "anthropic/claude-opus-5.5"},
                        {"caps", QVariantMap{{"label", "Anthropic: Claude Opus 5.5"}, {"tools", true}}}}
         << QVariantMap{{"id", "pv_o/x/gizmo"}, {"provider_id", "pv_o"}, {"name", "x/gizmo"}, {"caps", QVariantMap{{"label", "X: Gizmo"}}}}
         << QVariantMap{{"id", "pv_o/y/gizmo"}, {"provider_id", "pv_o"}, {"name", "y/gizmo"}, {"caps", QVariantMap{{"label", "Y: gizmo"}}}};
    QHash<QString, QString> tokenOf;
    for (const auto &r : Mentions::rowsFor(same, providers, ""))
        tokenOf.insert(r.toMap().value("id").toString(), r.toMap().value("token").toString());
    QCOMPARE(tokenOf["pv_o/amazon/claude-opus-5.5"], QString("@Claude Opus 5.5 (amazon/claude-opus-5.5) · OpenRouter"));
    QCOMPARE(tokenOf["pv_o/anthropic/claude-opus-5.5"], QString("@Claude Opus 5.5 (anthropic/claude-opus-5.5) · OpenRouter"));
    QCOMPARE(tokenOf["pv_w/claude-opus-5-5"], QString("@Claude Opus 5.5 · Work")); // (alone on its account)
    QCOMPARE(tokenOf["pv_o/x/gizmo"], QString("@Gizmo (x/gizmo)"));            // (case aside)
    QCOMPARE(tokenOf["pv_o/y/gizmo"], QString("@gizmo (y/gizmo)"));
}

// Tokens follow the text they're in (a plain document, edited as typing does): edits
// before move them, edits inside or run into them drop them; Backspace and Delete take
// one out whole; what's sent is each whole token's text once.
void SwitchboardTests::mentionTokensFollowEdits() {
    QTextDocument doc;
    doc.documentLayout(); // (a document reports its edits once it has a layout, as a text box's has)
    Mentions m;
    m.setTextDocument(&doc);
    QTextCursor c(&doc);
    c.insertText("ask @Claude Opus 5.5 to look");
    m.add("pv_w/claude-opus-5-5", "@Claude Opus 5.5", 4);
    QCOMPARE(m.mentions().size(), 1);
    auto start = [&] { return m.mentions().value(0).toMap().value("start").toInt(); };
    c.setPosition(0);
    c.insertText("please "); // before: it moves
    QCOMPARE(start(), 11);
    c.setPosition(int(doc.toPlainText().size()));
    c.insertText(" and @"); // after: it stays
    QCOMPARE(start(), 11);
    QCOMPARE(m.query(doc.toPlainText(), int(doc.toPlainText().size())).value("at").toInt(), int(doc.toPlainText().size()) - 1);
    QCOMPARE(m.query(doc.toPlainText(), 14).value("at").toInt(), -1); // (in the token: no picker)
    // atomic delete: Backspace at its end or inside, Delete at its start
    QCOMPARE(m.deleteRange(11 + 16, 27, 27, true).value("start").toInt(), 11);
    QCOMPARE(m.deleteRange(11 + 16, 27, 27, true).value("end").toInt(), 27);
    QCOMPARE(m.deleteRange(15, 15, 15, true).value("start").toInt(), 11);
    QCOMPARE(m.deleteRange(11, 11, 11, false).value("end").toInt(), 27);
    QCOMPARE(m.deleteRange(11, 11, 11, true).value("start").toInt(), -1); // before it: as usual
    QCOMPARE(m.deleteRange(28, 28, 28, true).value("start").toInt(), -1); // the space after it
    QCOMPARE(m.deleteRange(0, 2, 13, true).value("end").toInt(), 27);     // a selection into it: grows
    QCOMPARE(Mentions::payloadFor(doc.toPlainText(), m.mentions()),
             QVariantList({QVariantMap{{"model_id", "pv_w/claude-opus-5-5"}, {"text", "@Claude Opus 5.5"}}}));
    // a letter typed straight after it: plain text again
    c.setPosition(27);
    c.insertText("x");
    QVERIFY(m.mentions().isEmpty());
    QVERIFY(Mentions::payloadFor(doc.toPlainText(), m.mentions()).isEmpty());
    c.deletePreviousChar();
    // an edit inside one drops it too
    m.add("pv_w/claude-opus-5-5", "@Claude Opus 5.5", 11);
    QCOMPARE(m.mentions().size(), 1);
    c.setPosition(18);
    c.insertText("!");
    QVERIFY(m.mentions().isEmpty());
    c.deletePreviousChar();
    // "@" typed just before a token's own @ (the texts alone would say after it)
    m.add("pv_w/claude-opus-5-5", "@Claude Opus 5.5", 11);
    c.setPosition(11);
    c.insertText("@ ");
    QCOMPARE(start(), 13);
    // the whole text replaced (a skill put in front): found again in the new text
    doc.setPlainText("/review " + doc.toPlainText());
    QCOMPARE(start(), 21);
    // undo brings a token an edit broke back, as a token (at its place), and so does redo
    doc.setPlainText("ask @Claude Opus 5.5 now");
    doc.clearUndoRedoStacks();
    m.clear();
    m.add("pv_w/claude-opus-5-5", "@Claude Opus 5.5", 4);
    c.setPosition(10);
    c.insertText("Z"); // inside it: plain text
    QVERIFY(m.mentions().isEmpty());
    doc.undo();
    QCOMPARE(m.mentions().size(), 1);
    QCOMPARE(start(), 4);
    c.setPosition(4);
    c.setPosition(20, QTextCursor::KeepAnchor);
    c.removeSelectedText(); // taken out whole (as Backspace does)
    QVERIFY(m.mentions().isEmpty());
    c.setPosition(0);
    c.insertText("so "); // (an edit before it: the place moves)
    doc.undo();
    doc.undo(); // the token's text back where it was
    QCOMPARE(doc.toPlainText(), QString("ask @Claude Opus 5.5 now"));
    QCOMPARE(m.mentions().size(), 1);
    QCOMPARE(start(), 4);
    // given without places (a failed send, the transcript): found by their text, longest first
    Mentions t;
    QTextDocument d2;
    d2.documentLayout();
    d2.setPlainText("@Opus 5 and @Opus 5.5 · Work, @Opus 5");
    t.setTextDocument(&d2);
    t.setMentions({QVariantMap{{"model_id", "a"}, {"text", "@Opus 5"}}, QVariantMap{{"model_id", "b"}, {"text", "@Opus 5.5 · Work"}}});
    QStringList placed;
    for (const auto &v : t.mentions()) placed << v.toMap().value("model_id").toString() + ":" + v.toMap().value("start").toString();
    QCOMPARE(placed, QStringList({"a:0", "b:12", "a:30"}));
}

// The composer's @ picker against a stand-in server: it opens where an @ starts a mention
// (not in an address or code), filters on words with spaces, puts the token in with Enter
// (the account only where the label collides), takes a token out whole with Backspace,
// sends the mentions with the message and gets them back when the send fails.
void SwitchboardTests::mentionComposer() {
    MockGitHost host;
    int failSends = 0;
    host.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.method == "POST" && req.path == "/threads/t1/messages") {
            if (failSends > 0) {
                --failSends;
                status = 400;
                body = R"({"error":"the mentioned model GPT-6 is no longer available"})";
            } else {
                body = "{}";
            }
            return true;
        }
        return false;
    };
    AppHarness h(host.url());
    stubMentionModels(h.backend);
    h.backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"title", "Spike"},
                                                {"model_id", "pv_w/claude-opus-5-5"}});
    h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Demo"}}};
    h.backend.m_projectId = "p";
    h.backend.m_threadId = "t1";
    QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
    QObject *pane = h.find("pane");
    QVERIFY(pane);
    emit h.backend.threadSelected();
    emit h.backend.threadChanged();
    QObject *input = pane->property("composer").value<QObject *>();
    QObject *tokens = pane->property("mentions").value<QObject *>();
    QVERIFY(input && tokens);
    QMetaObject::invokeMethod(input, "forceActiveFocus");
    auto open = [&] { return pane->property("mentionListOpen").toBool(); };
    auto text = [&] { return input->property("text").toString(); };
    auto reset = [&] { input->setProperty("text", ""); QMetaObject::invokeMethod(tokens, "clear"); };
    auto rows = [&] { return h.find("mentionList")->property("count").toInt(); };
    auto mentions = [&] { return tokens->property("mentions").toList(); };

    // where it opens, and where it doesn't
    h.type("mail me@op");
    QVERIFY(!open());
    reset();
    h.type("run `x @op");
    QVERIFY(!open());
    reset();
    h.type("ask @");
    QTRY_VERIFY(open());
    QCOMPARE(rows(), 8); // every model, by account, after the Color row
    QCOMPARE(h.find("mentionList")->property("currentIndex").toInt(), 1); // (the first model: Enter after "@" takes one)
    h.shot("mention-picker-dark");
    h.type("opus per"); // words, with a space
    QTRY_COMPARE(rows(), 1);
    h.shot("mention-picker-filtered");
    h.key(Qt::Key_Return); // puts the token in (doesn't send)
    QCOMPARE(text(), QString("ask @Claude Opus 5.5 · Personal "));
    QCOMPARE(mentions().size(), 1);
    QCOMPARE(mentions()[0].toMap().value("model_id").toString(), QString("pv_p/claude-opus-5-5"));
    QVERIFY(!open());
    QCOMPARE(host.count("POST", "/threads/t1/messages"), 0);
    h.type("to review");
    QCOMPARE(mentions().size(), 1);
    h.shot("mention-token-composer");
    // Backspace at its end takes it out whole
    input->setProperty("cursorPosition", 4 + int(QString("@Claude Opus 5.5 · Personal").size()));
    h.key(Qt::Key_Backspace);
    QCOMPARE(text(), QString("ask  to review"));
    QVERIFY(mentions().isEmpty());
    // a label on one account only: no account in the token
    reset();
    h.type("@haiku");
    QTRY_COMPARE(rows(), 1);
    h.key(Qt::Key_Tab);
    QCOMPARE(text(), QString("@Claude Haiku 5 "));
    // a letter typed into it: plain text again, not sent as a mention
    input->setProperty("cursorPosition", 3);
    h.type("x");
    QVERIFY(mentions().isEmpty());
    // Esc closes it for that @; a space with nothing matching closes it too
    reset();
    h.type("@cl");
    QTRY_VERIFY(open());
    h.key(Qt::Key_Escape);
    QVERIFY(!open());
    h.type("au");
    QVERIFY(!open());
    reset();
    h.type("@zzz");
    QTRY_VERIFY(open());
    QCOMPARE(rows(), 0);
    h.type(" ");
    QVERIFY(!open());
    // a model that can't run an agent is shown, dimmed, and Enter doesn't take it (it sends)
    reset();
    h.type("@embedding");
    QTRY_COMPARE(rows(), 1);
    QVERIFY(!h.eval(pane, "mentionPicker.hasUsable").toBool());

    // sent with the message: [{model_id, text}]
    reset();
    h.type("@haiku");
    QTRY_COMPARE(rows(), 1);
    h.key(Qt::Key_Return);
    h.type("check it");
    h.key(Qt::Key_Return);
    QTRY_COMPARE(host.count("POST", "/threads/t1/messages"), 1);
    QJsonObject body;
    for (const auto &r : host.log)
        if (r.path == "/threads/t1/messages") body = r.body;
    QCOMPARE(body["text"].toString(), QString("@Claude Haiku 5 check it"));
    QCOMPARE(QJsonDocument(body["mentions"].toArray()).toJson(QJsonDocument::Compact),
             QByteArray(R"([{"model_id":"pv_w/claude-haiku-5","text":"@Claude Haiku 5"}])"));
    QCOMPARE(text(), QString());
    QVERIFY(mentions().isEmpty());

    // a failed send gives the text back with its mentions, in place
    failSends = 1;
    h.type("then @gpt");
    QTRY_COMPARE(rows(), 1);
    h.key(Qt::Key_Return);
    h.type("too");
    h.key(Qt::Key_Return);
    QTRY_COMPARE(host.count("POST", "/threads/t1/messages"), 2);
    QTRY_COMPARE(text(), QString("then @GPT-6 too"));
    QCOMPARE(mentions().size(), 1);
    QCOMPARE(mentions()[0].toMap().value("model_id").toString(), QString("pv_o/openai/gpt-6"));
    QCOMPARE(mentions()[0].toMap().value("start").toInt(), 5);

    // the whole text set at once (a skill put in front, as Main.qml's compose does): it moves
    input->setProperty("text", "/review " + text());
    QCOMPARE(mentions().size(), 1);
    QCOMPARE(mentions()[0].toMap().value("start").toInt(), 13);

    // each chat keeps its own draft, tokens included
    h.backend.m_threads.insert("t2", QVariantMap{{"id", "t2"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"title", "Other"},
                                                {"model_id", "pv_w/claude-haiku-5"}});
    auto openChat = [&](const char *id) { h.backend.m_threadId = id; emit h.backend.threadSelected(); emit h.backend.threadChanged(); QTest::qWait(5); };
    openChat("t2");
    QCOMPARE(text(), QString());
    QVERIFY(mentions().isEmpty());
    h.type("other @haiku");
    QTRY_COMPARE(rows(), 1);
    h.key(Qt::Key_Return);
    openChat("t1");
    QCOMPARE(text(), QString("/review then @GPT-6 too"));
    QCOMPARE(mentions().size(), 1);
    QCOMPARE(mentions()[0].toMap().value("model_id").toString(), QString("pv_o/openai/gpt-6"));
    QCOMPARE(mentions()[0].toMap().value("start").toInt(), 13);
    openChat("t2");
    QCOMPARE(text(), QString("other @Claude Haiku 5 "));
    QCOMPARE(mentions().size(), 1);
    QCOMPARE(mentions()[0].toMap().value("start").toInt(), 6);
    openChat("t1");

    // the model went away meanwhile: the token stays, drawn as gone
    QVariantList left;
    for (const auto &m : h.backend.m_models)
        if (m.toMap().value("id") != "pv_o/openai/gpt-6") left << m;
    h.backend.m_models = left;
    h.backend.m_modelsLoaded = true;
    emit h.backend.modelsChanged();
    QVERIFY(!tokens->property("known").toStringList().contains("pv_o/openai/gpt-6"));
    h.shot("mention-token-gone");
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// Pictures of the picker in the light look too, in a coordinator (its hint differs).
void SwitchboardTests::mentionPickerLight() {
    AppHarness h("http://127.0.0.1:1", "light");
    stubMentionModels(h.backend);
    h.backend.m_threads.insert("t0", QVariantMap{{"id", "t0"}, {"project_id", "p"}, {"kind", "orchestrator"}, {"status", "idle"}, {"model_id", "pv_w/claude-opus-5-5"}});
    h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Demo"}}};
    h.backend.m_projectId = "p";
    h.backend.m_threadId = "t0";
    QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
    QObject *pane = h.find("pane");
    emit h.backend.threadSelected();
    emit h.backend.threadChanged();
    QObject *input = pane->property("composer").value<QObject *>();
    QMetaObject::invokeMethod(input, "forceActiveFocus");
    h.type("start a reviewer on @");
    QTRY_VERIFY(pane->property("mentionListOpen").toBool());
    QTRY_VERIFY(h.texts().contains("The coordinator starts an agent on each model you mention")); // (once it fades in)
    h.shot("mention-picker-light");
    h.type("opus wo");
    QTRY_COMPARE(h.find("mentionList")->property("count").toInt(), 1);
    h.key(Qt::Key_Return);
    h.type("to check the diff");
    h.shot("mention-token-composer-light");
    // a short window: the list fits in the room above the composer
    h.view.resize(1000, 430);
    input->setProperty("text", "");
    h.type("@");
    QTRY_VERIFY(pane->property("mentionListOpen").toBool());
    QTest::qWait(300);
    QQuickItem *panel = qobject_cast<QQuickItem *>(h.find("mentionPanel"));
    QVERIFY(panel);
    QVERIFY2(panel->mapToScene(QPointF(0, 0)).y() >= 0, "the picker runs off the top");
    h.shot("mention-picker-short");
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// The look's themes, and ones whose selection is the colour of the panel it is on.
QHash<QString, QByteArray> SwitchboardTests::pickedThemes() {
    const QByteArray raised = QColor("#24283b").lighter(112).name().toLatin1(); // (Ui.raised of the dark palette)
    auto themes = lookThemes();
    themes.insert("selection is the panel", paletteToml("dark").replace("#283457", raised));
    themes.insert("selection and accent are the panel", paletteToml("dark").replace("#283457", raised).replace("#7aa2f7", raised));
    themes.insert("light, selection is the panel", paletteToml("light").replace("#ccd0da", QColor("#dce0e8").lighter(112).name().toLatin1()));
    return themes;
}

// The highlight on a row of a menu: an outline that reads on the panel, and words and icons that
// read on its fill.
void SwitchboardTests::pickedReads(QQuickItem *mark, QQuickItem *row, const QColor &panel, const QString &where) {
    const QObject *border = mark->property("border").value<QObject *>();
    const QColor edge = border->property("color").value<QColor>();
    QVERIFY2(border->property("width").toInt() >= 2, qPrintable(where));
    QVERIFY2(contrastOf(over(edge, panel), panel) >= 4.45, qPrintable(QString("%1: the outline %2 on %3").arg(where, edge.name(), panel.name())));
    QTRY_VERIFY2(mark->property("color").value<QColor>().alpha() > 0, qPrintable(where)); // (some ease to it)
    std::function<void(QQuickItem *)> read = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (!c->isVisible() || (c->inherits("QQuickRectangle") && c->property("color").value<QColor>().alpha() > 0)) // (a chip has a ground of its own: textReadsInEveryTheme)
                continue;
            const bool icon = QByteArray(c->metaObject()->className()).startsWith("Icon_");
            const auto ground = [&] { return over(mark->property("color").value<QColor>(), panel); };
            if ((icon || c->inherits("QQuickText")) && c->mapToItem(row, QPointF()).y() >= row->height() - mark->height())
                QTRY_VERIFY2(contrastOf(c->property("color").value<QColor>(), ground()) >= 4.45,
                             qPrintable(QString("%1: \"%2\" on %3").arg(where, c->property(icon ? "name" : "text").toString(), ground().name())));
            read(c);
        }
    };
    read(row);
}

// The row the arrows are on stands out in the @, / and # pickers in any theme, also in one whose
// selection (and accent) is the panel's own colour, and its words read.
void SwitchboardTests::pickedRowShowsInEveryTheme() {
    const auto themes = pickedThemes();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (auto it = themes.begin(); it != themes.end(); ++it) {
        QTemporaryDir dir;
        writeTheme(dir.path(), it.value());
        Theme theme(dir.path());
        AppHarness h("http://127.0.0.1:1");
        h.view.rootContext()->setContextProperty("theme", &theme);
        stubMentionModels(h.backend);
        h.backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"title", "Checkout speed"},
                                                    {"model_id", "pv_w/claude-opus-5-5"}});
        h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Storefront"}}}; // (not opened: the skills are the test's, no reply resets the list)
        h.backend.m_threadId = "t1";
        h.backend.m_artifacts = {QVariantMap{{"id", "ar_0000000001"}, {"title", "Checkout plan"}, {"kind", "plan"}, {"version", 3}, {"updated", now - 3 * 3600000}},
                                 QVariantMap{{"id", "ar_0000000002"}, {"title", "Release notes"}, {"kind", "markdown"}, {"version", 1}, {"updated", now - 60000}},
                                 QVariantMap{{"id", "ar_0000000003"}, {"title", "Login flow"}, {"kind", "mermaid"}, {"version", 2}, {"updated", now - 26 * 3600000}}};
        QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
        QObject *pane = h.find("pane");
        emit h.backend.threadSelected();
        emit h.backend.threadChanged();
        emit h.backend.artifactsChanged();
        QObject *input = pane->property("composer").value<QObject *>();
        QMetaObject::invokeMethod(input, "forceActiveFocus");
        const QColor panel = h.eval(pane, "Ui.raised").value<QColor>();
        for (const auto &[typed, name] : {std::pair("@", "mentionList"), std::pair("/", "slashList"), std::pair("#", "artifactRefList")}) {
            const QString where = it.key() + ", " + name;
            input->setProperty("text", "");
            h.type(typed);
            QQuickItem *list = nullptr;
            QTRY_VERIFY2((list = h.showing(name)) && list->property("count").toInt() > 1, qPrintable(where));
            if (QByteArray(typed) == "/") {
                h.eval(h.find("skillPicker"), "skills = [{ name: 'code-review', description: 'Review a change in depth', arguments: 'a branch or a pull request', source: 'project' }]");
                QTRY_COMPARE(list->property("count").toInt(), 3);
                h.key(Qt::Key_Down);
            }
            const int before = list->property("currentIndex").toInt();
            h.key(Qt::Key_Down);
            QVERIFY2(list->property("currentIndex").toInt() > before, qPrintable(where));
            QQuickItem *row = list->property("currentItem").value<QQuickItem *>(), *mark = list->property("highlightItem").value<QQuickItem *>();
            QVERIFY2(row && mark && mark->isVisible(), qPrintable(where));
            // on that row, from edge to edge (a "/" row's heading is above it)
            QTRY_COMPARE(mark->y() + mark->height(), row->y() + row->height());
            QCOMPARE(mark->width(), row->width());
            pickedReads(mark, row, panel, where);
            if (QTest::currentTestFailed())
                return;
            h.shot("picked-row-" + QString(it.key()).remove(',').replace(' ', '-') + "-" + name);
        }
        QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
    }
}

// The rows a menu lights (all: or could), on screen.
QList<QQuickItem *> SwitchboardTests::litRows(QQuickItem *in, bool all) {
    QList<QQuickItem *> out;
    if (!in->isVisible())
        return out;
    for (const QMetaObject *m = in->metaObject(); m; m = m->superClass())
        if (QByteArray(m->className()).startsWith("PickedRow_") && (all || in->property("lit").toBool())) {
            out << in;
            break;
        }
    for (QQuickItem *c : in->childItems())
        out << litRows(c, all);
    return out;
}

// An open menu of the pointer's alone: the row it is on is the one lit.
void SwitchboardTests::pointerLightsRows(QQuickWindow *w, QObject *popup) {
    auto *content = popup->property("contentItem").value<QQuickItem *>();
    const auto rows = litRows(content, true);
    QVERIFY(!rows.isEmpty());
    for (QQuickItem *row : rows) {
        QVERIFY(settledOn(*w, row));
        QTest::mouseMove(w, row->mapToScene(QPointF(row->width() / 3, row->height() / 2)).toPoint());
        if (row->property("off").toBool()) { // (a row that does nothing)
            QTRY_VERIFY(litRows(content).isEmpty());
            continue;
        }
        QTRY_COMPARE(litRows(content), QList<QQuickItem *>{row});
        QCOMPARE(row->property("border").value<QObject *>()->property("width").toInt(), 2);
    }
}

// The app's other menus light their row as the composer's pickers do: the arrows', one at a time.
void SwitchboardTests::menuRowsShowInEveryTheme() {
    MockGitHost host;
    host.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.path == "/connections")
            out = R"([{"id":"cn_1","kind":"github","name":"Work","account":"acme","ready":true}])";
        else if (r.path == "/connections/cn_1/repos")
            out = R"([{"name":"storefront","full_name":"acme/storefront","private":true,"description":"The shop","url":"https://example.com/storefront.git"},
                      {"name":"payments","full_name":"acme/payments","private":true,"description":"Cards and refunds","url":"https://example.com/payments.git"},
                      {"name":"docs","full_name":"acme/docs","private":false,"description":"Guides","url":"https://example.com/docs.git"}])";
        else
            out = r.path.endsWith("/events") || r.path.endsWith("/todos") || r.path.endsWith("/timers") ? "[]" : "{}";
        return true;
    };
    struct Menu {
        const char *name, *ready; // ready: open, and the keys go to it
    };
    const Menu menus[] = {{"select", "popup.opened"},
                          {"rowMenu", "menu.opened && menu.activeFocus"},
                          {"zones", "pop.opened && filter.activeFocus"},
                          {"usage", "pop.opened && list.activeFocus"},
                          {"chatOverflow", "menu.opened && menu.activeFocus"},
                          {"repos", "opened && search.activeFocus && repos.length === 3"}};
    const auto themes = pickedThemes();
    for (auto it = themes.begin(); it != themes.end(); ++it) {
        QTemporaryDir dir;
        writeTheme(dir.path(), it.value());
        Theme theme(dir.path());
        AppHarness h(host.url(), "dark", 1100, 760);
        h.view.rootContext()->setContextProperty("theme", &theme);
        stubMentionModels(h.backend);
        h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Storefront"}}};
        h.backend.m_project = {{"id", "p"}, {"name", "Storefront"}};
        h.backend.m_projectId = "p";
        h.backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "running"}, {"title", "Checkout speed"},
                                                    {"model_id", "pv_w/claude-opus-5-5"}});
        QVERIFY2(h.load("import QtQuick\nItem {\n"
                        "  Column { x: 20; y: 20; spacing: 20\n"
                        "    Select { objectName: \"select\"; width: 240; model: [\"Storefront\", \"Payments\", \"Docs\", \"Search\"]; counts: [3, 1, 12, 4] }\n"
                        "    RowMenu { objectName: \"rowMenu\"; x: 220; items: [{ key: \"test\", icon: \"refresh-cw\", label: \"Re-test\" }, { key: \"edit\", icon: \"pencil\", label: \"Edit\" },"
                        " { key: \"delete\", icon: \"trash-2\", label: \"Remove\" }] }\n"
                        "    ZoneSelect { objectName: \"zones\"; zone: \"Europe/Sofia\" }\n"
                        "    UsageFilter { objectName: \"usage\"; glyph: \"bot\"; all: \"All models\"; picked: [\"b\"]; options: [{ id: \"a\", name: \"Opus 5.5\", note: \"Work\" }, { id: \"b\", name: \"Haiku 5\", note: \"Personal\" }] }\n"
                        "  }\n"
                        "  ChatPane { objectName: \"pane\"; x: 400; width: parent.width - 400; height: parent.height }\n"
                        "  RepoPicker { objectName: \"repos\" }\n}"),
                 qPrintable(h.warnings.join("\n")));
        QObject *pane = h.find("pane");
        h.backend.selectThread("t1");
        QTRY_VERIFY(!h.backend.historyLoading());
        const QColor panel = h.eval(pane, "Ui.raised").value<QColor>();
        for (const Menu &m : menus) {
            const QString where = it.key() + ", " + m.name;
            QObject *menu = h.find(m.name);
            QVERIFY2(menu, qPrintable(where));
            if (auto *button = qobject_cast<QQuickItem *>(menu))
                h.click(button);
            else
                QMetaObject::invokeMethod(menu, "open");
            QTRY_VERIFY2(h.eval(menu, m.ready).toBool(), qPrintable(where));
            QQuickItem *was = nullptr;
            for (int i = 0; i < 2; ++i) {
                if (i > 0 || litRows(h.view.contentItem()).isEmpty())
                    h.key(Qt::Key_Down);
                QList<QQuickItem *> lit;
                QTRY_VERIFY2((lit = litRows(h.view.contentItem())).size() == 1, qPrintable(QString("%1: %2 rows lit").arg(where).arg(lit.size())));
                QQuickItem *mark = lit[0], *row = mark;
                if (QByteArray(m.name) == "zones") { // (one highlight, sliding to its row)
                    row = h.eval(menu, "list.currentItem").value<QQuickItem *>();
                    QVERIFY2(row && row != was, qPrintable(where));
                    QTRY_COMPARE(mark->y(), row->y());
                } else {
                    QVERIFY2(mark != was, qPrintable(where));
                    if (mark->parentItem()->inherits("QQuickItemDelegate"))
                        row = mark->parentItem();
                }
                was = row;
                pickedReads(mark, row, panel, where);
                if (QTest::currentTestFailed())
                    return;
            }
            h.shot("menu-row-" + QString(it.key()).remove(',').replace(' ', '-') + "-" + m.name);
            h.key(Qt::Key_Escape);
            QTRY_VERIFY2(litRows(h.view.contentItem()).isEmpty(), qPrintable(where));
        }
        QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
    }
}

// One row is lit, the last that the keys or the pointer went to; a list that scrolls under a
// pointer at rest doesn't take it from the keys.
void SwitchboardTests::menuRowsFollowKeysAndPointer() {
    AppHarness h("http://127.0.0.1:1");
    QVERIFY2(h.load("import QtQuick\nItem { UsageFilter { objectName: \"usage\"; x: 20; y: 20; all: \"All models\"; options: Array.from({ length: 30 }, (_, i) => ({ id: \"m\" + i, name: \"Model \" + i })) } }"),
             qPrintable(h.warnings.join("\n")));
    auto *filter = qobject_cast<QQuickItem *>(h.find("usage"));
    h.click(filter);
    QTRY_VERIFY(h.eval(filter, "pop.opened && list.activeFocus").toBool());
    const auto lit = [&] { // the lit row's place in the list, -1: none or several
        const auto rows = litRows(h.view.contentItem());
        return rows.size() == 1 ? rows[0]->property("index").toInt() : -1;
    };
    QTRY_COMPARE(lit(), 0);
    auto *fifth = h.eval(filter, "list.itemAtIndex(4)").value<QQuickItem *>();
    QVERIFY(fifth && settledOn(h.view, fifth));
    QTest::mouseMove(&h.view, fifth->mapToScene(QPointF(fifth->width() / 2, fifth->height() / 2)).toPoint());
    QTRY_COMPARE(lit(), 4);
    for (int i = 5; i <= 20; ++i) {
        h.key(Qt::Key_Down);
        QTRY_COMPARE(lit(), i);
    }
    auto *last = h.eval(filter, "list.currentItem").value<QQuickItem *>();
    QTRY_VERIFY(h.eval(filter, "list.currentItem.y + list.currentItem.height <= list.contentY + list.height").toBool()); // (scrolled to it)
    QVERIFY(settledOn(h.view, last));
    QCOMPARE(lit(), 20);
    QTest::mouseMove(&h.view, last->mapToScene(QPointF(last->width() / 2, last->height() / 2 - last->height())).toPoint());
    QTRY_COMPARE(lit(), 19);
    // the wheel: the row that comes under the pointer
    const QPointF at = last->mapToScene(QPointF(last->width() / 2, last->height() / 2 - last->height()));
    QWheelEvent wheel(at, h.view.mapToGlobal(at), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&h.view, &wheel);
    QTRY_VERIFY(lit() >= 0 && lit() < 19);
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// The time zone list opens inside the window and beside its field, at the smallest window too:
// over the field, the pointer that opened it would pick a row.
void SwitchboardTests::zoneListKeepsClearOfItsField() {
    const QString zone = Schedule::zones().last(); // (the whole list is there, however many the system knows)
    for (const auto &[height, y] : {std::pair(800, 20), std::pair(800, 660), std::pair(560, 260), std::pair(560, 500)}) {
        const QString where = QString("a field at %1 of %2").arg(y).arg(height);
        AppHarness h("http://127.0.0.1:1", "dark", 1000, height);
        QVERIFY2(h.load("import QtQuick\nItem { ZoneSelect { objectName: \"zones\"; x: 20; y: " + QByteArray::number(y) + "; zone: \"" + zone.toUtf8() + "\"; onPicked: (z) => zone = z } }"),
                 qPrintable(h.warnings.join("\n")));
        auto *zones = qobject_cast<QQuickItem *>(h.find("zones"));
        h.click(zones);
        QTRY_VERIFY2(h.eval(zones, "pop.opened && filter.activeFocus").toBool(), qPrintable(where));
        auto *list = h.eval(zones, "pop.contentItem.parent").value<QQuickItem *>();
        QVERIFY(list && settledOn(h.view, list));
        const QRectF at = list->mapRectToScene(QRectF(0, 0, list->width(), list->height()));
        QVERIFY2(at.top() >= 0 && at.bottom() <= height, qPrintable(where));
        QVERIFY2(!at.intersects(zones->mapRectToScene(QRectF(0, 0, zones->width(), zones->height()))), qPrintable(where));
        QCOMPARE(h.eval(zones, "list.model[list.currentIndex]").toString(), zone);
        h.key(Qt::Key_Return);
        QTRY_VERIFY2(!h.eval(zones, "pop.visible").toBool(), qPrintable(where));
        QCOMPARE(zones->property("zone").toString(), zone);
        QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
    }
}

// In the transcript, a message's @model tokens (its mentions' snapshot) are coloured in
// its bubble, a removed model's muted; the text stays plain (markup is shown as typed).
// A change of effort is a one-line notice.
void SwitchboardTests::mentionTranscript() {
    ChatModel m;
    const QVariantList mentions{QVariantMap{{"model_id", "pv_p/claude-opus-5-5"}, {"text", "@Claude Opus 5.5 · Personal"}, {"label", "Claude Opus 5.5"},
                                            {"provider_id", "pv_p"}, {"provider", "Personal"}},
                                QVariantMap{{"model_id", "pv_x/gone"}, {"text", "@Old Model"}, {"label", "Old Model"}, {"provider_id", "pv_x"}, {"provider", "Lab"}}};
    m.apply(ev(1, "user_message", {{"text", "Have @Claude Opus 5.5 · Personal and @Old Model review <b>this</b>"}, {"mentions", mentions}}));
    QCOMPARE(m.items()[0].meta.value("mentions").toList(), mentions);
    m.apply(ev(2, "effort", {{"from", ""}, {"to", "high"}, {"model_id", "pv_w/claude-opus-5-5"}}));
    m.apply(ev(3, "effort", {{"from", "high"}, {"to", "xhigh"}, {"model_id", "pv_w/claude-opus-5-5"}}));
    m.apply(ev(4, "effort", {{"from", "xhigh"}, {"to", ""}, {"model_id", "pv_w/claude-opus-5-5"}}));
    QCOMPARE(m.items()[1].title, QString("Effort set to high"));
    QCOMPARE(m.items()[2].title, QString("Effort set to extra high"));
    QCOMPARE(m.items()[3].title, QString("Effort set to the default"));
    QCOMPARE(m.items()[1].meta.value("icon").toString(), QString("effort"));
    // (the lean history the app caches keeps them)
    QCOMPARE(Backend::leanEvent(ev(1, "user_message", {{"text", "x"}, {"mentions", mentions}})).value("payload").toMap().value("mentions").toList(), mentions);

    for (const QString look : {"dark", "light"}) {
        AppHarness h("http://127.0.0.1:1", look, 760, 260);
        stubMentionModels(h.backend);
        h.backend.m_chat.apply(ev(1, "user_message", {{"text", "Have @Claude Opus 5.5 · Personal and @Old Model review <b>this</b>"}, {"mentions", mentions}}));
        h.backend.m_chat.apply(ev(2, "effort", {{"from", ""}, {"to", "high"}, {"model_id", "pv_w/claude-opus-5-5"}}));
        QVERIFY2(h.load("Rectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.topMargin: 20; model: backend.chat; delegate: MessageDelegate { columnWidth: 720 } } }"),
                 qPrintable(h.warnings.join("\n")));
        QQuickItem *bubble = nullptr;
        QTRY_VERIFY((bubble = h.showing("userText")));
        QCOMPARE(bubble->property("textFormat").toInt(), 0); // PlainText: "<b>" shows as typed
        QVERIFY(h.texts().contains("<b>this</b>"));
        QVERIFY(h.texts().contains("Effort set to high"));
        QObject *styled = bubble->parentItem()->findChild<QObject *>("userMentions"); // (in a delegate: through the bubble)
        QVERIFY(styled);
        QStringList placed;
        for (const auto &v : styled->property("mentions").toList())
            placed << v.toMap().value("text").toString() + "@" + v.toMap().value("start").toString();
        QCOMPARE(placed, QStringList({"@Claude Opus 5.5 · Personal@5", "@Old Model@37"}));
        QVERIFY(!styled->property("known").toStringList().contains("pv_x/gone")); // (drawn muted)
        h.shot("mention-bubble-" + look);
        QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
    }
}

// Opt-in, against a real (scratch) server: SB_LIVE_SERVER is its address, with two
// self-hosted providers "Lab A" and "Lab B" serving qwen3-coder each, and a project
// whose main chat is open. Mentions, a refused send, rename and the project's effort,
// all through the real API. (Run it against a server with a fake docker.)
void SwitchboardTests::mentionsLive() {
    const QString url = qEnvironmentVariable("SB_LIVE_SERVER");
    if (url.isEmpty())
        QSKIP("set SB_LIVE_SERVER to a scratch server");
    AppHarness h(url, "dark", 1100, 760);
    QString toasts;
    QObject::connect(&h.backend, &Backend::toast, [&](const QString &m) { toasts += m + "\n"; });
    h.backend.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!h.backend.m_threadId.isEmpty() && h.backend.m_models.size() >= 4 && h.backend.m_providers.size() >= 2, 10000);
    QString labA, labB;
    for (const auto &p : h.backend.m_providers) {
        if (p.toMap().value("name") == "Lab A") labA = p.toMap().value("id").toString();
        if (p.toMap().value("name") == "Lab B") labB = p.toMap().value("id").toString();
    }
    QVERIFY(!labA.isEmpty() && !labB.isEmpty());
    // the main chat on Lab A's qwen
    bool done = false;
    h.backend.call("PATCH", "/threads/" + h.backend.m_threadId, QVariantMap{{"model_id", labA + "/qwen3-coder"}}, [&](const QString &, const QVariant &) { done = true; });
    QTRY_VERIFY(done);
    QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } ModelPicker { objectName: \"mp\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *pane = h.find("pane");
    emit h.backend.threadSelected();
    QObject *input = pane->property("composer").value<QObject *>();
    QObject *tokens = pane->property("mentions").value<QObject *>();
    QMetaObject::invokeMethod(input, "forceActiveFocus");
    h.type("@qwen");
    QTRY_COMPARE(h.find("mentionList")->property("count").toInt(), 2);
    QVERIFY(h.texts().contains("LAB A") && h.texts().contains("LAB B"));
    h.shot("live-mention-picker");
    h.key(Qt::Key_Down);
    h.key(Qt::Key_Return);
    QCOMPARE(input->property("text").toString(), QString("@qwen3-coder · Lab B "));
    const QString ask = "review plan " + QString::number(QDateTime::currentSecsSinceEpoch() % 100000); // (this run's)
    h.type(ask);
    h.key(Qt::Key_Return); // sent: the coordinator gets it
    QTRY_COMPARE(input->property("text").toString(), QString());
    QQuickItem *bubble = nullptr;
    auto newest = [&] { // (the chat may hold earlier runs' messages)
        bubble = nullptr;
        for (QQuickItem *i : itemsNamed(h.view.contentItem(), "userText"))
            if (i->isVisible() && i->property("text").toString() == "@qwen3-coder · Lab B " + ask) bubble = i;
        return bubble != nullptr;
    };
    QTRY_VERIFY_WITH_TIMEOUT(newest(), 5000);
    QObject *styled = bubble->parentItem()->findChild<QObject *>("userMentions");
    QTRY_COMPARE(styled->property("mentions").toList().size(), 1);
    QCOMPARE(styled->property("mentions").toList()[0].toMap().value("model_id").toString(), labB + "/qwen3-coder");
    h.shot("live-mention-sent");

    // its account removed meanwhile (another device): the send is refused, the text kept
    h.type("then @gpt");
    QTRY_COMPARE(h.find("mentionList")->property("count").toInt(), 1);
    h.key(Qt::Key_Return);
    h.type("checks it");
    done = false;
    h.backend.call("DELETE", "/providers/" + labB, {}, [&](const QString &, const QVariant &) { done = true; });
    QTRY_VERIFY(done);
    h.key(Qt::Key_Return);
    QTRY_VERIFY_WITH_TIMEOUT(toasts.isEmpty() == false || input->property("text").toString() != "", 5000);
    QTRY_COMPARE(input->property("text").toString(), QString("then @gpt-oss-120b checks it"));
    QCOMPARE(tokens->property("mentions").toList().size(), 1);
    h.backend.refresh(); // (the models now: the token is drawn gone)
    QTRY_VERIFY(!tokens->property("known").toStringList().contains(labB + "/gpt-oss-120b"));
    h.shot("live-mention-refused");

    // effort on a model without levels: no row, and the server refuses one
    QObject *mp = h.find("mp");
    QMetaObject::invokeMethod(mp, "open");
    QTRY_VERIFY(mp->property("opened").toBool());
    QVERIFY(h.showing("effortBox") == nullptr);
    QMetaObject::invokeMethod(mp, "close");
    toasts.clear();
    h.backend.setEffort("high");
    QTRY_VERIFY(!toasts.isEmpty());
    qInfo("server on an effort for a model without levels: %s", qPrintable(toasts.trimmed()));

    // rename through Settings → Models: a name taken on the server (not yet in this list)
    // comes back as its error; then a free one
    AppHarness s(url, "dark", 900, 700);
    s.backend.refresh();
    QTRY_VERIFY(s.backend.m_providers.size() >= 1);
    QVERIFY(s.load("Rectangle { color: Ui.bg; Flickable { anchors.fill: parent; anchors.margins: 20; contentHeight: mp.implicitHeight; ModelsPane { id: mp; objectName: \"mp\"; width: parent.width } } }"));
    done = false;
    s.backend.call("POST", "/providers", QVariantMap{{"name", "Lab C"}, {"kind", "openai-compatible"}, {"base_url", "http://127.0.0.1:7793/v1"}, {"api_key", ""}},
                   [&](const QString &, const QVariant &) { done = true; });
    QTRY_VERIFY(done);
    QObject *pane2 = s.find("mp");
    QVariantMap a;
    for (const auto &p : s.backend.m_providers)
        if (p.toMap().value("id") == labA) a = p.toMap();
    pane2->setProperty("renaming", labA);
    QTRY_VERIFY(s.showing("providerRenameField"));
    s.showing("providerRenameField")->setProperty("text", "Lab C");
    s.click(s.showing("providerRenameSave"));
    QTRY_VERIFY_WITH_TIMEOUT(s.showing("providerRenameError") != nullptr, 5000);
    qInfo("server on a taken name: %s", qPrintable(s.showing("providerRenameError")->property("text").toString()));
    s.shot("live-provider-rename-taken");
    QMetaObject::invokeMethod(pane2, "rename", Q_ARG(QVariant, a), Q_ARG(QVariant, "Lab A team"));
    QTRY_COMPARE_WITH_TIMEOUT(pane2->property("renaming").toString(), QString(), 5000);
    QTRY_VERIFY(s.texts().contains("Lab A team"));
    QVariant got;
    done = false;
    s.backend.call("GET", "/providers", {}, [&](const QString &, const QVariant &d) { got = d; done = true; });
    QTRY_VERIFY(done);
    QVERIFY(QJsonDocument::fromVariant(got).toJson().contains("\"Lab A team\""));

    // the project's default effort, saved with the form
    AppHarness d(url, "dark", 1100, 760);
    d.backend.refresh();
    QTRY_VERIFY(!d.backend.m_project.isEmpty() && !d.backend.m_models.isEmpty());
    QVERIFY(d.load("Item { ProjectDialog { objectName: \"pd\" } }"));
    QObject *pd = d.find("pd");
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QObject *effort = d.find("defaultEffort");
    const int max = asVariant(effort->property("keys")).toStringList().indexOf("max");
    QVERIFY(max > 0);
    QMetaObject::invokeMethod(effort, "activated", Q_ARG(int, max));
    QVariant draft;
    QMetaObject::invokeMethod(pd, "body", Q_RETURN_ARG(QVariant, draft));
    QCOMPARE(draft.toMap().value("default_effort").toString(), QString("max"));
    QMetaObject::invokeMethod(pd, "save");
    QTRY_VERIFY_WITH_TIMEOUT(!pd->property("saving").toBool(), 5000);
    QCOMPARE(pd->property("err").toString(), QString());
    done = false;
    d.backend.call("GET", "/projects/" + d.backend.m_projectId, {}, [&](const QString &, const QVariant &v) { got = v; done = true; });
    QTRY_VERIFY(done);
    QCOMPARE(got.toMap().value("project").toMap().value("default_effort").toString(), QString("max"));
}

// The review's composer cases: a failed send lands in the chat it was sent to, never the
// open one; "@word" text that wasn't typed now (a draft, a restore) opens no list and
// leaves Up and Down alone, nor does a query with spaces that matches nothing; the
// highlighted model survives the models reloading; a mention of a model that's gone
// holds the message back; drafts of deleted chats go.
void SwitchboardTests::mentionComposerReview() {
    MockGitHost host;
    host.delayMs = 300; // (time to change chats before the answer)
    host.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.method == "POST" && req.path == "/threads/t1/messages") {
            status = 400;
            body = R"({"error":"mention one model: outside the coordinator, @ asks one model at a time"})";
            return true;
        }
        return false;
    };
    AppHarness h(host.url());
    stubMentionModels(h.backend);
    for (const char *id : {"t1", "t2"})
        h.backend.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"title", id},
                                                  {"model_id", "pv_w/claude-opus-5-5"}});
    h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Demo"}}};
    h.backend.m_projectId = "p";
    h.backend.m_threadId = "t1";
    QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
    QObject *pane = h.find("pane");
    emit h.backend.threadSelected();
    QObject *input = pane->property("composer").value<QObject *>();
    QObject *tokens = pane->property("mentions").value<QObject *>();
    QMetaObject::invokeMethod(input, "forceActiveFocus");
    auto open = [&] { return pane->property("mentionListOpen").toBool(); };
    auto text = [&] { return input->property("text").toString(); };
    auto openChat = [&](const char *id) { h.backend.m_threadId = id; emit h.backend.threadSelected(); emit h.backend.threadChanged(); QTest::qWait(5); };
    auto mentions = [&] { return tokens->property("mentions").toList(); };

    // a failed send, answered after the user moved to another chat
    h.type("@haiku");
    QTRY_VERIFY(open());
    h.key(Qt::Key_Return);
    h.type("and @gpt");
    QTRY_VERIFY(open());
    h.key(Qt::Key_Return);
    h.key(Qt::Key_Return, {}, false); // sent (and the chat changed before the answer)
    QCOMPARE(text(), QString());
    openChat("t2");
    QTRY_COMPARE(host.count("POST", "/threads/t1/messages"), 1);
    QTest::qWait(500); // (the refusal arrives)
    QCOMPARE(text(), QString());      // not into this chat
    QVERIFY(mentions().isEmpty());
    openChat("t1");                    // but back in its own
    QCOMPARE(text(), QString("@Claude Haiku 5 and @GPT-6"));
    QCOMPARE(mentions().size(), 2);
    // ("@word" there now wasn't typed: no list, Up and Down move in the text)
    QVERIFY(!open());
    input->setProperty("text", "");

    // text with an @ set at once (not typed): no list
    input->setProperty("text", "hi @cla");
    input->setProperty("cursorPosition", 7);
    QTest::qWait(20);
    QVERIFY(!open());
    input->setProperty("text", "");
    // a query with spaces matching nothing: no list, and Up/Down aren't taken
    h.type("line one");
    h.key(Qt::Key_Return, Qt::ShiftModifier);
    h.type("@zz yy");
    QTest::qWait(20);
    QVERIFY(!open());
    const int before = input->property("cursorPosition").toInt();
    h.key(Qt::Key_Up);
    QVERIFY(input->property("cursorPosition").toInt() < before);
    input->setProperty("text", "");

    // the highlighted model, kept when the models reload
    h.type("@");
    QTRY_VERIFY(open());
    h.key(Qt::Key_Down);
    h.key(Qt::Key_Down);
    QObject *picker = h.find("mentionList");
    const int idx = picker->property("currentIndex").toInt();
    QCOMPARE(idx, 3); // (from the first model, after the Color row)
    h.backend.m_models = QVariantList(h.backend.m_models); // (the same models, loaded again)
    emit h.backend.modelsChanged();
    QTest::qWait(20);
    QCOMPARE(picker->property("currentIndex").toInt(), idx);
    h.type("c"); // a new query: the first model again (after the Color row)
    QTRY_COMPARE(picker->property("currentIndex").toInt(), 1);
    h.key(Qt::Key_Escape);
    input->setProperty("text", "");

    // a mention of a model that's gone holds the message back, with a note
    h.type("@gpt");
    QTRY_VERIFY(open());
    h.key(Qt::Key_Return);
    h.type("go");
    QVariantList left;
    for (const auto &m : h.backend.m_models)
        if (m.toMap().value("id") != "pv_o/openai/gpt-6") left << m;
    h.backend.m_models = left;
    h.backend.m_modelsLoaded = true;
    emit h.backend.modelsChanged();
    QTRY_VERIFY(pane->property("goneMention").toBool());
    QVERIFY(h.texts().contains("A mentioned model is gone: replace it to send"));
    const int posts = host.count("POST", "/threads/t1/messages");
    h.key(Qt::Key_Return);
    QTest::qWait(400);
    QCOMPARE(host.count("POST", "/threads/t1/messages"), posts);
    QCOMPARE(text(), QString("@GPT-6 go"));
    h.shot("mention-gone-blocks-send");
    // loaded with none left: every token's model is gone; before they're loaded, none is
    h.backend.m_models = QVariantList();
    emit h.backend.modelsChanged();
    QCoreApplication::processEvents();
    QVERIFY(pane->property("goneMention").toBool());
    h.backend.m_modelsLoaded = false;
    emit h.backend.modelsChanged();
    QTRY_VERIFY(!pane->property("goneMention").toBool());
    QVERIFY(!h.texts().contains("A mentioned model is gone: replace it to send"));
    h.backend.m_models = left;
    h.backend.m_modelsLoaded = true;
    emit h.backend.modelsChanged();
    QTRY_VERIFY(pane->property("goneMention").toBool());

    // drafts of deleted chats go (and a chat deleted while open keeps none)
    openChat("t2");
    h.type("draft for t2");
    openChat("t1");
    QVERIFY(h.eval(pane, "drafts.t2 !== undefined").toBool());
    h.backend.m_threads.remove("t2");
    emit h.backend.threadsChanged();
    QVERIFY(h.eval(pane, "drafts.t2 === undefined").toBool());
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}
