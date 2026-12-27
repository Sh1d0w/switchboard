#include "switchboard_tests.h"

// A file's diff as rows with both line numbers, and the anchors review comments use.
void SwitchboardTests::diffModelNumbersLinesAndAnchors() {
    DiffModel m;
    QSignalSpy reset(&m, &DiffModel::aboutToReset);
    m.setPatch("@@ -1,4 +1,4 @@ func main\n ctx1\n-old2\n-old3\n+new2\n+new3\n ctx4\n@@ -20,2 +20,3 @@\n c20\n+n21\n c21\n\\ No newline at end of file");
    QCOMPARE(reset.count(), 1);
    const auto &r = m.items();
    QCOMPARE(r.size(), 12);
    QCOMPARE(r[0].kind, QString("hunk"));
    QCOMPARE(r[1].kind, QString("ctx"));
    QCOMPARE(r[1].oldLine, 1);
    QCOMPARE(r[1].newLine, 1);
    QCOMPARE(r[2].kind, QString("del"));
    QCOMPARE(r[2].oldLine, 2);
    QCOMPARE(r[2].newLine, 0);
    QCOMPARE(r[4].kind, QString("add"));
    QCOMPARE(r[4].newLine, 2);
    QCOMPARE(r[6].oldLine, 4);
    QCOMPARE(r[6].newLine, 4);
    QCOMPARE(r[9].newLine, 21);
    QCOMPARE(r[10].oldLine, 21);
    QCOMPARE(r[10].newLine, 22);
    QCOMPARE(r[11].kind, QString("meta"));
    QVERIFY(!m.commentable(0) && m.commentable(1) && !m.commentable(11));
    // each side as one piece of code (for syntax colours), and where each row is in it
    QCOMPARE(m.sideHunks("old"), QStringList({"ctx1\nold2\nold3\nctx4", "c20\nc21"}));
    QCOMPARE(m.sideHunks("new"), QStringList({"ctx1\nnew2\nnew3\nctx4", "c20\nn21\nc21"}));
    QCOMPARE(r[2].hunk, 0);
    QCOMPARE(r[2].oldIndex, 1);
    QCOMPARE(r[2].newIndex, -1);
    QCOMPARE(r[9].hunk, 1);
    QCOMPARE(r[9].newIndex, 1);
    QCOMPARE(r[10].oldIndex, 1);
    QCOMPARE(r[10].newIndex, 2);

    // a range ending on added lines: the new side, deleted lines left out
    QVariantMap a = m.anchor(1, 5);
    QCOMPARE(a.value("side").toString(), QString("new"));
    QCOMPARE(a.value("line_start").toInt(), 1);
    QCOMPARE(a.value("line_end").toInt(), 3);
    QCOMPARE(a.value("snippet").toString(), QString("ctx1\nnew2\nnew3"));
    QCOMPARE(a.value("row").toInt(), 5);
    // dragged upwards, ending on a deleted line: the old side
    a = m.anchor(3, 1);
    QCOMPARE(a.value("side").toString(), QString("old"));
    QCOMPARE(a.value("line_start").toInt(), 1);
    QCOMPARE(a.value("line_end").toInt(), 3);
    QCOMPARE(a.value("snippet").toString(), QString("ctx1\nold2\nold3"));
    // across two hunks: the lines that follow on from the last one
    a = m.anchor(5, 9);
    QCOMPARE(a.value("line_start").toInt(), 20);
    QCOMPARE(a.value("line_end").toInt(), 21);
    QCOMPARE(a.value("snippet").toString(), QString("c20\nn21"));
    // a hunk header alone takes no comment; one ending on it uses the line before
    QVERIFY(m.anchor(0, 0).isEmpty());
    QCOMPARE(m.anchor(6, 7).value("line_end").toInt(), 4);
    QCOMPARE(m.rowFor("new", 21), 9);
    QCOMPARE(m.rowFor("old", 3), 3);
    QCOMPARE(m.rowFor("new", 99), -1);
    QCOMPARE(m.nextHunk(1, 1), 7);
    QCOMPARE(m.nextHunk(7, -1), 0);
    m.setPatch(""); // a binary file
    QCOMPARE(m.rows().size(), 0);
    QVERIFY(m.anchor(0, 3).isEmpty());
}

// The server follows review comments by the same line numbers (switchboard-core: internal/core patchSides):
// one fixture, read by both.
void SwitchboardTests::diffModelMatchesTheServersFixture() {
    QFile f(QStringLiteral(FIXTURES "/diff-lines.json"));
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonObject fx = QJsonDocument::fromJson(f.readAll()).object();
    const QVector<DiffModel::Row> rows = DiffModel::parse(fx.value("patch").toString());
    QList<QJsonArray> code;
    for (const auto &r : rows)
        if (r.kind == "ctx" || r.kind == "add" || r.kind == "del")
            code.append(QJsonArray{r.oldLine, r.newLine, r.text});
    const QJsonArray want = fx.value("rows").toArray();
    QCOMPARE(code.size(), want.size());
    for (int i = 0; i < want.size(); ++i)
        QCOMPARE(code[i], want[i].toArray());
}

// A review is a user row that carries its comments; the agent's answers are their own rows.
void SwitchboardTests::reviewRowsInTheTranscript() {
    ChatModel m;
    const QVariantMap review{{"id", "rv_1"}, {"comments", QVariantList{QVariantMap{{"id", "rc_1"}, {"path", "a.go"}, {"line_start", 3}}}}};
    m.apply(ev(1, "user_message", {{"text", "Overall fine"}, {"review", review}}));
    m.apply(ev(2, "user_message", {{"text", "And?"}, {"reply_to", QVariantMap{{"comment", "rc_1"}, {"path", "a.go"}}}}));
    m.apply(ev(3, "review_reply", {{"comment", "rc_1"}, {"reply", "rr_1"}, {"path", "a.go"}, {"text", "Done in abc"}, {"resolved", true}}));
    QCOMPARE(m.rowCount(), 3);
    QCOMPARE(m.items()[0].kind, QString("user"));
    QCOMPARE(m.items()[0].meta.value("review").toMap().value("id").toString(), QString("rv_1"));
    QCOMPARE(m.items()[1].meta.value("reply_to").toMap().value("comment").toString(), QString("rc_1"));
    QCOMPARE(m.items()[2].kind, QString("reviewreply"));
    QCOMPARE(m.items()[2].text, QString("Done in abc"));
    QVERIFY(m.items()[2].meta.value("resolved").toBool());
}

// The diff view: a drag across the gutter opens the comment box on that range; the
// keyboard does the same (Down, Shift+Down, Enter); Esc closes it.
void SwitchboardTests::diffViewGutterDragAndKeys() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    Theme theme;
    Markdown markdown(&theme);
    Backend backend("http://127.0.0.1:1");
    QQuickView view;
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &markdown);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/DiffView.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(600, 500);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QQuickItem *dv = view.rootObject();
    dv->setProperty("repo", "app");
    dv->setProperty("commit", QString(40, 'a'));
    dv->setProperty("file", QVariantMap{{"path", "a.go"}, {"patch", "@@ -1,3 +1,4 @@\n one\n-two\n+TWO\n+2.5\n three"}});
    QTRY_COMPARE(dv->property("rows").toList().size(), 6);
    auto composer = [&] { return dv->property("composer").value<QJSValue>().toVariant().toMap(); };
    const int lineH = dv->property("lineH").toInt(), gutter = dv->property("gutterW").toInt();
    // rows: hunk (taller), one, -two, +TWO, +2.5, three
    const int hunkH = lineH + 10;
    auto rowY = [&](int row) { return hunkH + (row - 1) * lineH + lineH / 2; };
    // hovering a line (its code, then its "+" in the gutter) marks it
    QTest::mouseMove(&view, QPoint(gutter / 2, rowY(1)), 50); // the line numbers
    QTRY_COMPARE(dv->property("hoverRow").toInt(), 1);
    QTest::mouseMove(&view, QPoint(gutter + 120, rowY(1)), 50); // its code: still that line
    QTest::qWait(50);
    QCOMPARE(dv->property("hoverRow").toInt(), 1);
    QTest::mouseMove(&view, QPoint(gutter + 8, rowY(1)), 50); // its "+"
    QTest::qWait(50);
    QCOMPARE(dv->property("hoverRow").toInt(), 1);
    QTest::mouseMove(&view, QPoint(gutter / 2, rowY(2)));
    QTRY_COMPARE(dv->property("hoverRow").toInt(), 2);
    QTest::mousePress(&view, Qt::LeftButton, {}, QPoint(gutter / 2, rowY(3)));
    QTest::mouseMove(&view, QPoint(gutter / 2, rowY(3) + 3));
    QTest::mouseMove(&view, QPoint(gutter / 2, rowY(4)));
    QTest::mouseRelease(&view, Qt::LeftButton, {}, QPoint(gutter / 2, rowY(4)));
    QTRY_VERIFY(!composer().isEmpty());
    QCOMPARE(composer().value("side").toString(), QString("new"));
    QCOMPARE(composer().value("line_start").toInt(), 2);
    QCOMPARE(composer().value("line_end").toInt(), 3);
    QCOMPARE(composer().value("snippet").toString(), QString("TWO\n2.5"));
    QCOMPARE(composer().value("commit").toString(), QString(40, 'a'));
    QTest::keyClick(&view, Qt::Key_Escape); // (empty: closes at once)
    QTRY_VERIFY(composer().isEmpty());

    // the keyboard: cursor to "one", select down to "-two", comment
    dv->setProperty("cursor", -1);
    QTRY_VERIFY(dv->property("keysHere").toBool()); // the keys are the diff's again
    QTest::keyClick(&view, Qt::Key_Down);
    QCOMPARE(dv->property("cursor").toInt(), 1);
    QTest::keyClick(&view, Qt::Key_Down, Qt::ShiftModifier);
    QTest::keyClick(&view, Qt::Key_Return);
    QTRY_VERIFY(!composer().isEmpty());
    QCOMPARE(composer().value("side").toString(), QString("old"));
    QCOMPARE(composer().value("line_start").toInt(), 1);
    QCOMPARE(composer().value("line_end").toInt(), 2);
    QCOMPARE(composer().value("snippet").toString(), QString("one\ntwo"));

    // typing in the box: the diff's letter keys (J, N, C…) stay out of it
    const int cursorBefore = dv->property("cursor").toInt();
    QTRY_VERIFY(view.activeFocusItem() && view.activeFocusItem()->inherits("QQuickTextArea"));
    for (char k : QByteArray("jnpc"))
        QTest::keyClick(&view, k);
    QCOMPARE(dv->property("cursor").toInt(), cursorBefore);
    QCOMPARE(composer().value("text").toString(), QString("jnpc"));

    // each file keeps its own box: away and back, the text is still there
    dv->setProperty("file", QVariantMap{{"path", "b.go"}, {"patch", "@@ -1 +1 @@\n-x\n+y"}});
    QTRY_VERIFY(composer().isEmpty());
    dv->setProperty("file", QVariantMap{{"path", "a.go"}, {"patch", "@@ -1,3 +1,4 @@\n one\n-two\n+TWO\n+2.5\n three"}});
    QTRY_COMPARE(composer().value("text").toString(), QString("jnpc"));
    QVERIFY(dv->property("composerRow").toInt() >= 0);

    // the branch moves and the box's lines changed: it waits at the end, text kept
    dv->setProperty("commit", QString(40, 'b'));
    dv->setProperty("file", QVariantMap{{"path", "a.go"}, {"patch", "@@ -1,3 +1,3 @@\n uno\n-dos\n+DOS\n three"}});
    QTRY_COMPARE(dv->property("composerRow").toInt(), -1);
    QCOMPARE(composer().value("text").toString(), QString("jnpc"));
    // ... but a box whose code is still there follows the branch to the new tip
    dv->setProperty("file", QVariantMap{{"path", "a.go"}, {"patch", "@@ -1,3 +1,4 @@\n one\n-two\n+TWO\n+2.5\n three"}});
    QTRY_VERIFY(dv->property("composerRow").toInt() >= 0);
    QCOMPARE(composer().value("commit").toString(), QString(40, 'b'));
}

// A thread's reply box: clicked open, typed into, and it keeps focus and text while the
// comments reload (the agent replies elsewhere, a comment is resolved).
void SwitchboardTests::reviewThreadReplyKeepsFocusAcrossReloads() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    Theme theme;
    Markdown markdown(&theme);
    Backend backend("http://127.0.0.1:1");
    QQuickView view;
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &markdown);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/DiffView.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(600, 700);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QQuickItem *dv = view.rootObject();
    auto js = [&](const QString &code) {
        QQmlExpression e(qmlContext(dv), dv, code);
        const QVariant v = e.evaluate();
        if (e.hasError())
            qWarning() << e.error().toString();
        return v;
    };
    const QString comments = R"([
            {"id":"rc_1","repo":"app","path":"a.go","side":"new","line_start":1,"line_end":1,"state":"open","outdated":false,"body":"Why?","snippet":"one","commit":"c","created":1,"replies":[]},
            {"id":"rc_2","repo":"app","path":"a.go","side":"new","line_start":2,"line_end":2,"state":"open","outdated":false,"body":"And this?","snippet":"two","commit":"c","created":1,"replies":[]}])";
    js("Review.comments = " + comments);
    dv->setProperty("repo", "app");
    dv->setProperty("file", QVariantMap{{"path", "a.go"}, {"patch", "@@ -0,0 +1,3 @@\n+one\n+two\n+three"}});
    std::function<QQuickItem *(QQuickItem *)> find = [&](QQuickItem *it) -> QQuickItem * {
        if (it->isVisible() && it->property("text").toString() == "Reply… (goes to the agent)")
            return it;
        for (auto *k : it->childItems())
            if (auto *f = find(k))
                return f;
        return nullptr;
    };
    QQuickItem *field = nullptr;
    QTRY_VERIFY((field = find(view.contentItem())) != nullptr);
    QTest::mouseClick(&view, Qt::LeftButton, {}, field->mapToScene(QPointF(field->width() / 2, field->height() / 2)).toPoint());
    QTRY_VERIFY(view.activeFocusItem() && view.activeFocusItem()->inherits("QQuickTextArea"));
    auto type = [&](const char *s) { for (; *s; ++s) QTest::keyClick(&view, *s); };
    type("first ");
    // the comments reload: the agent answered the other one, and this one's state changed
    js(QString(comments).replace(R"("replies":[]}])", R"("replies":[{"id":"rr_1","author":"agent","body":"ok","created":2}]}])")
           .replace(R"("state":"open")", R"("state":"replied")").prepend("Review.comments = "));
    QTest::qWait(50);
    type("second");
    QCOMPARE(js("Review.note('reply:rc_1') || Review.note('reply:rc_2')").toString(), QString("first second"));
    QVERIFY(view.activeFocusItem() && view.activeFocusItem()->inherits("QQuickTextArea"));
    QTest::keyClick(&view, Qt::Key_Tab); // (no modal here, whose buttons Tab would go on to)
    QCOMPARE(js("Review.note('reply:rc_1') || Review.note('reply:rc_2')").toString(), QString("first second\t"));
}

// A reload (the branch moved) keeps the diff at the same line of code, not the same pixels.
void SwitchboardTests::diffViewKeepsItsLineAcrossReloads() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    Theme theme;
    Markdown markdown(&theme);
    Backend backend("http://127.0.0.1:1");
    QQuickView view;
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &markdown);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/DiffView.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(600, 400);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QQuickItem *dv = view.rootObject();
    auto js = [&](const QString &code) { return QQmlExpression(qmlContext(dv), dv, code).evaluate(); };
    auto patch = [](int extra) {
        QString p = QString("@@ -0,0 +1,%1 @@\n").arg(200 + extra);
        for (int i = 0; i < extra; ++i)
            p += QString("+inserted %1\n").arg(i);
        for (int i = 1; i <= 200; ++i)
            p += QString("+line %1\n").arg(i);
        return p;
    };
    dv->setProperty("repo", "app");
    dv->setProperty("file", QVariantMap{{"path", "a.txt"}, {"patch", patch(0)}});
    QTRY_COMPARE(dv->property("rows").toList().size(), 201);
    QTest::qWait(50); // (the load's own positioning first)
    js("list.positionViewAtIndex(120, ListView.Beginning)"); // "line 120" at the top
    QTest::qWait(100);
    dv->setProperty("file", QVariantMap{{"path", "a.txt"}, {"patch", patch(5)}});
    QTRY_COMPARE(dv->property("rows").toList().size(), 206);
    QTest::qWait(100);
    QCOMPARE(js("rows[list.indexAt(10, list.contentY + 1)].text").toString(), QString("line 120"));
}

// A push/PR approval's diff is shown only as the diff of the commit the card names: the
// server's answer for any other commit (or none) becomes an error, with nothing to show.
void SwitchboardTests::stagedDiffIsTheApprovalsCommit() {
    const QString a(40, 'a'), b(40, 'b');
    const QVariantMap file{{"path", "a.go"}, {"added", 2}, {"removed", 1}, {"patch", "@@ -1 +1,2 @@\n-x\n+y\n+z"}};
    const QVariantMap answer{{"repo", "app"}, {"branch", "sb/x"}, {"base", "main"}, {"head", a},
                             {"commits", QVariantList{"aaaaaaa add y"}}, {"files", QVariantList{file}}, {"truncated", false}};
    QVariantMap ok = Backend::checkStagedDiff(answer, a);
    QCOMPARE(ok.value("error").toString(), QString());
    QCOMPARE(ok.value("files").toList().size(), 1);
    QCOMPARE(ok.value("files").toList()[0].toMap().value("patch").toString(), file.value("patch").toString());
    QCOMPARE(ok.value("commits").toList(), QVariantList{"aaaaaaa add y"});
    for (const QString &named : {b, QString(), QString("aaaa")}) { // another commit; none; not an id
        const QVariantMap bad = Backend::checkStagedDiff(answer, named);
        QVERIFY2(!bad.value("error").toString().isEmpty(), qPrintable(named));
        QVERIFY(bad.value("files").toList().isEmpty() && bad.value("commits").toList().isEmpty());
    }
    QVariantMap noHead = answer;
    noHead.remove("head");
    QVERIFY(!Backend::checkStagedDiff(noHead, a).value("error").toString().isEmpty());
    QVariantMap gone = answer; // the server's own reason wins, and nothing is shown with it
    gone["error"] = "The staged commit is gone: this approval was answered.";
    const QVariantMap g = Backend::checkStagedDiff(gone, a);
    QCOMPARE(g.value("error").toString(), gone.value("error").toString());
    QVERIFY(g.value("files").toList().isEmpty());
    QVERIFY(!Backend::checkStagedDiff(QVariant(QString("not an object")), a).value("error").toString().isEmpty());
}

// The approval card's diff: folded until asked for, then the summary, the files and a
// read-only patch view (no comment "+", no comment box).
void SwitchboardTests::stagedDiffShowsFilesReadOnly() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    Theme theme;
    Markdown markdown(&theme);
    Backend backend("http://127.0.0.1:1");
    QQuickView view;
    QStringList warnings;
    QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) {
        for (const auto &w : ws)
            warnings << w.toString();
    });
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &markdown);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/StagedDiff.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(600, 700);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QQuickItem *sd = view.rootObject();
    const QString a(40, 'a');
    sd->setProperty("commit", a);
    sd->setProperty("itemId", "ib_1");
    QVERIFY(!sd->property("open").toBool());
    QQuickItem *dv = sd->findChild<QQuickItem *>("stagedDiffView");
    QVERIFY(dv);
    QVERIFY(!dv->isVisible()); // folded
    QVERIFY(!dv->property("reviewable").toBool());

    const QVariantMap answer = Backend::checkStagedDiff(QVariantMap{
        {"repo", "app"}, {"base", "main"}, {"head", a}, {"commits", QVariantList{"aaaaaaa add y"}},
        {"files", QVariantList{QVariantMap{{"path", "a.go"}, {"added", 2}, {"removed", 1}, {"patch", "@@ -1 +1,2 @@\n-x\n+y\n+z"}},
                               QVariantMap{{"path", "logo.png"}, {"added", -1}, {"removed", -1}, {"patch", ""}}}}}, a);
    sd->setProperty("open", true);
    const int gen = sd->property("gen").toInt();
    QMetaObject::invokeMethod(sd, "apply", Q_ARG(QVariant, gen), Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, answer));
    QTRY_VERIFY(dv->isVisible());
    QCOMPARE(sd->property("error").toString(), QString());
    QCOMPARE(sd->property("added").toInt(), 2); // (the binary file adds nothing)
    QCOMPARE(sd->property("removed").toInt(), 1);
    QTRY_COMPARE(dv->property("rows").toList().size(), 4);
    QCOMPARE(dv->property("composer").toString(), QString()); // null: no comment box
    QCOMPARE(dv->property("fileComments").toList().size(), 0);

    // an error (another commit, or the server's reason): no diff
    QMetaObject::invokeMethod(sd, "apply", Q_ARG(QVariant, gen), Q_ARG(QVariant, QVariant()),
                              Q_ARG(QVariant, Backend::checkStagedDiff(answer, QString(40, 'b'))));
    QTRY_VERIFY(!dv->isVisible());
    QVERIFY(!sd->property("error").toString().isEmpty());
    QMetaObject::invokeMethod(sd, "apply", Q_ARG(QVariant, gen), Q_ARG(QVariant, QString("not found")), Q_ARG(QVariant, QVariant()));
    QCOMPARE(sd->property("error").toString(), QString("not found"));
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
}

// The Needs-you sheet and the chat's card both offer it for a push waiting there (and only
// for pushes and PRs), for the commit the approval names.
void SwitchboardTests::approvalsOfferTheStagedDiff() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    Theme theme;
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Backend backend("http://127.0.0.1:1");
    const QString a(40, 'a');
    const QString push = QString(R"({"action":"push_branch","repo":"app","chat_branch":"sb/x","key":"ap_1","commit":"%1"})").arg(a);
    const QString tool = R"({"action":"tool","kind":"execute","title":"ls","detail":"ls"})";
    backend.m_inbox = {QVariantMap{{"id", "ib_push"}, {"kind", "approval"}, {"project_id", "pj"}, {"thread_id", ""}, {"body", push}},
                       QVariantMap{{"id", "ib_tool"}, {"kind", "approval"}, {"project_id", "pj"}, {"thread_id", ""}, {"body", tool}},
                       QVariantMap{{"id", "ib_wf"}, {"kind", "approval"}, {"project_id", "pj"}, {"thread_id", ""}, {"body", R"({"action":"workflow_save","op":"create","name":"Ship it"})"}}};
    QStringList warnings;
    QQuickView view;
    QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) {
        for (const auto &w : ws)
            warnings << w.toString();
    });
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &md);
    view.rootContext()->setContextProperty("preview", &preview);
    view.rootContext()->setContextProperty("clipboard", &clipboard);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    QQmlComponent c(view.engine());
    c.setData("import QtQuick\nItem { width: 900; height: 800; property alias sheet: s\n InboxPopup { id: s } }", QUrl("qrc:/inboxtest.qml"));
    QObject *root = c.create(view.rootContext());
    QVERIFY2(root, qPrintable(c.errorString()));
    view.setContent(QUrl(), &c, root);
    view.resize(900, 800);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QObject *sheet = root->property("sheet").value<QObject *>();
    QVERIFY(sheet);
    QMetaObject::invokeMethod(sheet, "open");
    QList<QQuickItem *> diffs;
    QTRY_COMPARE((diffs = itemsNamed(view.contentItem(), "inboxStagedDiff")).size(), 3);
    for (QQuickItem *d : diffs) QVERIFY(!d->isVisible()); // folded under Details
    for (QQuickItem *c : itemsNamed(view.contentItem(), "inboxCard"))
        if (itemsNamed(c, "inboxDetails").value(0) && itemsNamed(c, "inboxDetails").value(0)->isVisible())
            c->setProperty("details", true);
    int shown = 0;
    for (QQuickItem *d : diffs) {
        if (!d->isVisible())
            continue;
        ++shown;
        QCOMPARE(d->property("itemId").toString(), QString("ib_push"));
        QCOMPARE(d->property("commit").toString(), a);
    }
    QCOMPARE(shown, 1); // the push's, not the command's (the chat's card: sidebarAndChatPaneLoad)
    // a 1.14 server's proposal to save a workflow: only declined
    QStringList texts;
    std::function<void(QQuickItem *)> collect = [&](QQuickItem *i) {
        if (i->isVisible() && !i->property("text").toString().isEmpty()) texts << i->property("text").toString();
        for (QQuickItem *k : i->childItems()) collect(k);
    };
    const auto cards = itemsNamed(view.contentItem(), "inboxCard");
    QCOMPARE(cards.size(), 3);
    collect(cards[2]);
    QVERIFY2(texts.contains("Proposed a workflow (removed feature)"), qPrintable(texts.join(" | ")));
    QVERIFY(texts.contains("Deny") && !texts.contains("Approve"));
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
    delete root;
}
