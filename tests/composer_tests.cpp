#include "switchboard_tests.h"

// The real chat pane against a stand-in server: "/" opens Actions then Skills, filtered
// as typed, the arrows go across both; an action runs instead of a message, /clear only
// on its second Enter. Pictures with SB_SHOTS.
void SwitchboardTests::slashPickerActionsThenSkills() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    MockGitHost host;
    host.custom = [](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.method == "GET" && r.path == "/projects/pj/skills") {
            out = R"([{"name":"release","description":"Cut a release: tag, changelog, push","source":"project","arguments":"<version>"},
                          {"name":"review","description":"Review the open pull request","source":"system"},
                          {"name":"bootstrap","description":"Write the bootstrap script for the image","source":"system"},
                          {"name":"code-review","description":"Review a branch or a pull request","source":"system"},
                          {"name":"deploy","description":"Deploy the staging build","source":"project"},
                          {"name":"docs","description":"Update the docs site","source":"project"},
                          {"name":"lint","description":"Run the linters and fix what they find","source":"project"},
                          {"name":"migrate","description":"Write a database migration","source":"project"},
                          {"name":"triage","description":"Sort new issues by area and priority","source":"project"},
                          {"name":"comp","description":"Compare two branches","source":"project"},
                          {"name":"clear","description":"a skill from before the actions","source":"project"}])";
            return true;
        }
        if (r.method == "POST" && r.path == "/threads/main/compact") {
            status = 202;
            out = R"({"after_turn":false})";
            return true;
        }
        if (r.method == "POST" && r.path == "/threads/main/clear") {
            status = 202;
            out = R"({"after_turn":true})";
            return true;
        }
        if (r.method == "POST" && r.path == "/threads/main/messages") { // (counted: only a skill's may come)
            out = R"({"ok":true})";
            return true;
        }
        if (r.method == "POST") {
            status = 500;
            out = R"({"error":"unexpected"})";
            return true;
        }
        return false;
    };
    Theme theme;
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Backend backend(host.url());
    backend.m_threads.insert("main", QVariantMap{{"id", "main"}, {"project_id", "pj"}, {"parent_id", ""}, {"kind", "orchestrator"}, {"role", "coordinator"},
                                                 {"title", "Demo"}, {"status", "idle"}, {"created", 1}, {"branch", ""}});
    backend.m_projects = {QVariantMap{{"id", "pj"}, {"name", "Demo"}}};
    backend.m_projectId = "pj";
    backend.m_threadId = "main";
    backend.m_chat.apply(ev(1, "user_message", {{"text", "Fix the sidebar"}}));
    backend.m_chat.apply(ev(2, "assistant_text", {{"message_id", "msg_a"}, {"text", "Fixed it, and opened a pull request."}}));
    QQuickView view;
    backend.setEngine(view.engine()); // (request() answers reach QML only through it)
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
    QSignalSpy toasts(&backend, &Backend::toast);
    auto *input = qvariant_cast<QQuickItem *>(view.rootObject()->property("composer"));
    QObject *sp = view.rootObject()->findChild<QObject *>("skillPicker");
    QQuickItem *list = itemsNamed(view.contentItem(), "slashList").value(0);
    QVERIFY(input && sp && list);
    input->forceActiveFocus();
    auto type = [&](const QString &s) { for (const QChar c : s) QTest::keyClick(&view, c.toLatin1()); };
    auto key = [&](Qt::Key k) { QTest::keyClick(&view, k); QTest::qWait(30); };
    auto names = [&] {
        QStringList out;
        for (const QVariant &v : sp->property("matches").toList())
            out << (v.toMap().value("action").toBool() ? "action:" : "skill:") + v.toMap().value("name").toString();
        return out;
    };
    auto sections = [&] { // the headings showing, top to bottom
        QList<QQuickItem *> hs;
        for (QQuickItem *i : itemsNamed(view.contentItem(), "slashSection"))
            if (i->isVisible() && i->parentItem()->isVisible())
                hs << i;
        std::sort(hs.begin(), hs.end(), [](QQuickItem *a, QQuickItem *b) { return a->mapToScene({0, 0}).y() < b->mapToScene({0, 0}).y(); });
        QStringList out;
        for (QQuickItem *h : hs)
            for (QQuickItem *c : h->childItems())
                if (c->inherits("QQuickText"))
                    out << c->property("text").toString();
        return out;
    };
    auto clearPosts = [&] { return host.count("POST", "/threads/main/clear"); };
    auto compactPosts = [&] { return host.count("POST", "/threads/main/compact"); };
    auto setText = [&](const QString &s) { input->setProperty("text", s); QTest::qWait(30); };

    // a clear arriving live, in the chat shown: what came before goes from the view
    QTRY_VERIFY(shownTexts(view).join("\n").contains("Fixed it, and opened a pull request."));
    backend.handleEvent(QVariantMap{{"id", qint64(3)}, {"thread_id", "main"}, {"type", "todo_update"}, {"ts", 3},
                                    {"payload", QVariantMap{{"items", QVariantList{QVariantMap{{"content", "Fix the sidebar"}, {"status", "in_progress"}}}}}}});
    QCOMPARE(backend.todos().size(), 1);
    // the server's clear: the list emptied, then the line (the plan ribbon reads backend.todos)
    backend.handleEvent(QVariantMap{{"id", qint64(4)}, {"thread_id", "main"}, {"type", "todo_update"}, {"ts", 4}, {"payload", QVariantMap{{"items", QVariantList{}}}}});
    QVERIFY(backend.todos().isEmpty());
    backend.handleEvent(QVariantMap{{"id", qint64(5)}, {"thread_id", "main"}, {"type", "context_cleared"}, {"payload", QVariantMap{}}, {"ts", 5}});
    QTRY_VERIFY(shownTexts(view).contains("Context cleared: the agent starts afresh from here"));
    QTRY_VERIFY(!shownTexts(view).join("\n").contains("Fixed it, and opened a pull request."));
    QVERIFY(!shownTexts(view).join("\n").contains("Fix the sidebar"));

    // "/": the actions, then the skills (a skill named like an action isn't offered)
    type("/");
    QTRY_VERIFY(sp->property("shown").toBool());
    QTRY_COMPARE(names(), (QStringList{"action:compact", "action:clear", "skill:release", "skill:review", "skill:bootstrap", "skill:code-review",
                                       "skill:deploy", "skill:docs", "skill:lint", "skill:migrate", "skill:triage", "skill:comp"}));
    QTRY_COMPARE(sections(), (QStringList{"Actions", "Skills"}));
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
        QTest::qWait(400);
        view.grabWindow().save(dir + "/slash-picker-open.png");
    }
    // the arrows go across both sections, and round
    QCOMPARE(list->property("currentIndex").toInt(), 0);
    key(Qt::Key_Down);
    key(Qt::Key_Down);
    QCOMPARE(list->property("currentIndex").toInt(), 2);
    key(Qt::Key_Up);
    key(Qt::Key_Up);
    key(Qt::Key_Up);
    QCOMPARE(list->property("currentIndex").toInt(), 11);
    // the list scrolls: the last row is in view, and wrapping back shows the Actions heading
    auto inView = [&] {
        auto *row = list->property("currentItem").value<QQuickItem *>();
        const qreal top = list->property("contentY").toReal(), bottom = top + list->height();
        return row && row->y() >= top - 0.5 && row->y() + row->height() <= bottom + 0.5;
    };
    QTRY_VERIFY(inView());
    QVERIFY(list->property("contentY").toReal() > 0);
    key(Qt::Key_Down);
    QCOMPARE(list->property("currentIndex").toInt(), 0);
    QTRY_VERIFY(inView());
    QTRY_COMPARE(sections().value(0), QString("Actions"));
    // filtering: only the skills section when no action matches (an action's description
    // never puts it first: "/re" + Enter is /release)
    type("re");
    QTRY_COMPARE(names().mid(0, 3), (QStringList{"skill:release", "skill:review", "skill:code-review"}));
    key(Qt::Key_Return);
    QCOMPARE(input->property("text").toString(), QString("/release "));
    setText("");
    type("/rev");
    QTRY_COMPARE(names(), (QStringList{"skill:review", "skill:code-review"}));
    QTRY_COMPARE(sections(), QStringList{"Skills"});
    key(Qt::Key_Tab);
    QCOMPARE(input->property("text").toString(), QString("/review "));
    QTRY_VERIFY(!sp->property("shown").toBool());

    // "/cl": the action alone; Enter completes it, nothing runs
    setText("");
    type("/cl");
    QTRY_COMPARE(names(), QStringList{"action:clear"});
    QTRY_COMPARE(sections(), QStringList{"Actions"});
    key(Qt::Key_Return);
    QCOMPARE(input->property("text").toString(), QString("/clear"));
    QCOMPARE(clearPosts(), 0);
    // the first Enter on /clear asks; nothing is cleared
    key(Qt::Key_Return);
    QCOMPARE(sp->property("armed").toString(), QString("clear"));
    QCOMPARE(input->property("text").toString(), QString("/clear"));
    QTest::qWait(300);
    QCOMPARE(clearPosts(), 0);
    QVERIFY(shownTexts(view).contains("Press Enter again (or click) to clear the agent's context"));
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
        QTest::qWait(400);
        view.grabWindow().save(dir + "/slash-clear-armed.png");
    }
    // the second clears: the chat is at work, so after its turn
    key(Qt::Key_Return);
    QTRY_COMPARE(clearPosts(), 1);
    QCOMPARE(input->property("text").toString(), QString());
    QCOMPARE(sp->property("armed").toString(), QString());
    QTRY_VERIFY(!toasts.isEmpty());
    QCOMPARE(toasts.takeLast().value(0).toString(), QString("The context is cleared when the agent's current turn ends"));

    // typed in full with the list closed: the pill asks, Esc takes it back
    type("/clear");
    key(Qt::Key_Escape); // (closes the list)
    QVERIFY(!sp->property("shown").toBool());
    key(Qt::Key_Return);
    QCOMPARE(sp->property("armed").toString(), QString("clear"));
    QVERIFY(shownTexts(view).contains("Press Enter again to clear the agent's context"));
    key(Qt::Key_Escape);
    QCOMPARE(sp->property("armed").toString(), QString());
    QCOMPARE(input->property("text").toString(), QString("/clear"));
    // and an edit takes it back too
    key(Qt::Key_Return);
    QCOMPARE(sp->property("armed").toString(), QString("clear"));
    type("x");
    QCOMPARE(sp->property("armed").toString(), QString());
    QTest::qWait(200);
    QCOMPARE(clearPosts(), 1);

    // /compact runs at once, never as a message
    setText("");
    type("/compact");
    key(Qt::Key_Escape);
    QTRY_VERIFY(shownTexts(view).contains("Runs the action"));
    key(Qt::Key_Return);
    QTRY_COMPARE(compactPosts(), 1);
    QCOMPARE(input->property("text").toString(), QString());
    QTRY_VERIFY(!toasts.isEmpty());
    QCOMPARE(toasts.takeLast().value(0).toString(), QString("Compacting the context…"));
    // a click on the row runs it too
    type("/");
    QTRY_VERIFY(sp->property("shown").toBool());
    QTest::qWait(400);
    QQuickItem *firstRow = list->property("currentItem").value<QQuickItem *>();
    QVERIFY(firstRow);
    const QPointF at = firstRow->mapToScene({firstRow->width() / 2, firstRow->height() - 27});
    QTest::mouseClick(&view, Qt::LeftButton, {}, at.toPoint());
    QTRY_COMPARE(compactPosts(), 2);
    QCOMPARE(host.changes().size(), 3); // the two compactions and the clear: no message went

    // a skill named exactly what's typed is that skill, highlighted and sent as a message,
    // though /compact starts the same and comes first
    setText("");
    type("/comp");
    QTRY_COMPARE(names(), (QStringList{"action:compact", "skill:comp"}));
    QCOMPARE(list->property("currentIndex").toInt(), 1);
    key(Qt::Key_Return);
    QTRY_COMPARE(host.count("POST", "/threads/main/messages"), 1);
    QCOMPARE(compactPosts(), 2);
    QCOMPARE(host.log.last().body.value("text").toString(), QString("/comp"));
    // choosing /compact with the arrows still completes it (the highlighted row decides)
    type("/comp");
    QTRY_COMPARE(list->property("currentIndex").toInt(), 1);
    key(Qt::Key_Up);
    key(Qt::Key_Return);
    QCOMPARE(input->property("text").toString(), QString("/compact"));
    QCOMPARE(host.count("POST", "/threads/main/messages"), 1);
    QCOMPARE(compactPosts(), 2);
    setText("");

    // with no chat open an action says so (nothing is swallowed silently)
    toasts.clear();
    backend.m_threadId = "";
    QMetaObject::invokeMethod(sp, "run", Q_ARG(QVariant, QString("compact")));
    QCOMPARE(toasts.size(), 1);
    QCOMPARE(toasts.takeLast().value(0).toString(), QString("Open a chat first: /compact acts on the open chat"));
    QCOMPARE(compactPosts(), 2);
    backend.m_threadId = "main";
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
}

// A queued bubble while the agent works: "Queued" and Send now, which asks the server to
// interrupt; Ctrl+Enter sends with now, Enter without; idle, there is no Send now.
void SwitchboardTests::queuedBubbleSendNow() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    MockGitHost host;
    host.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "POST" && r.path == "/threads/main/interrupt") {
            out = R"({"interrupted":true})";
            return true;
        }
        if (r.method == "POST" && r.path == "/threads/main/messages") {
            out = R"({"ok":true})";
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
    backend.m_chat.apply(ev(1, "user_message", {{"text", "Fix the sidebar"}}));
    backend.m_chat.apply(ev(2, "tool_progress", {{"id", "c1"}, {"kind", "execute"}, {"title", "go test ./..."}, {"status", "in_progress"}}));
    backend.m_chat.apply(ev(3, "user_message", {{"text", "Wrong file: the sidebar is in Sidebar.qml"}, {"queued", true}}));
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
    QTRY_COMPARE(shown("queuedRow").size(), 1);
    QTRY_COMPARE(shown("sendNowButton").size(), 1);
    QTRY_VERIFY(shownTexts(view).contains("Queued"));
    QTRY_VERIFY(shownTexts(view).contains("Queued until the agent's current step ends"));
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
        QTest::qWait(400);
        view.grabWindow().save(dir + "/queued-send-now.png");
    }
    QQuickItem *btn = shown("sendNowButton").first();
    QTest::mouseClick(&view, Qt::LeftButton, {}, btn->mapToScene({btn->width() / 2, btn->height() / 2}).toPoint());
    QTRY_COMPARE(host.count("POST", "/threads/main/interrupt"), 1);

    // the composer: Ctrl+Enter sends now, Enter queues
    auto *input = qvariant_cast<QQuickItem *>(view.rootObject()->property("composer"));
    QVERIFY(input);
    input->forceActiveFocus();
    input->setProperty("text", "stop and use Sidebar.qml");
    QTest::keyClick(&view, Qt::Key_Return, Qt::ControlModifier);
    // (the sent message's own request: the app may ask the server something else after it)
    auto lastSent = [&] {
        for (auto it = host.log.crbegin(); it != host.log.crend(); ++it)
            if (it->method == "POST" && it->path == "/threads/main/messages")
                return it->body;
        return QJsonObject();
    };
    QTRY_COMPARE(host.count("POST", "/threads/main/messages"), 1);
    QVERIFY(lastSent().value("now").toBool());
    // Shift+Enter is a new line, and sends nothing
    input->setProperty("text", "and run the tests");
    QMetaObject::invokeMethod(input, "select", Q_ARG(int, 17), Q_ARG(int, 17));
    QTest::keyClick(&view, Qt::Key_Return, Qt::ShiftModifier);
    QCOMPARE(input->property("text").toString(), QString("and run the tests\n"));
    QCOMPARE(host.count("POST", "/threads/main/messages"), 1);
    QTest::keyClick(&view, Qt::Key_Return);
    QTRY_COMPARE(host.count("POST", "/threads/main/messages"), 2);
    QVERIFY(!lastSent().contains("now"));

    // the agent took it: the mark goes; idle, no Send now on a message still waiting
    backend.m_chat.apply(ev(0, "interjected", {{"mail_ids", QVariantList{1}}, {"kinds", QVariantList{"user"}}, {"events", QVariantList{3}}}));
    QTRY_COMPARE(shown("queuedRow").size(), 0);
    QTRY_VERIFY(shownTexts(view).contains("Reached the agent mid-task"));
    backend.m_chat.apply(ev(4, "user_message", {{"text", "one more"}, {"queued", true}}));
    QVariantMap t = backend.m_threads.value("main").toMap();
    t.insert("status", "stopped");
    backend.m_threads.insert("main", t);
    emit backend.threadChanged();
    QTRY_COMPARE(shown("queuedRow").size(), 1);
    QTRY_COMPARE(shown("sendNowButton").size(), 0);
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
}
