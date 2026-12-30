#include "switchboard_tests.h"

// A request's card follows it: pr_status events update its cards in place (by whose it is,
// repository and number), never add a row (nor split a run of steps), and are ignored with
// no card. The same live and replayed, in the helper's chat and in its coordinator's.
void SwitchboardTests::pullRequestCardFollowsItsStatus() {
    auto in = [](const char *thread, qint64 id, const QString &type, const QVariantMap &payload) {
        QVariantMap e = ev(id, type, payload);
        e.insert("thread_id", thread);
        return e;
    };
    auto status = [](const QVariantMap &over) {
        QVariantMap s{{"thread_id", "th_h"}, {"repo", "portal"}, {"number", 42}, {"url", "https://example.invalid/pr/42"}, {"title", "Fix the login redirect"},
                      {"kind", "pull_request"}, {"branch", "sb/fix"}, {"base", "main"}, {"state", "open"}, {"draft", true}, {"checks", "pending"},
                      {"conflict", false}, {"reviews", 0}, {"changes_requested", false}, {"head_sha", "abc"}, {"checked", 1000}};
        for (auto it = over.begin(); it != over.end(); ++it)
            s.insert(it.key(), it.value());
        return s;
    };
    const QVariantMap opened{{"repo", "portal"}, {"number", 42}, {"title", "Fix login"}, {"url", "https://example.invalid/pr/42"},
                             {"kind", "pull_request"}, {"base", "main"}, {"branch", "sb/fix"}, {"draft", true}};
    for (const char *chat : {"th_h", "th_main"}) { // the helper's own chat, then its coordinator's (with from)
        const bool coordinator = QString(chat) == "th_main";
        QVariantMap pr = opened;
        if (coordinator)
            pr.insert("from", "th_h");
        QVariantMap again = pr;
        again.insert("exists", true);
        const QVariantList evs{
            in(chat, 1, "user_message", {{"text", "ship it"}}),
            in(chat, 2, "tool_call", {{"id", "c1"}, {"kind", "execute"}, {"title", "go test"}, {"status", "completed"}}),
            in(chat, 3, "pull_request", pr),
            in(chat, 4, "tool_call", {{"id", "c2"}, {"kind", "execute"}, {"title", "go vet"}, {"status", "completed"}}),
            in(chat, 5, "pr_status", status({{"checks", "failing"}, {"conflict", true}})),            // mid-run: no row of its own
            in(chat, 6, "tool_call", {{"id", "c3"}, {"kind", "execute"}, {"title", "make"}, {"status", "completed"}}),
            in(chat, 7, "pr_status", status({{"thread_id", "th_other"}, {"number", 7}})),             // another request: no card, ignored
            in(chat, 8, "pull_request", again),                                                       // new commits: a second card
            in(chat, 9, "pr_status", status({{"draft", false}, {"checks", "passing"}, {"reviews", 2}, {"changes_requested", true}})),
            in(chat, 10, "pr_status", status({{"state", "merged"}, {"draft", false}, {"checks", "passing"}, {"reviews", 3}, {"title", "Fix the login redirect loop"}})),
            in(chat, 11, "status", {{"status", "idle"}}),
        };
        ChatModel live, history;
        for (const auto &e : evs)
            live.apply(e.toMap());
        live.endStreaming();
        history.load(evs);
        auto shape = [](const ChatModel &m) {
            QStringList out;
            for (const auto &it : m.items())
                out << it.kind + "/" + it.title + "/" + it.text + "/" + it.meta.value("state").toString() + "/" + it.meta.value("checks").toString()
                           + "/" + it.meta.value("reviews").toString() + "/" + it.meta.value("draft").toString() + "/" + it.meta.value("steps").toString();
            return out;
        };
        QCOMPARE(shape(history), shape(live));
        QCOMPARE(shape(live), (QStringList{"user//ship it/////", "work///////1", "git/Opened pull request #42/Fix the login redirect loop/merged/passing/3/false/",
                                           "work///////2", "git/Updated pull request #42/Fix the login redirect loop/merged/passing/3/false/"}));
        const auto &first = live.items()[2];
        QCOMPARE(first.meta.value("from").toString(), coordinator ? QString("th_h") : QString());
        QVERIFY(first.meta.value("watched").toBool());
        QCOMPARE(first.meta.value("conflict").toBool(), false); // (the latest look's)
        QCOMPARE(first.meta.value("changes_requested").toBool(), false);
    }
    // before Switchboard's first look the card says what the event said, and nothing of checks
    ChatModel fresh;
    fresh.apply(in("th_h", 1, "pull_request", opened));
    QVERIFY(!fresh.items()[0].meta.contains("checks"));
    QVERIFY(!fresh.items()[0].meta.value("watched").toBool());
    // an "Updated" card starts from how the request stood
    fresh.apply(in("th_h", 2, "pr_status", status({{"checks", "failing"}, {"conflict", true}})));
    QVariantMap again = opened;
    again.insert("exists", true);
    fresh.apply(in("th_h", 3, "pull_request", again));
    QCOMPARE(fresh.rowCount(), 2);
    QCOMPARE(fresh.items()[1].meta.value("checks").toString(), QString("failing"));
    QVERIFY(fresh.items()[1].meta.value("conflict").toBool());
    // a status with no card at all adds nothing
    ChatModel none;
    QVERIFY(!none.apply(in("th_h", 1, "pr_status", status({}))));
    QCOMPARE(none.rowCount(), 0);
}

// The project's requests: counted, each chat's tree found by its top-level chat, titles
// without the project's name.
void SwitchboardTests::backendKnowsThePulls() {
    Backend b("http://127.0.0.1:1");
    auto chat = [&](const char *id, const char *parent, const char *title) {
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "pj"}, {"parent_id", parent}, {"title", title}, {"role", "coder"}});
    };
    chat("th_main", "", "QualiBooth");
    chat("th_a", "th_main", "Fix login");
    chat("th_a2", "th_a", "");
    b.m_projects = {QVariantMap{{"id", "pj"}, {"name", "QualiBooth"}}};
    QCOMPARE(b.rootChat("th_a2"), QString("th_main"));
    QCOMPARE(b.rootChat("th_main"), QString("th_main"));
    QCOMPARE(b.rootChat("th_gone"), QString("th_gone"));
    QCOMPARE(b.chatTitle("th_a"), QString("Fix login"));
    QCOMPARE(b.chatTitle("th_a2"), QString("coder"));
    QCOMPARE(b.chatLabel("th_a"), QString("Fix login, QualiBooth"));
    QSignalSpy changed(&b, &Backend::pullsChanged);
    b.m_pulls = {QVariantMap{{"state", "open"}}, QVariantMap{{"state", "merged"}}, QVariantMap{{"state", "open"}}};
    QCOMPARE(b.openPulls(), 2);
    // another project's pulls event changes nothing here
    b.m_projectId = "pj";
    b.handleEvent({{"type", "pulls"}, {"project_id", "pj_other"}, {"payload", QVariantMap{{"project", "pj_other"}}}});
    QVERIFY(!b.m_pullsTimer.isActive());
    b.handleEvent({{"type", "pr_status"}, {"project_id", "pj"}, {"thread_id", "th_a"}, {"payload", QVariantMap{{"thread_id", "th_a"}}}});
    QVERIFY(b.m_pullsTimer.isActive()); // (one reload for a look's pr_status and pulls)
    b.m_pullsTimer.stop();
    // a project switch forgets the last one's
    b.switchProject("pj2");
    QVERIFY(b.m_pulls.isEmpty());
    QVERIFY(changed.count() >= 1);
    for (const char *icon : {"git-pull-request-draft", "git-pull-request-closed", "circle-dashed", "git-merge", "circle-check", "circle-x", "loader", "triangle-alert", "message-square-diff", "messages-square"})
        QVERIFY2(!IconProvider::tinted(QString(icon) + "/ffffff").isEmpty(), icon);
}

// The Pull requests panel: by helper, the open chat's tree (or the project's, the tree
// first), each row with its state and status; empty states that say what to expect.
void SwitchboardTests::pullsPanelGroupsByHelper() {
    QTemporaryDir themeDir;
    Theme theme(themeDir.path());
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    QmlHarness h(520, 760);
    h.view.rootContext()->setContextProperty("theme", &theme);
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    stubPulls(h.backend);
    h.backend.m_threadId = "th_main"; // the coordinator: its helpers' requests
    QVERIFY(h.load("import QtQuick\nRectangle { color: Ui.sidebar; PullsPanel { objectName: \"pp\"; anchors.fill: parent } }"));
    QObject *pp = h.find("pp");
    QVERIFY(pp);
    QTRY_VERIFY(h.texts().contains("Fix the login redirect loop"));
    QString t = h.texts();
    QVERIFY(t.contains("Fix login")); // the helpers, by their own titles
    QVERIFY(t.contains("Add an audit log"));
    QVERIFY(!t.contains("Spike: search")); // another top-level chat's helper
    QCOMPARE(pp->property("summary").toString(), QString("2 open  ·  1 merged  ·  1 closed")); // (the dialog's header shows it)
    QVERIFY(t.contains("Conflicts")); // one chip a row: what most needs a look, else the state
    QVERIFY(t.contains("Changes requested"));
    QVERIFY(t.contains("Merged"));
    QVERIFY(t.contains("Closed"));
    QVERIFY(t.contains("portal #42  ·  Checks failing")); // repo · checks
    QVERIFY(t.contains("portal #44  ·  Checks unknown  ·  3 reviews"));
    QVERIFY(!t.contains("sb/fix-login → main")); // the branch: the row's tooltip
    QVERIFY(t.contains("Merged and closed requests stay here for a week")); // (what the server lists of them)
    QCOMPARE(itemsNamed(h.view.contentItem(), "pullRow").size(), 4);
    QCOMPARE(itemsNamed(h.view.contentItem(), "pullChip").size(), 4);
    // the tip names the branches, on one line; copy and open show on hover only
    bool branches = false;
    for (QQuickItem *r : itemsNamed(h.view.contentItem(), "pullRow"))
        branches |= r->property("tip").toString() == "sb/fix-login → main";
    QVERIFY(branches);
    for (QQuickItem *c : itemsNamed(h.view.contentItem(), "pullCopyLink"))
        QVERIFY(!c->isVisible());
    // a helper's chat: its own requests only (not its siblings'), and they come first in either view
    h.backend.m_threadId = "th_a";
    emit h.backend.threadSelected();
    QTRY_COMPARE(itemsNamed(h.view.contentItem(), "pullRow").size(), 2);
    QVERIFY(!h.texts().contains("Add an audit log"));
    QCOMPARE(pp->property("summary").toString(), QString("1 open  ·  1 closed"));
    QCOMPARE(itemsNamed(h.view.contentItem(), "pullsHelper").value(0)->property("text").toString(), QString("Fix login"));
    h.shot("pulls-this-chat");
    pp->setProperty("scope", "project");
    QTRY_VERIFY(h.texts().contains("Spike: search"));
    QVERIFY(h.texts().contains("Elsewhere in the project"));
    QVERIFY(h.texts().contains("portal #45  ·  not checked yet"));
    QVERIFY(h.texts().contains("Draft"));
    QCOMPARE(itemsNamed(h.view.contentItem(), "pullRow").size(), 5);
    QCOMPARE(itemsNamed(h.view.contentItem(), "pullsHelper").value(0)->property("text").toString(), QString("Fix login"));
    h.shot("pulls-project");
    // a row opens the request on the host, or its preview once the server has them
    const qsizetype opened = m_opened.size();
    h.click(itemsNamed(h.view.contentItem(), "pullRow").value(0));
    QTRY_COMPARE(m_opened.size(), opened + 1);
    QVERIFY(pp->property("detail").isNull());
    h.backend.m_server.insert("pull_preview", true);
    emit h.backend.serverChanged();
    h.click(itemsNamed(h.view.contentItem(), "pullRow").value(0));
    QTRY_VERIFY(!pp->property("detail").isNull());
    QCOMPARE(m_opened.size(), opened + 1);
    pp->setProperty("detail", QVariant::fromValue(nullptr));
    h.backend.m_server.remove("pull_preview");
    emit h.backend.serverChanged();
    // nothing in this chat's tree: the way to the rest
    pp->setProperty("scope", "chat");
    h.backend.m_threadId = "th_lone";
    h.backend.m_threads.insert("th_lone", QVariantMap{{"id", "th_lone"}, {"project_id", "pj"}, {"title", "Lone"}});
    emit h.backend.threadSelected();
    QTRY_VERIFY(h.texts().contains("None from this chat lately"));
    QVERIFY(h.texts().contains("Show the project's 5 requests"));
    // nothing at all
    h.backend.m_pulls.clear();
    emit h.backend.pullsChanged();
    QTRY_VERIFY(h.texts().contains("No pull requests yet"));
    QVERIFY(h.texts().contains("Agents open a draft when their work is ready"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A request previewed (PullDetail): gates and the failing check, then green; a push while
// the user reads holds the merge until they look; the merge goes at the head they saw, and a
// refusal says why.
void SwitchboardTests::pullDetailMergesOnlyTheSeenHead() {
    MockGitHost host;
    QString head = "7be0d13f42", checks = "failing";
    bool merged = false, down = false;
    int refuse = 0;
    auto preview = [&] {
        const bool green = checks == "passing";
        QJsonArray gates{QJsonObject{{"key", "open"}, {"ok", !merged}, {"label", "Open"}},
                         QJsonObject{{"key", "checks"}, {"ok", green}, {"label", "Checks passing"}},
                         QJsonObject{{"key", "advisor"}, {"ok", true}, {"label", "No advisor set"}},
                         QJsonObject{{"key", "threads"}, {"ok", true}, {"label", "Threads resolved"}}};
        QJsonObject run{{"name", "ui-tests"}, {"status", checks}, {"seconds", 372}};
        if (!green)
            run.insert("annotations", QJsonArray{QJsonObject{{"path", "tests/ui/tst_wrap.qml"}, {"line", 88}, {"message", "line width 1312 > 1180"}}});
        return QJsonObject{{"repo", "portal"}, {"number", 42}, {"kind", "pull_request"}, {"title", "Fix the login redirect loop"}, {"state", merged ? "merged" : "open"},
                           {"draft", false}, {"branch", "sb/fix-login"}, {"base", "main"}, {"head_sha", head}, {"description_html", ""},
                           {"additions", 12}, {"deletions", 3}, {"changed_files", 1}, {"files_truncated", false}, {"url", "https://example.invalid/portal/pull/42"},
                           {"commits", QJsonArray{QJsonObject{{"sha", head}, {"title", "Stop the redirect loop"}, {"author", "sb-agent"}}}},
                           {"files", QJsonArray{QJsonObject{{"path", "src/auth.ts"}, {"additions", 12}, {"deletions", 3}}}},
                           {"checks", QJsonObject{{"state", checks}, {"runs", QJsonArray{run, QJsonObject{{"name", "build"}, {"status", "passing"}, {"seconds", 61}}}}}},
                           {"reviews", QJsonArray{}}, {"threads", QJsonArray{}}, {"unresolved", 0}, {"related", QJsonArray{}},
                           {"agent", QJsonObject{{"thread_id", "th_a"}, {"title", "Fix login"}, {"status", "idle"}, {"advisor", "none"}}},
                           {"gates", gates}, {"mergeable", green && !merged}, {"blocked", green ? "" : "Checks passing: failing: ui-tests"}};
    };
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/projects/pj/pulls/portal/42/preview" && r.method == "GET") {
            if (down) {
                status = 502;
                body = "{\"error\":\"the host did not answer\"}";
                return true;
            }
            body = QJsonDocument(preview()).toJson();
            return true;
        }
        if (r.path == "/projects/pj/pulls/portal/42/merge" && r.method == "POST") {
            if (refuse-- > 0) {
                status = 409;
                body = QJsonDocument(QJsonObject{{"error", "the branch moved: review the new commit first"}, {"preview", preview()}}).toJson();
                return true;
            }
            merged = true;
            body = QJsonDocument(preview()).toJson();
            return true;
        }
        return false;
    };
    AppHarness h(host.url(), "dark", 900, 760);
    h.backend.m_projectId = "pj";
    QVERIFY2(h.load(R"(Rectangle { color: Ui.sidebar
            PullDetail { objectName: "pd"; anchors.fill: parent; repo: "portal"; number: 42 } })"), qPrintable(h.warnings.join("\n")));
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "load", Q_ARG(QVariant, false));
    QTRY_VERIFY(h.texts().contains("Fix the login redirect loop"));
    auto bar = [&] { return h.find("mergeBarText")->property("text").toString(); };
    auto button = [&] { return qobject_cast<QQuickItem *>(h.find("mergeButton")); };
    QVERIFY(h.texts().contains("Checks 1/2 · ui-tests"));
    QVERIFY(!h.texts().contains("No advisor set")); // (it holds nothing: no chip)
    QVERIFY(h.texts().contains("tests/ui/tst_wrap.qml:88"));
    QVERIFY2(bar().contains("Can't merge yet: ui-tests failing"), qPrintable(bar()));
    QVERIFY(!button()->isEnabled());
    h.shot("pull-detail-blocked");

    // green, then a push lands before the click: the merge waits for a look at it
    checks = "passing";
    QMetaObject::invokeMethod(pd, "load", Q_ARG(QVariant, true));
    QTRY_VERIFY(button()->isEnabled());
    QVERIFY2(bar().contains("All 2 gates green. Merges exactly") && bar().contains("7be0d13"), qPrintable(bar()));

    // a failed poll keeps the preview on screen and says why; the next one clears it
    auto pollError = [&] { return qobject_cast<QQuickItem *>(h.find("pullPollError")); };
    QVERIFY(!pollError()->isVisible());
    down = true;
    QMetaObject::invokeMethod(pd, "load", Q_ARG(QVariant, true));
    QTRY_VERIFY(pollError()->isVisible());
    QVERIFY(h.texts().contains("Fix the login redirect loop"));
    down = false;
    QMetaObject::invokeMethod(pd, "load", Q_ARG(QVariant, true));
    QTRY_VERIFY(!pollError()->isVisible());

    // the project is the one it opened in, even when the app switches project
    h.backend.m_projectId = "other";
    head = "9d2a4f0e88";
    QMetaObject::invokeMethod(pd, "load", Q_ARG(QVariant, true));
    QTRY_VERIFY2(bar().contains("7be0d13") && bar().contains("9d2a4f0"), qPrintable(bar()));
    QVERIFY(!button()->isEnabled());
    auto review = qobject_cast<QQuickItem *>(h.find("reviewNewCommit"));
    QVERIFY(review && review->isVisible());
    h.shot("pull-detail-moved");
    h.click(review);
    QTRY_VERIFY(button()->isEnabled());
    for (const MockGitHost::Req &r : host.log)
        QVERIFY2(!r.path.contains("/projects/other/"), qPrintable(r.path));

    QCOMPARE(button()->property("text").toString(), QString("Squash and merge at 9d2a4f0"));

    // the click opens the confirm step, where the method is picked; cancel sends nothing
    auto method = [&] { return qobject_cast<QQuickItem *>(h.find("mergeMethod")); };
    QVERIFY(!method()->isVisible());
    h.click(button());
    QTRY_VERIFY2(bar().contains("Merge #42 into main at exactly") && bar().contains("9d2a4f0"), qPrintable(bar()));
    QVERIFY(method()->isVisible());
    QCOMPARE(button()->property("text").toString(), QString("Confirm merge"));
    pd->setProperty("method", "merge");
    h.shot("pull-detail-confirm");
    h.click(qobject_cast<QQuickItem *>(h.find("mergeCancel")));
    QTRY_COMPARE(button()->property("text").toString(), QString("Merge at 9d2a4f0"));

    // Esc leaves the confirm step first; with nothing to step out of it's the panel's
    QVariant stepped;
    h.click(button());
    QTRY_VERIFY(method()->isVisible());
    QMetaObject::invokeMethod(pd, "stepBack", Q_RETURN_ARG(QVariant, stepped));
    QVERIFY(stepped.toBool());
    QTRY_VERIFY(!method()->isVisible());
    QMetaObject::invokeMethod(pd, "stepBack", Q_RETURN_ARG(QVariant, stepped));
    QVERIFY(!stepped.toBool());

    // a double-click on the button opens the confirm step and merges nothing
    {
        const QPoint at = button()->mapToScene(QPointF(button()->width() / 2, button()->height() / 2)).toPoint();
        QTest::mouseMove(&h.view, at);
        stepPause();
        QTest::mouseDClick(&h.view, Qt::LeftButton, {}, at);
        QTRY_VERIFY(method()->isVisible());
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 300);
        QVERIFY(!merged);
        for (const MockGitHost::Req &r : host.log)
            QVERIFY2(r.method != "POST", "a double-click merged");
        stepPause();
        h.click(qobject_cast<QQuickItem *>(h.find("mergeCancel")));
        QTRY_COMPARE(button()->property("text").toString(), QString("Merge at 9d2a4f0"));
    }

    // a refusal from the server: said, and the preview read again
    refuse = 1;
    h.click(button());
    QTRY_VERIFY(method()->isVisible());
    QTRY_VERIFY(pd->property("confirmArmed").toBool());
    h.click(button());
    QTRY_VERIFY(h.texts().contains("the branch moved"));
    QVERIFY(!merged);
    h.click(button());
    QTRY_VERIFY(method()->isVisible());
    QTRY_VERIFY(pd->property("confirmArmed").toBool());
    h.click(button());
    QTRY_VERIFY(merged);
    QStringList posts;
    for (const MockGitHost::Req &r : host.log)
        if (r.method == "POST")
            posts << r.body.value("sha").toString() + " " + r.body.value("method").toString();
    QCOMPARE(posts, (QStringList{"9d2a4f0e88 merge", "9d2a4f0e88 merge"}));
    QTRY_VERIFY2(bar().contains("Merged"), qPrintable(bar()));
    h.shot("pull-detail-merged");
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The request's card in the chat: its state and status as chips, "by" the helper in the
// coordinator's chat, and changed in place by a pr_status.
void SwitchboardTests::pullRequestCardShowsItsStatus() {
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QmlHarness h(760, 400);
    stubPulls(h.backend);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    h.view.rootContext()->setContextProperty("markdown", md);
    QVariantMap e = ev(1, "pull_request", {{"repo", "portal"}, {"number", 42}, {"title", "Fix login"}, {"url", "https://example.invalid/pr/42"},
                                           {"kind", "pull_request"}, {"base", "main"}, {"branch", "sb/fix-login"}, {"draft", true}, {"from", "th_a"}});
    e.insert("thread_id", "th_main");
    h.backend.m_chat.apply(e);
    QVERIFY(h.load("import QtQuick\nListView { id: list; property string agent; width: 760; height: 400; model: backend.chat; delegate: MessageDelegate { columnWidth: 720; onOpenThread: (id) => list.agent = id } }"));
    QTRY_VERIFY(h.texts().contains("#42")); // one line: #42 Fix login · by … · Draft
    QVERIFY(h.texts().contains("Fix login"));
    QVERIFY(h.texts().contains("by Fix login"));
    QVERIFY(h.texts().contains("Draft"));
    QVERIFY(!h.texts().contains("Checks")); // not looked at yet
    // Copy link, before Open: the address on the clipboard, nothing opened; a click on the
    // card (or on Open) opens it; "by <agent>" opens the agent's chat, not the address
    Clipboard clipboard;
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    auto *copy = itemsNamed(h.view.contentItem(), "gitCardCopyLink").value(0);
    QVERIFY(copy && copy->isVisible());
    const qsizetype opened = m_opened.size();
    QGuiApplication::clipboard()->clear();
    h.click(copy);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString("https://example.invalid/pr/42"));
    QTRY_VERIFY(h.texts().contains("Copied"));
    QTest::qWait(100);
    QCOMPARE(m_opened.size(), opened);
    h.click(itemsNamed(h.view.contentItem(), "gitCardBy").value(0));
    QTRY_COMPARE(h.view.rootObject()->property("agent").toString(), QString("th_a"));
    QCOMPARE(m_opened.size(), opened);
    { // a finger hovers nothing: its tap on Copy link, or on "by", still isn't the card's
        static QPointingDevice *touch = QTest::createTouchDevice();
        QTest::mouseMove(&h.view, QPoint(2, 2)); // (the mouse rests elsewhere)
        QTest::qWait(1700);                      // ("Copied" is over)
        h.view.rootObject()->setProperty("agent", "");
        QGuiApplication::clipboard()->clear();
        for (const char *name : {"gitCardCopyLink", "gitCardBy"}) {
            QQuickItem *it = itemsNamed(h.view.contentItem(), name).value(0);
            QVERIFY(it);
            const QPoint at = it->mapToScene(QPointF(it->width() / 2, it->height() / 2)).toPoint();
            QTest::touchEvent(&h.view, touch).press(1, at, &h.view);
            QTest::qWait(30);
            QTest::touchEvent(&h.view, touch).release(1, at, &h.view);
            QTest::qWait(120);
            QCOMPARE(m_opened.size(), opened);
        }
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString("https://example.invalid/pr/42"));
        QTRY_COMPARE(h.view.rootObject()->property("agent").toString(), QString("th_a"));
    }
    auto *card = itemsNamed(h.view.contentItem(), "gitCard").value(0);
    QVERIFY(card);
    const QPoint onIcon = card->mapToScene(QPointF(20, card->height() / 2)).toPoint(); // (the card's own icon: nothing of its own to tap)
    QTest::mouseMove(&h.view, onIcon);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, onIcon);
    QTRY_COMPARE(m_opened.size(), opened + 1);
    QCOMPARE(m_opened.last(), QUrl("https://example.invalid/pr/42"));
    QVariantMap pr42;
    for (const auto &v : std::as_const(h.backend.m_pulls))
        if (v.toMap().value("number").toInt() == 42)
            pr42 = v.toMap();
    QVariantMap s = ev(2, "pr_status", pr42);
    s.insert("thread_id", "th_main");
    QVERIFY(h.backend.m_chat.apply(s));
    QCOMPARE(h.backend.m_chat.rowCount(), 1);
    QTRY_VERIFY(h.texts().contains("Checks failing"));
    QVERIFY(h.texts().contains("Conflicts"));
    QVERIFY(h.texts().contains("Fix the login redirect loop"));
    QVariantMap merged = pr42;
    merged.insert("state", "merged");
    s = ev(3, "pr_status", merged);
    s.insert("thread_id", "th_main");
    h.backend.m_chat.apply(s);
    QTRY_VERIFY(h.texts().contains("Merged"));
    QVERIFY(!h.texts().contains("Conflicts")); // (only an open request's)
    // a request that comes next joins the first's card: one card, their edge shared
    QVariantMap e43 = ev(4, "pull_request", {{"repo", "portal"}, {"number", 43}, {"title", "Fix logout"}, {"kind", "pull_request"},
                                             {"base", "main"}, {"branch", "sb/fix-logout"}, {"draft", true}, {"from", "th_a"}});
    e43.insert("thread_id", "th_main");
    h.backend.m_chat.apply(e43);
    QTRY_COMPARE(itemsNamed(h.view.contentItem(), "gitCard").size(), 2);
    {
        QQuickItem *first = nullptr, *second = nullptr;
        for (auto *c : itemsNamed(h.view.contentItem(), "gitCard")) {
            const qreal y = c->mapToScene(QPointF()).y();
            if (!first || y < first->mapToScene(QPointF()).y()) { second = first; first = c; } else second = c;
        }
        QTRY_COMPARE(first->property("bottomLeftRadius").toReal(), 0.0);
        QCOMPARE(second->property("topLeftRadius").toReal(), 0.0);
        QTRY_COMPARE(second->mapToScene(QPointF()).y(), first->mapToScene(QPointF(0, first->height())).y() - 1);
    }
    QVERIFY2(h.warnings.filter("MessageDelegate").isEmpty() && h.warnings.filter("PrStatusChips").isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Opt-in pictures of the pull requests (stubbed: nothing is fetched), dark and light: the
// coordinator's chat with its helpers' cards beside the panel, the project view, the empty
// panel, a narrow window, and a helper's own chat.
void SwitchboardTests::pullRequestStateShots() {
    const QString dir = qEnvironmentVariable("SB_SHOTS");
    if (dir.isEmpty() || qEnvironmentVariableIsEmpty("SB_STATE_SHOTS"))
        QSKIP("set SB_SHOTS and SB_STATE_SHOTS");
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    const QMap<QString, QByteArray> palettes{
        {"dark", "accent = \"#7aa2f7\"\nbackground = \"#1a1b26\"\nlighter_background = \"#24283b\"\ndark_background = \"#16161e\"\nselection = \"#283457\"\n"
                 "muted = \"#414868\"\nforeground = \"#a9b1d6\"\nbright_foreground = \"#c0caf5\"\ndark_foreground = \"#565f89\"\nred = \"#f7768e\"\n"
                 "green = \"#9ece6a\"\nyellow = \"#e0af68\"\ncyan = \"#7dcfff\"\nmagenta = \"#bb9af7\"\n"},
        {"light", "accent = \"#1e66f5\"\nbackground = \"#eff1f5\"\nlighter_background = \"#dce0e8\"\ndark_background = \"#e3e4e8\"\nselection = \"#ccd0da\"\n"
                  "muted = \"#acb0be\"\nforeground = \"#4c4f69\"\nbright_foreground = \"#4c4f69\"\ndark_foreground = \"#9ca0b0\"\nred = \"#d20f39\"\n"
                  "green = \"#40a02b\"\nyellow = \"#df8e1d\"\ncyan = \"#179299\"\nmagenta = \"#ea76cb\"\n"},
    };
    for (auto pal = palettes.begin(); pal != palettes.end(); ++pal) {
        QTemporaryDir themeDir;
        QDir(themeDir.path()).mkpath("theme");
        QFile colors(themeDir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly));
        colors.write(pal.value());
        colors.close();
        Theme theme(themeDir.path());
        Markdown md(&theme);
        PreviewSandbox preview;
        Clipboard clipboard;
        for (const bool narrow : {false, true}) {
            if (narrow && pal.key() != "dark")
                continue;
            QmlHarness h(narrow ? 900 : 1280, 820);
            h.view.rootContext()->setContextProperty("theme", &theme);
            h.view.rootContext()->setContextProperty("markdown", &md);
            h.view.rootContext()->setContextProperty("preview", &preview);
            h.view.rootContext()->setContextProperty("clipboard", &clipboard);
            stubPulls(h.backend);
            h.backend.m_threadId = "th_main";
            auto in = [](qint64 id, const QString &type, const QVariantMap &payload) {
                QVariantMap e = ev(id, type, payload);
                e.insert("thread_id", "th_main");
                return e;
            };
            qint64 id = 0;
            QVariantList evs{in(++id, "user_message", {{"text", "Fix the login redirect loop, and add an audit log for admin actions."}}),
                             in(++id, "assistant_text", {{"message_id", "a1"}, {"text", "Two agents are on it: one for the login fix, one for the audit log. Each opens a draft when its work is ready."}})};
            for (auto v = h.backend.m_pulls.crbegin(); v != h.backend.m_pulls.crend(); ++v) { // (the oldest first)
                const QVariantMap p = v->toMap();
                if (h.backend.rootChat(p.value("thread_id").toString()) != "th_main" || p.value("state") == "closed")
                    continue;
                evs << in(++id, "pull_request", {{"repo", p.value("repo")}, {"number", p.value("number")}, {"title", p.value("title")}, {"url", p.value("url")},
                                                 {"kind", "pull_request"}, {"base", "main"}, {"branch", p.value("branch")}, {"draft", true}, {"from", p.value("thread_id")}});
                evs << in(++id, "pr_status", p);
            }
            evs << in(++id, "assistant_text", {{"message_id", "a2"}, {"text", "The audit log's retention job is merged. The login fix has a conflict with `main`; its agent is merging it in."}});
            h.backend.m_chat.load(evs);
            QVERIFY(h.load("import QtQuick\nimport QtQuick.Layouts\nimport QtQuick.Controls.Material\n"
                           "Rectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong\n"
                           " RowLayout { anchors.fill: parent; spacing: 0\n"
                           "  ChatPane { Layout.fillWidth: true; Layout.fillHeight: true; openTab: \"pulls\" }\n"
                           "  PullsPanel { Layout.fillHeight: true; Layout.preferredWidth: Math.min(560, parent.width * 0.4) } } }"));
            emit h.backend.threadSelected();
            emit h.backend.threadChanged();
            QTest::qWait(300);
            const QString tag = narrow ? "narrow-" + pal.key() : pal.key();
            h.shot("pulls-" + tag);
            auto noWarnings = [&] {
                QStringList bad;
                for (const QString &w : h.warnings)
                    if (!w.contains("Connection refused") && !w.contains("setBackend"))
                        bad << w;
                return bad.join("\n");
            };
            QVERIFY2(noWarnings().isEmpty(), qPrintable(noWarnings()));
            if (narrow)
                continue;
            QObject *pp = h.find("pullsPanel");
            QVERIFY(pp);
            pp->setProperty("scope", "project");
            h.shot("pulls-project-" + tag);
            // a helper's own chat: its card, and the panel on its tree
            QVariantList own;
            id = 100;
            for (auto v = h.backend.m_pulls.crbegin(); v != h.backend.m_pulls.crend(); ++v) { // (the oldest first)
                const QVariantMap p = v->toMap();
                if (p.value("thread_id") != "th_a")
                    continue;
                QVariantMap e = ev(++id, "pull_request", {{"repo", p.value("repo")}, {"number", p.value("number")}, {"title", p.value("title")}, {"url", p.value("url")},
                                                          {"kind", "pull_request"}, {"base", "main"}, {"branch", p.value("branch")}, {"draft", true}});
                e.insert("thread_id", "th_a");
                QVariantMap s = ev(++id, "pr_status", p);
                s.insert("thread_id", "th_a");
                own << e << s;
            }
            pp->setProperty("scope", "chat");
            h.backend.m_threadId = "th_a";
            h.backend.m_chat.load(own);
            emit h.backend.threadSelected();
            emit h.backend.threadChanged();
            QTest::qWait(200);
            h.shot("pulls-helper-" + tag);
            // nothing yet
            h.backend.m_pulls.clear();
            emit h.backend.pullsChanged();
            h.shot("pulls-empty-" + tag);
            QVERIFY2(noWarnings().isEmpty(), qPrintable(noWarnings()));
        }
    }
}

// A request in full, in the window: its tabs switch and stay as they were left, a file opens
// its diff, a line takes a comment for the agent, the box posts on the host or to the agent
// and keeps its text through a close, a chat's file:line chip opens the diff there, and what
// the branch has without a request opens in the same place.
void SwitchboardTests::pullOpensInOneView() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedDock(mw);
    mw.backend.m_server.insert("pull_preview", true);
    mw.backend.m_server.insert("pull_review", true);
    const QString head(40, 'a');
    QJsonArray comments{QJsonObject{{"author", "mara"}, {"body", "Can this go in on Monday?"}, {"at", "2026-01-05T09:00:00Z"}}};
    QString longPatch = "@@ -1,200 +1,200 @@\n";
    for (int i = 1; i <= 200; ++i)
        longPatch += i % 7 == 0 ? QString("-old line %1\n+new line %1\n").arg(i) : QString(" line %1\n").arg(i);
    bool refuse = true;
    const auto seeded = mw.custom;
    const QString at = "/projects/" + mw.pid + "/pulls/portal/42";
    mw.custom = [&, seeded](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.method == "GET" && r.path == at + "/preview") {
            out = QJsonDocument(QJsonObject{{"repo", "portal"}, {"number", 42}, {"kind", "pull_request"}, {"title", "Fix the login form"}, {"state", "open"},
                      {"draft", false}, {"branch", "sb/fix-login"}, {"base", "main"}, {"head_sha", head}, {"description_html", ""}, {"additions", 9}, {"deletions", 3},
                      {"changed_files", 4}, {"files_truncated", false}, {"url", "https://example.invalid/portal/pull/42"}, {"fetched", QDateTime::currentMSecsSinceEpoch()},
                      {"commits", QJsonArray{QJsonObject{{"sha", head}, {"title", "Fix the login form"}, {"author", "sb-agent"}}}}, {"files", QJsonArray{}},
                      {"checks", QJsonObject{{"state", "passing"}, {"runs", QJsonArray{QJsonObject{{"name", "build"}, {"status", "passing"}, {"seconds", 61}}}}}},
                      {"reviews", QJsonArray{QJsonObject{{"author", "jonas-k"}, {"state", "commented"}, {"body", "Reads well."}, {"at", "2026-01-05T10:00:00Z"}}}},
                      {"threads", QJsonArray{QJsonObject{{"path", "src/auth/session.ts"}, {"line", 3}, {"resolved", false},
                          {"comments", QJsonArray{QJsonObject{{"author", "jonas-k"}, {"body", "Why twice?"}, {"at", "2026-01-05T11:00:00Z"}}}}}}},
                      {"unresolved", 1}, {"related", QJsonArray{}}, {"comments", comments}, {"comment_as", "mara"},
                      {"agent", QJsonObject{{"thread_id", "h1"}, {"title", "Fix the login form"}, {"status", "idle"}, {"advisor", "none"}}},
                      {"gates", QJsonArray{QJsonObject{{"key", "open"}, {"ok", true}, {"label", "Open"}}}}, {"mergeable", true}, {"blocked", ""}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path == at + "/diff") {
            auto f = [](const char *path, int a, int d, const QString &patch, const char *omitted = "", const char *old = "") {
                return QJsonObject{{"path", path}, {"old_path", old}, {"status", "modified"}, {"additions", a}, {"deletions", d}, {"patch", patch}, {"omitted", omitted}};
            };
            out = QJsonDocument(QJsonObject{{"head_sha", head}, {"files_truncated", false}, {"files", QJsonArray{
                f("assets/logo.png", 0, 0, "", "binary"), f("src/auth/LoginForm.tsx", 28, 28, longPatch),
                f("src/auth/session.ts", 2, 0, "@@ -1 +1,3 @@\n x\n+y\n+z"), f("src/util.ts", 0, 0, "", "renamed", "src/helpers.ts")}}}).toJson();
            return true;
        }
        if (r.method == "POST" && r.path == at + "/comments") {
            if (refuse) {
                refuse = false;
                status = 502;
                out = R"({"error":"GitHub: this conversation is locked"})";
                return true;
            }
            const QJsonObject c{{"author", "mara"}, {"body", r.body.value("body").toString()}, {"at", "2026-01-05T12:00:00Z"}};
            comments.append(c);
            out = QJsonDocument(c).toJson();
            return true;
        }
        return seeded(r, status, out);
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    mw.backend.selectThread("h1");
    QTRY_COMPARE(mw.backend.threadId(), QString("h1"));
    auto named = [&](const char *name) { return itemsNamed(w->contentItem(), name).value(0); };
    auto click = [&](QQuickItem *i) {
        stepPause();
        QTest::mouseClick(w, Qt::LeftButton, {}, i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint());
    };
    auto js = [&](const QString &code) { QQmlExpression e(qmlContext(w), w, code); return e.evaluate(); };
    auto *dialog = w->findChild<QObject *>("pullsDialog");
    winDo(w, "win.inspect('pulls')");
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_COMPARE(itemsNamed(w->contentItem(), "pullRow").size(), 1);
    QTRY_COMPARE(itemsNamed(w->contentItem(), "branchRow").size(), 1); // (infra: portal's commits are the request's)
    click(named("pullRow"));
    QObject *pd = nullptr;
    QTRY_VERIFY((pd = dialog->findChild<QObject *>("pullDetail")));
    QTRY_VERIFY(named("pullTab-changes") && named("pullTab-changes")->isVisible());
    QTRY_VERIFY(dialog->property("width").toReal() > 1100); // (a diff wants the room)
    QVERIFY(named("pullOverview")->isVisible() && !named("pullChanges")->isVisible() && !named("pullComments")->isVisible());
    mw.shot(w, "pull-overview");

    // Changes: the first file with something to read, then the one picked; scrolled, it stays
    click(named("pullTab-changes"));
    QTRY_VERIFY(named("pullChanges")->isVisible() && !named("pullOverview")->isVisible());
    QObject *files = named("pullChanges");
    auto *diff = files->findChild<QQuickItem *>("diffView");
    QVERIFY(diff);
    QTRY_COMPARE(diff->property("path").toString(), QString("src/auth/LoginForm.tsx"));
    QTRY_VERIFY(diff->property("reviewable").toBool());
    QQuickItem *list = nullptr;
    for (auto *i : diff->findChildren<QQuickItem *>())
        if (i->inherits("QQuickListView") && (!list || i->height() > list->height()))
            list = i;
    QVERIFY(list);
    QTRY_VERIFY(!diff->property("restoring").toBool()); // (new lines go to their saved place first)
    QVERIFY(settledOn(*w, diff));
    const QPointF mid = diff->mapToScene(QPointF(diff->width() / 2, diff->height() / 2));
    for (int i = 0; i < 6; ++i) {
        QWheelEvent e(mid, w->mapToGlobal(mid), {}, {0, -120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        e.setTimestamp(1000 + i * 20);
        QCoreApplication::sendEvent(w, &e);
        QTRY_VERIFY(!list->property("moving").toBool()); // (a notch cuts the last one's glide short: how far depends on the frame rate)
    }
    QVERIFY(list->property("contentY").toReal() > 200);
    const qreal y = list->property("contentY").toReal();
    click(named("pullTab-overview"));
    QTRY_VERIFY(named("pullOverview")->isVisible());
    const int polls = mw.host.count("GET", at + "/preview");
    QMetaObject::invokeMethod(pd, "load", Q_ARG(QVariant, true)); // (a poll meanwhile)
    QTRY_VERIFY(mw.host.count("GET", at + "/preview") > polls && !pd->property("loading").toBool());
    click(named("pullTab-changes"));
    QTRY_VERIFY(named("pullChanges")->isVisible());
    QCOMPARE(list->property("contentY").toReal(), y);

    // a line's comment, for the agent
    diff->forceActiveFocus();
    auto composer = [&] { return diff->property("composer").value<QJSValue>().toVariant().toMap(); };
    QTest::mouseClick(w, Qt::LeftButton, {}, mid.toPoint());
    QTRY_VERIFY(diff->property("keysHere").toBool());
    QTest::keyClick(w, Qt::Key_Down);
    QTest::keyClick(w, Qt::Key_C);
    QTRY_COMPARE(composer().value("path").toString(), QString("src/auth/LoginForm.tsx"));
    mw.shot(w, "pull-changes");
    QTest::keyClick(w, Qt::Key_Escape); // (an empty box goes at once; the view stays)
    QTRY_VERIFY(composer().isEmpty());
    QVERIFY(dialog->property("visible").toBool());

    // Comments: a thread's line opens its diff there
    click(named("pullTab-comments"));
    QTRY_COMPARE(itemsNamed(w->contentItem(), "pullComment").size(), 2); // (the comment, the review's words)
    QCOMPARE(itemsNamed(w->contentItem(), "pullThread").size(), 1);
    mw.shot(w, "pull-comments");
    auto *line = named("threadLine");
    QTest::mouseClick(w, Qt::LeftButton, {}, line->mapToScene(QPointF(20, line->height() / 2)).toPoint());
    QTRY_COMPARE(pd->property("tab").toString(), QString("changes"));
    QTRY_COMPARE(diff->property("path").toString(), QString("src/auth/session.ts"));
    QTRY_COMPARE(diff->property("cursor").toInt(), 3); // (line 3, under the hunk's header)

    // the box: its text outlives a tab, a refusal and a close
    click(named("pullTab-comments"));
    auto *box = named("pullCommentText");
    auto *post = named("pullPostComment"), *ask = named("pullAskAgent");
    QVERIFY(!post->isEnabled() && !ask->isEnabled());
    click(box);
    mw.type(w, "Yes, ship it");
    click(post);
    QTRY_VERIFY(named("pullCommentError") && named("pullCommentError")->isVisible());
    QVERIFY(named("pullCommentError")->property("text").toString().contains("locked"));
    QCOMPARE(box->property("text").toString(), QString("Yes, ship it"));
    click(named("pullClose"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    winDo(w, "win.inspect('pulls')");
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_COMPARE(itemsNamed(w->contentItem(), "pullRow").size(), 1);
    click(named("pullRow"));
    QTRY_VERIFY(named("pullTab-comments") && named("pullTab-comments")->isVisible());
    click(named("pullTab-comments"));
    QTRY_COMPARE(named("pullCommentText")->property("text").toString(), QString("Yes, ship it"));
    click(named("pullPostComment"));
    QTRY_COMPARE(itemsNamed(w->contentItem(), "pullComment").size(), 3);
    QCOMPARE(comments.last().toObject().value("body").toString(), QString("Yes, ship it"));
    QTRY_COMPARE(named("pullCommentText")->property("text").toString(), QString());
    QCOMPARE(mw.host.count("POST", at + "/comments"), 2);

    // to the agent instead: which request, then the words
    click(named("pullCommentText"));
    mw.type(w, "Add a test");
    click(named("pullAskAgent"));
    QTRY_COMPARE(mw.host.count("POST", "/threads/h1/messages"), 1);
    QString said;
    for (const MockGitHost::Req &r : mw.host.log)
        if (r.method == "POST" && r.path == "/threads/h1/messages")
            said = r.body.value("text").toString();
    QVERIFY2(said.startsWith("About portal #42") && said.endsWith("Add a test"), qPrintable(said));
    auto *toast = w->findChild<QQuickItem *>("toast"); // over the view, not under it
    QTRY_VERIFY(toast->isVisible() && toast->property("message").toString().contains("agent"));
    QCOMPARE(toast->parentItem()->metaObject()->className(), "QQuickOverlay");

    // a chat's file:line chip: from the closed view to that line
    click(named("pullClose"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(QByteArray(toast->parentItem()->metaObject()->className()) != "QQuickOverlay");
    js("Review.reveal('portal', 'src/auth/session.ts', 'new', 2, '')");
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY((pd = dialog->findChild<QObject *>("pullDetail")));
    QTRY_COMPARE(pd->property("tab").toString(), QString("changes"));
    diff = named("pullChanges")->findChild<QQuickItem *>("diffView");
    QTRY_COMPARE(diff->property("path").toString(), QString("src/auth/session.ts"));
    QTRY_COMPARE(diff->property("cursor").toInt(), 2);

    // a repository without a request: its branch, then back to the list
    js("Review.reveal('infra', 'assets/logo.png', 'new', 1, '')");
    QTRY_VERIFY(dialog->findChild<QObject *>("branchDetail"));
    QTRY_VERIFY(!dialog->findChild<QObject *>("pullDetail"));
    QTRY_COMPARE(named("diffFile")->property("text").toString(), QString("assets/logo.png"));
    mw.shot(w, "pull-branch");
    click(named("branchBack"));
    QTRY_VERIFY(named("pullRow") && named("pullRow")->isVisible());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// a chip on a review comment while the agent's branch is ahead and read last; a second chip
// into a branch; Back while a comment is posted; unsent comments once the request is merged
void SwitchboardTests::pullChipsAndDrafts_data() {
    QTest::addColumn<int>("which");
    QTest::newRow("chip-comment-branch-ahead") << 1;
    QTest::newRow("branch-chip-second-time") << 2;
    QTest::newRow("back-while-posting") << 3;
    QTest::newRow("drafts-on-merged") << 4;
}

void SwitchboardTests::pullChipsAndDrafts() {
    QFETCH(int, which);
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedDock(mw);
    mw.backend.m_server.insert("pull_preview", true);
    mw.backend.m_server.insert("pull_review", true);
    const QString head(40, 'a');
    const QString at = "/projects/" + mw.pid + "/pulls/portal/42";
    const auto seeded = mw.custom;
    mw.custom = [&, seeded](const MockGitHost::Req &r, int &status, QByteArray &out) {
        mw.host.getDelayMs = which == 1 && r.path == "/threads/h1/changes" ? 700 : 0; // (runs git in a container)
        if (r.path == at + "/preview") {
            out = QJsonDocument(QJsonObject{{"repo", "portal"}, {"number", 42}, {"kind", "pull_request"}, {"title", "Fix the login form"}, {"state", which == 4 ? "merged" : "open"},
                  {"branch", "sb/fix-login"}, {"base", "main"}, {"head_sha", head}, {"description_html", ""}, {"changed_files", 2},
                  {"url", "https://example.invalid/portal/pull/42"}, {"commits", QJsonArray{}}, {"files", QJsonArray{}},
                  {"checks", QJsonObject{{"state", "unknown"}, {"runs", QJsonArray{}}}}, {"reviews", QJsonArray{}}, {"threads", QJsonArray{}}, {"unresolved", 0},
                  {"related", QJsonArray{}}, {"comments", QJsonArray{}}, {"agent", QJsonObject{{"thread_id", "h1"}, {"title", "Fix the login form"}, {"status", "idle"}, {"advisor", "none"}}},
                  {"gates", QJsonArray{}}, {"mergeable", false}, {"blocked", ""}}).toJson();
            return true;
        }
        if (r.path == at + "/diff") {
            auto f = [](const char *p) { return QJsonObject{{"path", p}, {"additions", 2}, {"deletions", 0}, {"patch", "@@ -1 +1,3 @@\n x\n+y\n+z"}}; };
            out = QJsonDocument(QJsonObject{{"head_sha", head}, {"files", QJsonArray{f("src/auth/LoginForm.tsx"), f("src/auth/session.ts")}}}).toJson();
            return true;
        }
        if (r.method == "POST" && r.path == at + "/comments") {
            out = R"({"author":"mara","body":"hello","at":"2026-01-05T12:00:00Z"})";
            return true;
        }
        if (r.path == "/threads/h1/changes") {
            auto f = [](const char *p) { return QJsonObject{{"path", p}, {"added", 2}, {"removed", 0}, {"patch", "@@ -1 +1,3 @@\n x\n+y\n+z"}}; };
            auto repo = [&](const char *n, const QString &h) { return QJsonObject{{"repo", n}, {"branch", "sb/fix-login"}, {"base", "main"}, {"head", h}, {"commits", QJsonArray{"a b"}}, {"files", QJsonArray{f("src/auth/LoginForm.tsx"), f("src/auth/session.ts")}}}; };
            out = QJsonDocument(QJsonArray{repo("portal", which == 1 ? QString(40, 'd') : head), repo("infra", QString(40, 'b'))}).toJson();
            return true;
        }
        if (r.path == "/threads/h1/review") {
            out = QJsonDocument(QJsonObject{{"comments", QJsonArray{QJsonObject{{"id", "c1"}, {"repo", "portal"}, {"path", "src/auth/session.ts"}, {"side", "new"}, {"line_start", 2}, {"line_end", 2},
                  {"commit", head}, {"body", "why"}, {"state", which == 4 ? "draft" : "replied"}, {"replies", QJsonArray{}}}}}}).toJson();
            return true;
        }
        return seeded(r, status, out);
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    mw.backend.selectThread("h1");
    QTRY_COMPARE(mw.backend.threadId(), QString("h1"));
    QTest::qWait(300);
    auto named = [&](const char *n) { return itemsNamed(w->contentItem(), n).value(0); };
    auto js = [&](const QString &code) { QQmlExpression e(qmlContext(w), w, code); return e.evaluate(); };
    auto *dialog = w->findChild<QObject *>("pullsDialog");
    auto *pp = w->findChild<QObject *>("pullsPanel");
    auto path = [&] { auto *d = named("diffFile"); return d ? d->property("text").toString() : QString(); };
    if (which == 1) {
        js("Review.reveal('portal', 'src/auth/session.ts', 'new', 2, 'c1')");
        QTRY_VERIFY(dialog->findChild<QObject *>("pullDetail"));
        QTRY_COMPARE(path(), QString("src/auth/session.ts"));
        const int reads = mw.host.count("GET", "/threads/h1/changes"); // (a turn's end publishes the branch)
        for (const char *status : {"running", "idle"}) {
            auto th = mw.backend.m_threads.value("h1").toMap();
            th["status"] = status;
            mw.backend.m_threads["h1"] = th;
            emit mw.backend.threadsChanged();
        }
        QTRY_VERIFY(mw.host.count("GET", "/threads/h1/changes") > reads);
    } else if (which == 2) {
        js("Review.reveal('infra', 'src/auth/session.ts', 'new', 2, '')");
        QTRY_COMPARE(path(), QString("src/auth/session.ts"));
        js("pullsDialog.close()");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTest::qWait(300);
        js("Review.reveal('infra', 'src/auth/session.ts', 'new', 2, '')");
        QTRY_VERIFY(dialog->findChild<QObject *>("branchDetail"));
        QTRY_COMPARE(path(), QString("src/auth/session.ts"));
    } else if (which == 3) {
        winDo(w, "win.inspect('pulls')");
        QMetaObject::invokeMethod(pp, "openDetail", Q_ARG(QVariant, "portal"), Q_ARG(QVariant, 42));
        QObject *pd = nullptr;
        QTRY_VERIFY((pd = dialog->findChild<QObject *>("pullDetail")));
        QTRY_VERIFY(!pd->property("pv").isNull());
        pd->setProperty("tab", "comments");
        QTRY_VERIFY(named("pullCommentText"));
        named("pullCommentText")->setProperty("text", "hello");
        QMetaObject::invokeMethod(pd, "comment", Q_ARG(QVariant, "hello"));
        pp->setProperty("detail", QVariant::fromValue(nullptr)); // Back, before the answer
        QTRY_COMPARE(mw.host.count("POST", at + "/comments"), 1);
        QTRY_VERIFY(!js("JSON.stringify(Review.pullDrafts)").toString().contains("hello"));
    } else {
        for (auto &p : mw.backend.m_pulls) { auto m = p.toMap(); if (m["thread_id"] == "h1") { m["state"] = "merged"; m["draft"] = false; p = m; } }
        emit mw.backend.pullsChanged();
        QTest::qWait(300);
        winDo(w, "win.inspect('pulls')");
        QTRY_VERIFY(itemsNamed(w->contentItem(), "branchRow").size() == 1);
        QMetaObject::invokeMethod(pp, "openDetail", Q_ARG(QVariant, "portal"), Q_ARG(QVariant, 42));
        QObject *pd = nullptr;
        QTRY_VERIFY((pd = dialog->findChild<QObject *>("pullDetail")));
        QTRY_VERIFY(!pd->property("pv").isNull());
        pd->setProperty("tab", "changes");
        auto *bar = named("reviewBar");
        QTRY_VERIFY(bar && bar->property("shown").toBool());
    }
}

// An older server (no pull_review): the diff is the agent's branch, and the box speaks only
// to the agent.
void SwitchboardTests::pullOnAnOlderServer() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedDock(mw);
    mw.backend.m_server.insert("pull_preview", true);
    const auto seeded = mw.custom;
    mw.custom = [&, seeded](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.path != "/projects/" + mw.pid + "/pulls/portal/42/preview")
            return seeded(r, status, out);
        out = QJsonDocument(QJsonObject{{"repo", "portal"}, {"number", 42}, {"kind", "pull_request"}, {"title", "Fix the login form"}, {"state", "open"},
                  {"branch", "sb/fix-login"}, {"base", "main"}, {"head_sha", QString(40, 'c')}, {"description_html", ""}, {"changed_files", 2},
                  {"url", "https://example.invalid/portal/pull/42"}, {"commits", QJsonArray{}}, {"files", QJsonArray{}},
                  {"checks", QJsonObject{{"state", "unknown"}, {"runs", QJsonArray{}}}}, {"reviews", QJsonArray{}}, {"threads", QJsonArray{}}, {"unresolved", 0},
                  {"related", QJsonArray{}}, {"agent", QJsonObject{{"thread_id", "h1"}, {"title", "Fix the login form"}, {"status", "idle"}, {"advisor", "none"}}},
                  {"gates", QJsonArray{}}, {"mergeable", false}, {"blocked", ""}}).toJson();
        return true;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    mw.backend.selectThread("h1");
    winDo(w, "win.inspect('pulls')");
    auto *pp = w->findChild<QObject *>("pullsPanel");
    QMetaObject::invokeMethod(pp, "openDetail", Q_ARG(QVariant, "portal"), Q_ARG(QVariant, 42));
    QObject *pd = nullptr;
    QTRY_VERIFY((pd = pp->findChild<QObject *>("pullDetail")));
    QTRY_VERIFY(!pd->property("pv").isNull());
    pd->setProperty("tab", "changes");
    auto named = [&](const char *name) { return itemsNamed(w->contentItem(), name).value(0); };
    QTRY_COMPARE(named("diffFile")->property("text").toString(), QString("src/auth/LoginForm.tsx"));
    QVERIFY(named("diffNote")->property("text").toString().contains("The agent's branch as it is now; the request is at ccccccc"));
    QVERIFY(named("diffView")->property("reviewable").toBool()); // (it is the agent's branch)
    pd->setProperty("tab", "comments");
    QTRY_VERIFY(named("pullAskAgent")->isVisible());
    QVERIFY(!named("pullPostComment")->isVisible());
    for (const MockGitHost::Req &r : mw.host.log)
        QVERIFY2(!r.path.endsWith("/diff"), qPrintable(r.path));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Real CI names, several failing, a narrow panel: every gate chip stays inside the strip,
// its label whole.
void SwitchboardTests::pullDetailGateChipsFit() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path != "/projects/pj/pulls/portal/42/preview" || r.method != "GET")
            return false;
        QJsonArray runs;
        for (const char *n : {"The app's tests (Qt 6, offscreen)", "Shell scripts", "Android instrumentation (API 34)"})
            runs.append(QJsonObject{{"name", n}, {"status", "failing"}, {"seconds", 372}});
        runs.append(QJsonObject{{"name", "build"}, {"status", "passing"}, {"seconds", 61}});
        body = QJsonDocument(QJsonObject{{"repo", "portal"}, {"number", 42}, {"kind", "pull_request"}, {"title", "Fix the login redirect loop"}, {"state", "open"},
                                         {"draft", false}, {"branch", "sb/fix-login"}, {"base", "main"}, {"head_sha", "7be0d13f42"}, {"description_html", ""},
                                         {"additions", 12}, {"deletions", 3}, {"changed_files", 1}, {"files_truncated", false}, {"url", "https://example.invalid/portal/pull/42"},
                                         {"commits", QJsonArray{QJsonObject{{"sha", "7be0d13f42"}, {"title", "Stop the redirect loop"}, {"author", "sb-agent"}}}},
                                         {"files", QJsonArray{QJsonObject{{"path", "src/auth.ts"}, {"additions", 12}, {"deletions", 3}}}},
                                         {"checks", QJsonObject{{"state", "failing"}, {"runs", runs}}},
                                         {"reviews", QJsonArray{}}, {"threads", QJsonArray{}}, {"unresolved", 1}, {"related", QJsonArray{}},
                                         {"agent", QJsonObject{{"thread_id", "th_a"}, {"title", "Fix login"}, {"status", "idle"}, {"advisor", "none"}}},
                                         {"gates", QJsonArray{QJsonObject{{"key", "open"}, {"ok", true}, {"label", "Open"}},
                                                              QJsonObject{{"key", "checks"}, {"ok", false}, {"label", "Checks passing"},
                                                                          {"detail", "failing: The app's tests (Qt 6, offscreen), Shell scripts, Android instrumentation (API 34)"}},
                                                              QJsonObject{{"key", "conflict"}, {"ok", true}, {"label", "No conflicts"}},
                                                              QJsonObject{{"key", "advisor"}, {"ok", true}, {"label", "No advisor set"}},
                                                              QJsonObject{{"key", "changes"}, {"ok", true}, {"label", "No changes requested"}},
                                                              QJsonObject{{"key", "threads"}, {"ok", false}, {"label", "Threads resolved"}}}},
                                         {"mergeable", false}, {"blocked", "Checks passing"}}).toJson();
        return true;
    };
    AppHarness h(host.url(), "dark", 560, 640);
    h.backend.m_projectId = "pj";
    QVERIFY2(h.load(R"(Rectangle { color: Ui.sidebar
            PullDetail { objectName: "pd"; anchors.fill: parent; repo: "portal"; number: 42 } })"), qPrintable(h.warnings.join("\n")));
    QMetaObject::invokeMethod(h.find("pd"), "load", Q_ARG(QVariant, false));
    QTRY_VERIFY(h.texts().contains("Fix the login redirect loop"));
    auto strip = qobject_cast<QQuickItem *>(h.find("pullGates"));
    QVERIFY(strip);
    auto right = [&] { return strip->mapToScene(QPointF(strip->width(), 0)).x(); };
    // (the strip is laid out a frame later; read afresh each time: a reload makes the chips again)
    QTRY_VERIFY(([&] {
        const auto gates = itemsNamed(strip, "pullGate");
        return !gates.isEmpty() && std::all_of(gates.begin(), gates.end(), [&](QQuickItem *c) { return c->mapToScene(QPointF(c->width(), 0)).x() <= right() + 0.5; });
    }()));
    int chips = 0;
    QString checks, tip;
    for (QQuickItem *c : itemsNamed(strip, "pullGate")) {
        ++chips;
        const QString text = c->property("text").toString();
        if (text.startsWith("Checks")) {
            checks = text;
            tip = c->property("tip").toString();
        }
        QVERIFY2(c->width() >= c->implicitWidth(), qPrintable(text));
    }
    QCOMPARE(chips, 4); // (no advisor: no chip for it)
    QCOMPARE(checks, QString("Checks 1/4 · 3 failing"));
    QCOMPARE(tip, QString("failing: The app's tests (Qt 6, offscreen), Shell scripts, Android instrumentation (API 34)"));
    h.shot("pull-detail-gates-narrow");
}

// A request no checks ran on: a muted chip that isn't counted as green, nothing waited for
// after a push; checks that hold the merge say why.
void SwitchboardTests::pullDetailWithoutChecks() {
    QString state = "none", note, head = "7be0d13f42";
    bool older = false; // (a server that holds a request without checks)
    QJsonArray runs;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path != "/projects/pj/pulls/portal/42/preview" || r.method != "GET")
            return false;
        const bool ok = state == "none" && !older;
        const auto gate = [](const char *key, bool ok, const char *label) { return QJsonObject{{"key", key}, {"ok", ok}, {"label", label}}; };
        body = QJsonDocument(QJsonObject{{"repo", "portal"}, {"number", 42}, {"kind", "pull_request"}, {"title", "Fix the login redirect loop"}, {"state", "open"},
                                         {"draft", false}, {"branch", "sb/fix-login"}, {"base", "main"}, {"head_sha", head},
                                         {"description_html", "<p>Signing in from a deep link no longer loops back to the login page.</p>"},
                                         {"additions", 12}, {"deletions", 3}, {"changed_files", 1}, {"url", "https://example.invalid/portal/pull/42"},
                                         {"commits", QJsonArray{QJsonObject{{"sha", head}, {"title", "Stop the redirect loop"}, {"author", "sb-agent"}}}},
                                         {"files", QJsonArray{QJsonObject{{"path", "src/auth.ts"}, {"additions", 12}, {"deletions", 3}}}},
                                         {"checks", QJsonObject{{"state", state}, {"note", note}, {"runs", runs}}},
                                         {"reviews", QJsonArray{}}, {"threads", QJsonArray{}}, {"unresolved", 0}, {"related", QJsonArray{}},
                                         {"agent", QJsonObject{{"thread_id", "th_a"}, {"title", "Fix login"}, {"status", "idle"}, {"advisor", "none"}}},
                                         {"gates", QJsonArray{gate("open", true, "Open"), gate("checks", ok, ok ? "No checks ran" : "Checks passing"),
                                                              gate("conflict", true, "No conflicts"), gate("draft", true, "Ready for review"),
                                                              gate("changes", true, "No changes requested"), gate("threads", true, "Threads resolved")}},
                                         {"mergeable", ok}, {"blocked", ok ? "" : "Checks passing"}}).toJson();
        return true;
    };
    AppHarness h(host.url(), "dark", 900, 640);
    h.backend.m_projectId = "pj";
    QVERIFY2(h.load(R"(Rectangle { color: Ui.sidebar
            PullDetail { objectName: "pd"; anchors.fill: parent; repo: "portal"; number: 42 } })"), qPrintable(h.warnings.join("\n")));
    auto load = [&] { QMetaObject::invokeMethod(h.find("pd"), "load", Q_ARG(QVariant, true)); };
    load();
    QTRY_VERIFY2(h.texts().contains("All 4 gates green."), qPrintable(h.texts()));
    QQuickItem *chip = itemsNamed(qobject_cast<QQuickItem *>(h.find("pullGates")), "pullGate").value(0);
    QVERIFY(chip);
    QCOMPARE(chip->property("text").toString(), QString("No checks ran"));
    QCOMPARE(chip->property("icon").toString(), QString("circle-dashed"));
    QVERIFY(qobject_cast<QQuickItem *>(h.find("mergeButton"))->isEnabled());
    h.shot("pull-detail-no-checks");

    const QString look = "You merge what you've seen: look at the new commit first.";
    head = "9d2a4f0e88";
    load();
    QTRY_VERIFY(h.texts().contains(look));
    QVERIFY(!h.texts().contains("Waiting for checks"));
    h.shot("pull-detail-no-checks-moved");
    state = "pending";
    load();
    QTRY_VERIFY(h.texts().contains("Waiting for checks on 9d2a4f0. " + look));

    h.click(qobject_cast<QQuickItem *>(h.find("reviewNewCommit")));
    h.find("pd")->setProperty("tab", "overview"); // (it opened Changes)
    const struct { const char *state, *note, *bar, *section, *icon; } held[] = {
        {"pending", "", "Can't merge yet: checks still running.", "Checks still running", "loader"},
        {"pending", "the pipeline waits for a manual job", "Can't merge yet: the pipeline waits for a manual job.", "the pipeline waits for a manual job", "loader"},
        {"unknown", "the connection can't read check runs", "Can't merge yet: the connection can't read check runs.", "the connection can't read check runs", "circle-x"},
        {"unknown", "", "Can't merge yet: checks unknown.", "Checks unknown", "circle-x"},
        {"failing", "", "Can't merge yet: checks failing.", "Checks failing", "circle-x"},
        {"none", "", "Can't merge yet: no checks ran.", "No checks ran on this commit", "circle-x"},
    };
    for (const auto &c : held) {
        state = c.state;
        note = c.note;
        older = state == "none";
        load();
        QTRY_VERIFY2(h.texts().contains(c.bar), qPrintable(QString("%1: %2").arg(c.bar, h.texts())));
        QVERIFY2(h.texts().contains(c.section), qPrintable(QString("%1: %2").arg(c.section, h.texts())));
        QCOMPARE(h.texts().contains("No checks ran"), older);
        QCOMPARE(itemsNamed(qobject_cast<QQuickItem *>(h.find("pullGates")), "pullGate").value(0)->property("icon").toString(), QString(c.icon));
        h.shot(QString("pull-detail-checks-%1%2").arg(c.state, *c.note ? "-note" : ""));
    }

    // a job failed while its pipeline still runs: red already
    state = "pending";
    older = false;
    runs = {QJsonObject{{"name", "build"}, {"status", "failing"}}, QJsonObject{{"name", "ui-tests"}, {"status", "pending"}}};
    load();
    QTRY_VERIFY2(h.texts().contains("Can't merge yet: build failing."), qPrintable(h.texts()));
    QCOMPARE(itemsNamed(qobject_cast<QQuickItem *>(h.find("pullGates")), "pullGate").value(0)->property("icon").toString(), QString("circle-x"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The project's stage agents as gates: each state's chip, the merge bar's words, and the
// planner's with the agent.
void SwitchboardTests::pullDetailStageGates() {
    const auto gate = [](const char *key, bool ok, const char *label, const char *state = "", const char *detail = "") {
        return QJsonObject{{"key", key}, {"ok", ok}, {"label", label}, {"state", state}, {"detail", detail}};
    };
    QJsonArray stages;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path != "/projects/pj/pulls/portal/42/preview" || r.method != "GET")
            return false;
        QJsonArray gates{gate("open", true, "Open"), gate("checks", true, "Checks passing"), gate("conflict", true, "No conflicts"),
                         gate("draft", true, "Ready for review"), gate("advisor", true, "No advisor review needed")};
        for (const auto &s : std::as_const(stages))
            gates.append(s);
        gates.append(gate("changes", true, "No changes requested"));
        gates.append(gate("threads", true, "Threads resolved"));
        body = QJsonDocument(QJsonObject{{"repo", "portal"}, {"number", 42}, {"kind", "pull_request"}, {"title", "Fix the login redirect loop"}, {"state", "open"},
                                         {"draft", false}, {"branch", "sb/fix-login"}, {"base", "main"}, {"head_sha", "7be0d13f42"},
                                         {"description_html", "<p>Signing in from a deep link no longer loops back to the login page.</p>"},
                                         {"additions", 12}, {"deletions", 3}, {"changed_files", 1}, {"url", "https://example.invalid/portal/pull/42"},
                                         {"commits", QJsonArray{QJsonObject{{"sha", "7be0d13f42"}, {"title", "Stop the redirect loop"}, {"author", "sb-agent"}}}},
                                         {"files", QJsonArray{QJsonObject{{"path", "src/auth.ts"}, {"additions", 12}, {"deletions", 3}}}},
                                         {"checks", QJsonObject{{"state", "passing"}, {"runs", QJsonArray{QJsonObject{{"name", "build"}, {"status", "passing"}, {"seconds", 61}}}}}},
                                         {"reviews", QJsonArray{}}, {"threads", QJsonArray{}}, {"unresolved", 0}, {"related", QJsonArray{}},
                                         {"agent", QJsonObject{{"thread_id", "th_a"}, {"title", "Fix login"}, {"role", "frontend"}, {"status", "idle"}, {"advisor", "none"},
                                                               {"stages", QJsonArray{QJsonObject{{"stage", "planner"}, {"state", "skipped"}}}}}},
                                         {"gates", gates}, {"mergeable", false}, {"blocked", "Tester"}}).toJson();
        return true;
    };
    AppHarness h(host.url(), "dark", 900, 640);
    h.backend.m_projectId = "pj";
    QVERIFY2(h.load(R"(Rectangle { color: Ui.sidebar
            PullDetail { objectName: "pd"; anchors.fill: parent; repo: "portal"; number: 42 } })"), qPrintable(h.warnings.join("\n")));
    struct Case { const char *shot; QJsonArray stages; QStringList icons; const char *bar; };
    const Case cases[] = {
        {"blocked", {gate("tester", false, "Tester can't run", "blocked", "Tester: it failed to run 2 times: its model is rate-limited"), gate("reviewer", false, "Reviewer waits for the tester", "waiting", "Reviewer: the tester hasn't passed")},
         {"ban", "clock fading"}, "Can't merge yet: tester can't run, reviewer waits for the tester."},
        {"running", {gate("tester", true, "Tester passed", "passed"), gate("reviewer", false, "Reviewer running", "running", "Reviewer: still working")}, {"circle-check", "loader turning"}, "Can't merge yet: reviewer running."},
        {"failed", {gate("tester", false, "Tester failed", "failed", "Tester: it found something to fix")}, {"circle-x"}, "Can't merge yet: tester failed."},
        {"not-needed", {gate("tester", true, "Tester not needed", "not_needed", "Tester: no code changed"), gate("reviewer", false, "Reviewer hasn't passed", "missing", "Reviewer: it hasn't run")}, {"minus", "circle-x"}, "Can't merge yet: reviewer hasn't passed."},
        // (ones the coordinator started: one more each, without a state when there was no verdict)
        {"started", {gate("tester", true, "Tester reported", ""), gate("reviewer", true, "Reviewer passed", "passed"), gate("reviewer", false, "Reviewer failed", "failed", "Reviewer: “Review the API”, started by the coordinator")},
         {"circle-check", "circle-check", "circle-x"}, "Can't merge yet: reviewer failed."},
    };
    for (const Case &c : cases) {
        stages = c.stages;
        QMetaObject::invokeMethod(h.find("pd"), "load", Q_ARG(QVariant, true));
        QTRY_VERIFY2(h.texts().contains(c.bar), qPrintable(QString("%1: %2").arg(c.shot, h.texts())));
        QStringList icons;
        for (QQuickItem *g : itemsNamed(qobject_cast<QQuickItem *>(h.find("pullGates")), "pullGate"))
            if (g->property("text").toString().contains(QRegularExpression("^(Tester|Reviewer)")))
                icons << g->property("icon").toString() + (g->property("turning").toBool() ? " turning" : "") + (g->property("fading").toBool() ? " fading" : "");
        QCOMPARE(icons, c.icons);
        QVERIFY(h.texts().contains("planner skipped"));
        h.shot(QByteArray("pull-detail-stages-") + c.shot);
    }
}
