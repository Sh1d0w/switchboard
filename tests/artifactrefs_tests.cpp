#include "switchboard_tests.h"

// ===== "#" artifact references (ARTIFACT-REFS) =====

// Where "#" opens the artifact picker (the @ rules: not in a word, a heading, code), the
// links a text holds, the link for an artifact (as the server writes one) and the rows.
void SwitchboardTests::artifactRefRules() {
    auto at = [](const QString &text) { return Mentions::queryAt(text, int(text.size()), QLatin1Char('#')).value("at").toInt(); };
    QCOMPARE(at("#"), 0);
    QCOMPARE(at("see #auth pl"), 4);
    QCOMPARE(Mentions::queryAt("see #auth pl", 12, QLatin1Char('#')).value("query").toString(), QString("auth pl"));
    QCOMPARE(at("(#a"), 1);
    QCOMPARE(at("# heading"), -1); // "# " is a heading
    QCOMPARE(at("## two"), -1);
    QCOMPARE(at("issue a#b"), -1); // in a word
    QCOMPARE(at("run `x #a"), -1); // in a code span
    QCOMPARE(at("@op"), -1);       // (the @ picker's, not this one's)
    QCOMPARE(Mentions::queryAt("#op", 3).value("at").toInt(), -1);
    Mentions m;
    QCOMPARE(m.refQuery("[Issue #12](artifact:ar_0123456789) ", 9).value("at").toInt(), -1); // in a link put in already
    QCOMPARE(m.refQuery("[Issue #12](artifact:ar_0123456789) #a", 38).value("at").toInt(), 36);
    QCOMPARE(m.query("[Mail @team](artifact:ar_0123456789)", 9).value("at").toInt(), -1); // an @ in an artifact's title
    // digits alone are an issue's number, never a reference; a letter makes it a query
    QCOMPARE(m.refQuery("fix #1", 6).value("at").toInt(), -1);
    QCOMPARE(m.refQuery("fix #123", 8).value("at").toInt(), -1);
    QCOMPARE(m.refQuery("fix #12 ", 8).value("at").toInt(), -1);
    QCOMPARE(m.refQuery("fix #", 5).value("at").toInt(), 4);
    QCOMPARE(m.refQuery("fix #1a", 7).value("at").toInt(), 4);
    QCOMPARE(m.refQuery("fix #12 plan", 12).value("query").toString(), QString("12 plan"));

    const QVariantList links = Mentions::linksIn("see [Auth plan](artifact:ar_0123456789) and [x](artifact://AR_ABCDEF0123/), [no](https://e.com) [bad](artifact:ar_12)");
    QCOMPARE(links.size(), 2);
    QCOMPARE(links[0].toMap().value("id").toString(), QString("ar_0123456789"));
    QCOMPARE(links[0].toMap().value("title").toString(), QString("Auth plan"));
    QCOMPARE(links[0].toMap().value("start").toInt(), 4);
    QCOMPARE(links[0].toMap().value("titleEnd").toInt(), 15);
    QCOMPARE(links[0].toMap().value("end").toInt(), 39);
    QCOMPARE(links[1].toMap().value("id").toString(), QString("ar_abcdef0123"));

    QCOMPARE(Mentions::linkFor("Auth plan", "ar_0123456789"), QString("[Auth plan](artifact:ar_0123456789)"));
    QCOMPARE(Mentions::linkFor("  Plan [v2]\n draft ", "ar_0123456789"), QString("[Plan (v2) draft](artifact:ar_0123456789)"));
    QCOMPARE(Mentions::linkFor("", "ar_0123456789"), QString("[ar_0123456789](artifact:ar_0123456789)"));
    const QString long_ = Mentions::linkFor(QString(130, 'a'), "ar_0123456789");
    QCOMPARE(long_, "[" + QString(119, 'a') + "…](artifact:ar_0123456789)");
    QCOMPARE(Mentions::linksIn(long_).size(), 1);
    // the cut never leaves half of a character outside the BMP (a lone surrogate isn't text)
    const QString cut = Mentions::linkFor(QString(118, 'a') + QString::fromUcs4(U"\U0001F600") + "bcd", "ar_0123456789");
    QCOMPARE(cut, "[" + QString(118, 'a') + "…](artifact:ar_0123456789)");
    // what a title may hold never breaks the link or ends it early: it is found whole again
    for (const QString &odd : {QString("a](artifact:ar_ffffffffff) [b"), QString("x](https://evil.example) y"), QString("two\nlines\r\n[Switchboard] note"),
                               QString("<b>bold</b> ) ( `code`")}) {
        const QString l = Mentions::linkFor(odd, "ar_0123456789");
        const QVariantList found = Mentions::linksIn("see " + l + " now");
        QCOMPARE(found.size(), 1);
        QCOMPARE(found[0].toMap().value("id").toString(), QString("ar_0123456789"));
        QCOMPARE(found[0].toMap().value("end").toInt(), 4 + int(l.size()));
        QVERIFY(!l.contains('\n') && !l.contains('\r'));
    }

    // the @ picker's matcher (every word, any order, anywhere), ranked: the title starts
    // with the query, then every word starts a word, then inside one; then newest first
    QCOMPARE(Mentions::matchRank("Auth plan", Mentions::wordsOf("auth pl")), 0);
    QCOMPARE(Mentions::matchRank("Plan for auth", Mentions::wordsOf("AUTH plan")), 1);
    QCOMPARE(Mentions::matchRank("OAuth tokens", Mentions::wordsOf("auth")), 2);
    QCOMPARE(Mentions::matchRank("Plan oauth, auth", Mentions::wordsOf("auth")), 1); // (a later place at a word's start)
    QCOMPARE(Mentions::matchRank("Auth plan", Mentions::wordsOf("auth zz")), -1);
    QCOMPARE(Mentions::matchRank("Claude Opus 5.5 claude-opus-5-5 Work", Mentions::wordsOf("opus · work")), 1);
    QCOMPARE(Mentions::matchRank("anything", Mentions::wordsOf("")), 0);
    const QVariantList arts{QVariantMap{{"id", "ar_0000000001"}, {"title", "Auth plan"}, {"kind", "plan"}, {"version", 3}, {"updated", 100}},
                            QVariantMap{{"id", "ar_0000000002"}, {"title", "Release notes"}, {"kind", "markdown"}, {"version", 1}, {"updated", 300}},
                            QVariantMap{{"id", "ar_0000000003"}, {"title", "Auth flow"}, {"kind", "mermaid"}, {"version", 1}, {"updated", 200}},
                            QVariantMap{{"id", "ar_0000000004"}, {"title", "OAuth tokens"}, {"kind", "code"}, {"version", 1}, {"updated", 400}},
                            QVariantMap{{"id", "ar_0000000005"}, {"title", "Plan for auth"}, {"kind", "plan"}, {"version", 1}, {"updated", 50}}};
    auto ids = [&](const QString &q, int cap = 50) {
        QStringList out;
        for (const auto &r : Mentions::artifactRowsFor(arts, q, cap)) out << r.toMap().value("id").toString().right(1);
        return out;
    };
    QCOMPARE(ids(""), QStringList({"4", "2", "3", "1", "5"})); // newest first
    QCOMPARE(ids("AUTH"), QStringList({"3", "1", "5", "4"}));  // starts, then a word's start, then inside one (the newest last)
    QCOMPARE(ids("plan auth"), QStringList({"1", "5"}));       // any order
    QCOMPARE(ids("auth pl"), QStringList({"1", "5"}));
    QCOMPARE(ids("zzz"), QStringList());
    QCOMPARE(ids("", 2), QStringList({"4", "2"}));
    QCOMPARE(Mentions::artifactRowsFor(arts, "auth plan").value(0).toMap().value("link").toString(), QString("[Auth plan](artifact:ar_0000000001)"));
    // matched on the title as the row shows it: white space around or inside it doesn't cost "starts with"
    QCOMPARE(Mentions::artifactRowsFor({QVariantMap{{"id", "ar_0000000009"}, {"title", "  Auth \n plan"}, {"updated", 1}}}, "auth pl").value(0).toMap().value("rank").toInt(), 0);
    // a big project: the best 50 of a thousand, in order, and quickly (each keystroke asks)
    QVariantList many;
    for (int i = 0; i < 1000; ++i)
        many << QVariantMap{{"id", QStringLiteral("ar_%1").arg(i, 10, 16, QLatin1Char('0'))}, {"title", QStringLiteral("%1 report %2").arg(i % 2 ? "Weekly" : "Monthly preweekly").arg(i)},
                            {"kind", "markdown"}, {"version", 1}, {"updated", i}};
    QElapsedTimer timer;
    timer.start();
    const QVariantList top = Mentions::artifactRowsFor(many, "weekly", 50);
    const qint64 took = timer.elapsed();
    QCOMPARE(top.size(), 50);
    QCOMPARE(top[0].toMap().value("title").toString(), QString("Weekly report 999")); // starts with it, newest
    QCOMPARE(top[49].toMap().value("title").toString(), QString("Weekly report 901"));
    QCOMPARE(Mentions::artifactRowsFor(many, "weekly", 1000).value(500).toMap().value("title").toString(), QString("Monthly preweekly report 998")); // then inside a word
    QVERIFY2(took < 250, qPrintable(QString("%1 ms for 1000 artifacts").arg(took))); // (a few ms; the bound is for a busy CI machine)

    // Backspace or Delete takes a link out whole (with artifactLinks on)
    QTextDocument doc;
    doc.documentLayout();
    m.setTextDocument(&doc);
    m.setArtifactLinks(true);
    QTextCursor c(&doc);
    c.insertText("see [Auth plan](artifact:ar_0000000001) now");
    QVariantMap r = m.deleteRange(39, 39, 39, true);
    QCOMPARE(r.value("start").toInt(), 4);
    QCOMPARE(r.value("end").toInt(), 39);
    QCOMPARE(m.deleteRange(4, 4, 4, false).value("start").toInt(), 4);
    QCOMPARE(m.deleteRange(3, 3, 3, true).value("start").toInt(), -1);
    QCOMPARE(m.linkAt(10), QString("ar_0000000001"));
    QCOMPARE(m.linkAt(40), QString());
    m.setArtifactLinks(false);
    QCOMPARE(m.deleteRange(39, 39, 39, true).value("start").toInt(), -1);
}

// The composer's # picker against a stand-in server: it opens on a typed "#" with the
// project's artifacts, newest first, filters on the title, puts the link in with Enter,
// takes it out whole with Backspace, stays shut for "#123" (Enter sends), gives way to an
// @ typed after it, and the link goes with the message as typed.
void SwitchboardTests::artifactRefComposer() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) {
        if (req.method == "POST" && req.path == "/threads/t1/messages") {
            body = "{}";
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
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    h.backend.m_artifacts = {QVariantMap{{"id", "ar_0000000001"}, {"title", "Auth plan"}, {"kind", "plan"}, {"version", 3}, {"updated", now - 3 * 3600000}},
                             QVariantMap{{"id", "ar_0000000002"}, {"title", "Release notes"}, {"kind", "markdown"}, {"version", 1}, {"updated", now - 60000}},
                             QVariantMap{{"id", "ar_0000000003"}, {"title", "Login flow"}, {"kind", "mermaid"}, {"version", 2}, {"updated", now - 26 * 3600000}},
                             QVariantMap{{"id", "ar_0000000004"}, {"title", "Pricing page"}, {"kind", "html"}, {"version", 1}, {"updated", now - 5 * 86400000LL}},
                             QVariantMap{{"id", "ar_0000000005"}, {"title", "Phase 1 notes"}, {"kind", "markdown"}, {"version", 1}, {"updated", now - 9 * 86400000LL}}};
    QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
    QObject *pane = h.find("pane");
    QVERIFY(pane);
    emit h.backend.threadSelected();
    emit h.backend.threadChanged();
    emit h.backend.artifactsChanged();
    QObject *input = pane->property("composer").value<QObject *>();
    QVERIFY(input);
    QMetaObject::invokeMethod(input, "forceActiveFocus");
    auto open = [&] { return pane->property("artifactListOpen").toBool(); };
    auto text = [&] { return input->property("text").toString(); };
    auto rows = [&] { return h.find("artifactRefList")->property("count").toInt(); };
    auto reset = [&] { input->setProperty("text", ""); };
    auto lastSent = [&] {
        QString t;
        for (const auto &r : host.log)
            if (r.method == "POST" && r.path == "/threads/t1/messages") t = r.body["text"].toString();
        return t;
    };

    h.type("check #");
    QTRY_VERIFY(open());
    QCOMPARE(rows(), 5);
    QCOMPARE(h.eval(pane, "artifactPicker.rows[0].id").toString(), QString("ar_0000000002")); // newest first
    QTRY_VERIFY(h.texts().contains("Links the artifact in your message"));
    h.shot("artifact-ref-picker");
    h.type("auth");
    QTRY_COMPARE(rows(), 1);
    h.key(Qt::Key_Return); // puts the link in (doesn't send)
    QCOMPARE(text(), QString("check [Auth plan](artifact:ar_0000000001) "));
    QVERIFY(!open());
    QCOMPARE(host.count("POST", "/threads/t1/messages"), 0);
    h.type("first");
    h.shot("artifact-ref-composer");
    // Backspace at its end takes it out whole
    input->setProperty("cursorPosition", 41);
    h.key(Qt::Key_Backspace);
    QCOMPARE(text(), QString("check  first"));

    // "#123", "# heading": no list, Enter sends
    reset();
    h.type("fix #123");
    QTest::qWait(30);
    QVERIFY(!open());
    h.key(Qt::Key_Return);
    QTRY_COMPARE(host.count("POST", "/threads/t1/messages"), 1);
    QCOMPARE(lastSent(), QString("fix #123"));
    QTRY_COMPARE(text(), QString());
    // digits alone never open it, though a title holds them ("Phase 1 notes"): Enter sends
    reset();
    h.type("see #1");
    QTest::qWait(30);
    QVERIFY(!open());
    h.type(" n"); // a letter: now it is a query ("1 n")
    QTRY_VERIFY(open());
    QCOMPARE(h.eval(pane, "artifactPicker.rows[0].id").toString(), QString("ar_0000000005"));
    h.key(Qt::Key_Backspace);
    QTRY_VERIFY(!open());
    h.key(Qt::Key_Backspace);
    QCOMPARE(text(), QString("see #1"));
    h.key(Qt::Key_Return);
    QTRY_COMPARE(host.count("POST", "/threads/t1/messages"), 2);
    QCOMPARE(lastSent(), QString("see #1"));
    QTRY_COMPARE(text(), QString());
    reset();
    h.type("# notes");
    QTest::qWait(30);
    QVERIFY(!open());
    QCOMPARE(text(), QString("# notes"));
    // a "#word" the text already holds (a draft, a paste) doesn't open it, nor take Enter
    reset();
    input->setProperty("text", "see #auth");
    input->setProperty("cursorPosition", 9);
    QTest::qWait(30);
    QVERIFY(!open());
    QCOMPARE(h.eval(pane, "artifactPicker.rows.length").toInt(), 0); // (nothing is filtered for it either)
    // typed faster than the list follows: Enter acts on the text as it is ("#zz": no list, so it sends)
    reset();
    h.type("#");
    QTRY_VERIFY(open());
    QTest::keyClick(&h.view, 'z');
    QTest::keyClick(&h.view, 'z');
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE(host.count("POST", "/threads/t1/messages"), 3);
    QCOMPARE(lastSent(), QString("#zz"));
    QTRY_COMPARE(text(), QString());
    // Esc closes it for that #
    reset();
    h.type("#");
    QTRY_VERIFY(open());
    h.key(Qt::Key_Escape);
    QVERIFY(!open());
    h.type("lo");
    QVERIFY(!open());
    // an @ typed after it: the models' list, not this one; a # after an @: this one
    reset();
    h.type("#re @");
    QTRY_VERIFY(pane->property("mentionListOpen").toBool());
    QVERIFY(!open());
    reset();
    h.type("@opus #lo");
    QTRY_VERIFY(open());
    QVERIFY(!pane->property("mentionListOpen").toBool());
    QCOMPARE(rows(), 1);
    h.key(Qt::Key_Tab);
    QCOMPARE(text(), QString("@opus [Login flow](artifact:ar_0000000003) "));

    // sent as typed: the link is in the text
    reset();
    h.type("see #pri");
    QTRY_COMPARE(rows(), 1);
    h.key(Qt::Key_Return);
    h.type("now");
    h.key(Qt::Key_Return);
    QTRY_COMPARE(host.count("POST", "/threads/t1/messages"), 4);
    QJsonObject body;
    for (const auto &r : host.log)
        if (r.path == "/threads/t1/messages") body = r.body;
    QCOMPARE(body["text"].toString(), QString("see [Pricing page](artifact:ar_0000000004) now"));
    QCOMPARE(text(), QString());
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// In the transcript, the user's artifact links are coloured, and a click on one opens it.
void SwitchboardTests::artifactRefTranscript() {
    MockGitHost host;
    AppHarness h(host.url(), "dark", 760, 200);
    h.backend.m_projectId = "p";
    h.backend.m_artifacts = {QVariantMap{{"id", "ar_0000000001"}, {"title", "Auth plan"}, {"kind", "plan"}, {"version", 3}}};
    const QString sent = "Update [Auth plan](artifact:ar_0000000001) with <b>this</b>";
    h.backend.m_chat.apply(ev(1, "user_message", {{"text", "Update [Auth plan](artifact:ar_0000000001) with <b>this</b>"}}));
    QVERIFY2(h.load("Rectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.topMargin: 20; model: backend.chat; delegate: MessageDelegate { columnWidth: 720 } } }"),
             qPrintable(h.warnings.join("\n")));
    QQuickItem *bubble = nullptr;
    QTRY_VERIFY((bubble = h.showing("userText")));
    QCOMPARE(bubble->property("textFormat").toInt(), 0); // PlainText
    QObject *styled = bubble->parentItem()->findChild<QObject *>("userMentions");
    QVERIFY(styled);
    QVERIFY(styled->property("artifactLinks").toBool());
    // The link shows as a chip: its kind's icon in the room "[" leaves, the title, and
    // "(artifact:…)" taking no room; the text is still the message, so copying gives the link.
    auto xAt = [&](int pos) {
        QRectF at;
        QMetaObject::invokeMethod(bubble, "positionToRectangle", Q_RETURN_ARG(QRectF, at), Q_ARG(int, pos));
        return at.x();
    };
    const qreal gap = styled->property("chipGap").toReal();
    QVERIFY(gap >= 14);
    QTRY_VERIFY2(xAt(8) - xAt(7) >= gap, qPrintable(QString("room for the icon: %1").arg(xAt(8) - xAt(7)))); // "[": 7
    QTRY_VERIFY2(qAbs(xAt(42) - xAt(18)) < 3, qPrintable(QString("\"(artifact:…)\" is %1 px wide").arg(xAt(42) - xAt(18)))); // 18..42
    QVERIFY(xAt(17) - xAt(8) > 30); // the title, at its size
    QQuickItem *chipIcon = nullptr;
    auto findIcon = [&]() -> QQuickItem * { // (a Repeater's items are the bubble's visual children, not its QObject ones)
        for (QQuickItem *child : bubble->childItems())
            if (child->objectName() == "artifactChipIcon") return child;
        return nullptr;
    };
    QTRY_VERIFY((chipIcon = findIcon()));
    QCOMPARE(chipIcon->property("name").toString(), QString("list-todo")); // a plan's
    QTRY_VERIFY(chipIcon->x() >= xAt(7) && chipIcon->x() + chipIcon->width() <= xAt(8) + 1);
    QCOMPARE(bubble->property("text").toString(), sent);
    QMetaObject::invokeMethod(bubble, "selectAll");
    QCOMPARE(bubble->property("selectedText").toString(), sent);
    QMetaObject::invokeMethod(bubble, "deselect");
    QRectF r;
    QMetaObject::invokeMethod(bubble, "positionToRectangle", Q_RETURN_ARG(QRectF, r), Q_ARG(int, 10));
    const QPoint p = bubble->mapToScene(r.center()).toPoint();
    h.shot("artifact-ref-bubble");
    QTest::mouseMove(&h.view, p);
    QTRY_COMPARE(bubble->property("linkTip").toString(), QString("Auth plan")); // its tooltip
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, p);
    QTRY_COMPARE(host.count("GET", "/artifacts/ar_0000000001"), 1);
    // off the link: nothing opens
    QMetaObject::invokeMethod(bubble, "positionToRectangle", Q_RETURN_ARG(QRectF, r), Q_ARG(int, 2));
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, bubble->mapToScene(r.center()).toPoint());
    QTest::qWait(100);
    QCOMPARE(host.count("GET", "/artifacts/ar_0000000001"), 1);
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}
