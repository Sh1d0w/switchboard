#include "switchboard_tests.h"

// The browser's way back from OpenRouter: loopback only, matched by its nonce path, one use.
void SwitchboardTests::loopbackAuth() {
    // what a browser sends, and the answer
    auto get = [](const QHostAddress &host, quint16 port, const QByteArray &target) {
        QTcpSocket s;
        s.connectToHost(host, port);
        if (!s.waitForConnected(2000))
            return QByteArray("NO CONNECTION");
        s.write("GET " + target + " HTTP/1.1\r\nHost: localhost\r\n\r\n");
        QByteArray out;
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 3000 && s.state() == QAbstractSocket::ConnectedState) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            s.waitForReadyRead(20);
            out += s.readAll();
        }
        return out + s.readAll();
    };
    const QHostAddress v4 = QHostAddress::LocalHost;
    QByteArray m, target;
    QVERIFY(LoopbackAuth::parseRequestLine("GET /callback/n?code=a HTTP/1.1\r\nHost: x\r\n\r\n", &m, &target));
    QCOMPARE(target, QByteArray("/callback/n?code=a"));
    QVERIFY(!LoopbackAuth::parseRequestLine("GET http://evil/ HTTP/1.1\r\n\r\n", &m, &target));
    QVERIFY(!LoopbackAuth::parseRequestLine("garbage\r\n\r\n", &m, &target));

    {
        LoopbackAuth a;
        QSignalSpy got(&a, &LoopbackAuth::received), failed(&a, &LoopbackAuth::failed);
        QVERIFY(a.listen(10000));
        QVERIFY(a.port() > 0);
        QCOMPARE(a.callbackBase(), QStringLiteral("http://localhost:%1/callback").arg(a.port()));
        // only on the loopback interface: the machine's other addresses don't answer
        for (const QHostAddress &addr : QNetworkInterface::allAddresses()) {
            if (addr.isLoopback() || addr.protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            QTcpSocket s;
            s.connectToHost(addr, a.port());
            QVERIFY2(!s.waitForConnected(500), qPrintable(addr.toString()));
        }
        // before the nonce is known, and on any other path or nonce: a 404, still listening
        QVERIFY(get(v4, a.port(), "/callback/early?code=x").startsWith("HTTP/1.1 404"));
        a.expectPath("/callback/n0nce-123");
        QVERIFY(get(v4, a.port(), "/favicon.ico").startsWith("HTTP/1.1 404"));
        QVERIFY(get(v4, a.port(), "/callback/guess?code=x").startsWith("HTTP/1.1 404"));
        QVERIFY(get(v4, a.port(), "/callback?code=x&state=n0nce-123").startsWith("HTTP/1.1 404"));
        QVERIFY(a.listening());
        QCOMPARE(got.count(), 0);
        QCOMPARE(failed.count(), 0);
        // its own path: the code, a page that loads nothing, and it closes
        const QHostAddress host = a.dualStack() ? QHostAddress(QHostAddress::LocalHostIPv6) : v4; // "localhost" may be ::1
        const QByteArray page = get(host, a.port(), "/callback/n0nce-123?code=the%2Bcode");
        QVERIFY(page.startsWith("HTTP/1.1 200"));
        QVERIFY(page.contains("Content-Security-Policy: default-src 'none'"));
        QVERIFY(!page.contains("the+code"));
        QCOMPARE(got.count(), 1);
        QCOMPARE(got.first().first().toString(), QString("the+code"));
        QCOMPARE(failed.count(), 0);
        QVERIFY(!a.listening());
        QCOMPARE(get(v4, a.port(), "/callback/n0nce-123?code=again"), QByteArray("NO CONNECTION")); // one use
    }
    {
        LoopbackAuth a; // declined: its path, but no code
        QSignalSpy failed(&a, &LoopbackAuth::failed);
        QVERIFY(a.listen(10000));
        a.expectPath("/callback/abc");
        QVERIFY(get(v4, a.port(), "/callback/abc?error=access_denied").startsWith("HTTP/1.1 400"));
        QCOMPARE(failed.count(), 1);
        QVERIFY(!a.listening());
    }
    {
        LoopbackAuth a; // nobody comes back: heard, because it's connected before listening
        QSignalSpy failed(&a, &LoopbackAuth::failed);
        QVERIFY(a.listen(150));
        QVERIFY(failed.wait(2000));
        QVERIFY(!a.listening());
    }
    {
        LoopbackAuth a;
        QSignalSpy failed(&a, &LoopbackAuth::failed);
        QVERIFY(a.listen(10000));
        a.cancel();
        a.cancel(); // once
        QCOMPARE(failed.count(), 1);
        QCOMPARE(failed.first().first().toString(), QString("cancelled"));
    }
}

// Connected tools' way back: port 33418 first (another when it's taken), the fixed
// /callback path, matched by the sign-in's state, and the whole query handed over.
void SwitchboardTests::loopbackAuthMcp() {
    auto get = [](quint16 port, const QByteArray &target) {
        QTcpSocket s;
        s.connectToHost(QHostAddress::LocalHost, port);
        if (!s.waitForConnected(2000))
            return QByteArray("NO CONNECTION");
        s.write("GET " + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
        QByteArray out;
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 3000 && s.state() == QAbstractSocket::ConnectedState) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            s.waitForReadyRead(20);
            out += s.readAll();
        }
        return out + s.readAll();
    };
    // a free port to prefer (not 33418 itself: the app may be using it)
    quint16 free = 0;
    {
        QTcpServer probe;
        QVERIFY(probe.listen(QHostAddress::LocalHost, 0));
        free = probe.serverPort();
    }
    {
        LoopbackAuth a;
        QVERIFY(a.listen(10000, free));
        QCOMPARE(a.port(), free);
        QCOMPARE(a.callbackUrl(), QStringLiteral("http://127.0.0.1:%1/callback").arg(free));
    }
    QTcpServer busy; // taken: another port
    QVERIFY(busy.listen(QHostAddress::LocalHost, 0));
    {
        LoopbackAuth a;
        QVERIFY(a.listen(10000, busy.serverPort()));
        QVERIFY(a.port() != busy.serverPort() && a.port() > 0);
    }
    {
        LoopbackAuth a; // strict: no other port
        QVERIFY(!a.listen(10000, busy.serverPort(), true));
    }
    LoopbackAuth a;
    QSignalSpy got(&a, &LoopbackAuth::receivedQuery), code(&a, &LoopbackAuth::received);
    QVERIFY(a.listen(10000, free));
    QVERIFY(get(a.port(), "/callback?code=x&state=st-1").startsWith("HTTP/1.1 404")); // before the state is known
    a.expectState("st-1");
    QVERIFY(get(a.port(), "/callback?code=x&state=other").startsWith("HTTP/1.1 404"));
    QVERIFY(get(a.port(), "/callback/st-1?code=x&state=st-1").startsWith("HTTP/1.1 404"));
    QVERIFY(get(a.port(), "/callback?code=x").startsWith("HTTP/1.1 404"));
    QVERIFY(a.listening());
    const QByteArray page = get(a.port(), "/callback?code=a%2Bb&state=st-1&iss=https%3A%2F%2Fauth.example.com");
    QVERIFY(page.startsWith("HTTP/1.1 200"));
    QVERIFY(!page.contains("a+b"));
    QCOMPARE(got.count(), 1);
    QCOMPARE(code.count(), 0);
    const QVariantMap q = got.first().first().toMap();
    QCOMPARE(q.value("code").toString(), QString("a+b"));
    QCOMPARE(q.value("state").toString(), QString("st-1"));
    QCOMPARE(q.value("iss").toString(), QString("https://auth.example.com"));
    QVERIFY(q.value("has_iss").toBool());
    QVERIFY(!a.listening());
    QCOMPARE(get(a.port(), "/callback?code=again&state=st-1"), QByteArray("NO CONNECTION")); // one use
    LoopbackAuth b; // an error comes back whole too (the server checks the issuer first)
    QSignalSpy got2(&b, &LoopbackAuth::receivedQuery);
    QVERIFY(b.listen(10000));
    b.expectState("s2");
    QVERIFY(get(b.port(), "/callback?error=access_denied&state=s2").startsWith("HTTP/1.1 200"));
    QCOMPARE(got2.count(), 1);
    QCOMPARE(got2.first().first().toMap().value("error").toString(), QString("access_denied"));
    QVERIFY(!got2.first().first().toMap().value("has_iss").toBool());
}

// The browser held until the server has answered (signing in with ChatGPT): nothing else is
// taken meanwhile, it is sent on to a second page and comes back to the same address.
void SwitchboardTests::loopbackAuthHeld() {
    QNetworkAccessManager net;
    net.setProxy(QNetworkProxy::NoProxy);
    LoopbackAuth a;
    QSignalSpy got(&a, &LoopbackAuth::receivedQuery), failed(&a, &LoopbackAuth::failed);
    a.holdReply();
    QVERIFY(a.listen(10000));
    auto get = [&](const QString &query) {
        QNetworkRequest r(QUrl(a.callbackUrl() + query));
        r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        return std::unique_ptr<QNetworkReply>(net.get(r));
    };
    auto status = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
    QVERIFY(!a.sendOn(QUrl("https://auth.openai.com/1"))); // no browser yet
    a.expectState("one");
    auto first = get("?code=c1&state=one");
    QTRY_COMPARE(got.count(), 1);
    QCOMPARE(got[0][0].toMap().value("code").toString(), QString("c1"));
    QVERIFY(!first->isFinished());
    auto replay = get("?code=c1&state=one");
    QTRY_VERIFY(replay->isFinished());
    QCOMPARE(status(replay.get()), 404);
    a.expectState("two");
    QVERIFY(a.sendOn(QUrl("https://auth.openai.com/authorize?state=two")));
    QTRY_VERIFY(first->isFinished());
    QCOMPARE(status(first.get()), 302);
    QCOMPARE(first->header(QNetworkRequest::LocationHeader).toUrl(), QUrl("https://auth.openai.com/authorize?state=two"));
    auto second = get("?code=c2&state=two");
    QTRY_COMPARE(got.count(), 2);
    a.answer(false, "Not connected", "Plus or Pro is needed <b>");
    QTRY_VERIFY(second->isFinished());
    QCOMPARE(status(second.get()), 400);
    QVERIFY(second->readAll().contains("Plus or Pro is needed &lt;b&gt;"));
    QCOMPARE(failed.count(), 0);
}

// The transcript's words for connected tools: "Using Jira" and the tool's name; the
// call line in the debug view, and in the tidy view when an automation ran it unasked.
void SwitchboardTests::mcpInTheTranscript() {
    ChatModel::setMcpNames({QVariantMap{{"slug", "jira"}, {"name", "Jira"}}});
    const QString full = QStringLiteral("{\"server\":\"jira\",\"tool\":\"getJiraIssue\",\"arguments\":{}}");
    const QString unknown = QStringLiteral("{\"server\":\"nope\",\"tool\":\"x\"}");
    const QString clipped = QStringLiteral("{\"server\":\"jira\",\"tool\":\"getJiraIs");
    QCOMPARE(ChatModel::stage("other", "switchboard_mcp_call", full), QString("Using Jira"));
    QCOMPARE(ChatModel::stage("other", "switchboard_mcp_call", unknown), QString("Using a connected tool"));
    QCOMPARE(ChatModel::stage("other", "switchboard_mcp_tools"), QString("Checking connected tools"));
    QCOMPARE(ChatModel::subject("other", "switchboard_mcp_call", full), QString("getJiraIssue"));
    QCOMPARE(ChatModel::subject("other", "switchboard_mcp_call", clipped), QString());
    ChatModel tidy;
    tidy.apply(ev(1, "mcp_call", {{"server", "jira"}, {"server_name", "Jira"}, {"tool", "getJiraIssue"}, {"policy", "allow"}, {"outcome", "ok"}, {"ms", 412}}));
    QCOMPARE(tidy.rowCount(), 0);
    tidy.apply(ev(2, "mcp_call", {{"server", "jira"}, {"server_name", "Jira"}, {"tool", "addComment"}, {"policy", "automation"}, {"outcome", "ok"}, {"ms", 655}}));
    QCOMPARE(tidy.rowCount(), 1);
    QVERIFY(tidy.items()[0].title.contains("ran without asking: this automation may"));
    ChatModel debug;
    debug.setTidy(false);
    debug.apply(ev(1, "mcp_call", {{"server", "jira"}, {"server_name", "Jira"}, {"tool", "getJiraIssue"}, {"policy", "allow"}, {"outcome", "ok"}, {"ms", 412}}));
    QCOMPARE(debug.items()[0].title, QString("Jira · getJiraIssue · 412 ms"));
    QCOMPARE(debug.items()[0].meta.value("icon").toString(), QString("plug"));
    // an approval and how it ended
    debug.apply(ev(2, "approval", {{"id", "ib_1"}, {"action", "mcp_call"}, {"server_name", "Jira"}, {"tool", "createJiraIssue"}}));
    debug.apply(ev(3, "approval_resolved", {{"id", "ib_1"}, {"approved", true}, {"action", "mcp_call"}, {"outcome", "stale"}}));
    QCOMPARE(debug.items()[1].status, QString("approved"));
    QCOMPARE(debug.items()[1].meta.value("outcome").toString(), QString("stale"));
    ChatModel::setMcpNames({});
}

// Settings → Connections → Connected tools: one row per global server with its state in
// words, the actions that fit it and its switch for every project; what the servers on
// everywhere cost every agent's instructions; each project's own servers, read only and
// grouped by project, with the way to that project's settings.
void SwitchboardTests::mcpConnectionsRows() {
    QmlHarness h(860, 720);
    h.backend.m_projects = {QVariantMap{{"id", "pj_1"}, {"name", "Checkout"}}, QVariantMap{{"id", "pj_2"}, {"name", "Mobile app"}},
                            QVariantMap{{"id", "pj_3"}, {"name", "Docs site"}}, QVariantMap{{"id", "pj_4"}, {"name", "Infra"}}};
    h.backend.m_mcpServers = {
        QVariantMap{{"id", "ms_g"}, {"name", "Google"}, {"slug", "google"}, {"host", "mcp.google.example"}, {"auth", "oauth"}, {"status", "connected"}, {"tool_count", 12}, {"listed", 12},
                    {"global_on", true}, {"project_id", ""}, {"projects", QVariantList{"pj_1", "pj_3"}}, {"off_in", QVariantList{"pj_2", "pj_4"}}, {"status_detail", ""}},
        QVariantMap{{"id", "ms_1"}, {"name", "Jira"}, {"slug", "jira"}, {"host", "mcp.atlassian.com"}, {"auth", "oauth"}, {"status", "connected"}, {"tool_count", 23}, {"listed", 23},
                    {"global_on", false}, {"project_id", ""}, {"projects", QVariantList{"pj_1", "pj_2"}}, {"off_in", QVariantList{}}, {"status_detail", ""}},
        QVariantMap{{"id", "ms_2"}, {"name", "Linear"}, {"slug", "linear"}, {"host", "mcp.linear.app"}, {"auth", "oauth"}, {"status", "needs_auth"}, {"tool_count", 18}, {"projects", QVariantList{}}, {"status_detail", "The sign-in expired or was revoked"}},
        QVariantMap{{"id", "ms_3"}, {"name", "Internal wiki"}, {"slug", "internal-wiki"}, {"host", "wiki-mcp.example.com"}, {"auth", "header"}, {"status", "error"}, {"tool_count", 0}, {"projects", QVariantList{}}, {"status_detail", "Timed out after 60 s"}},
        QVariantMap{{"id", "ms_4"}, {"name", "Sentry"}, {"slug", "sentry"}, {"host", "mcp.sentry.dev"}, {"auth", "oauth"}, {"status", "connected"}, {"tool_count", 9}, {"project_id", "pj_1"}, {"projects", QVariantList{"pj_1"}}},
        QVariantMap{{"id", "ms_6"}, {"name", "Checkout Jira"}, {"slug", "jira-2"}, {"host", "checkout.atlassian.example"}, {"auth", "oauth"}, {"status", "needs_auth"}, {"tool_count", 27}, {"project_id", "pj_1"}, {"projects", QVariantList{"pj_1"}}},
        QVariantMap{{"id", "ms_5"}, {"name", "Acme Jira"}, {"slug", "acme-jira"}, {"host", "acme.atlassian.example"}, {"auth", "header"}, {"status", "connected"}, {"tool_count", 31}, {"project_id", "pj_2"}, {"projects", QVariantList{"pj_2"}}},
        QVariantMap{{"id", "ms_7"}, {"name", "Acme Sentry"}, {"slug", "sentry-2"}, {"host", "acme.sentry.example"}, {"auth", "oauth"}, {"status", "connected"}, {"tool_count", 14}, {"project_id", "pj_2"}, {"projects", QVariantList{"pj_2"}}},
    };
    QVERIFY(h.load("import QtQuick\nimport QtQuick.Controls\nRectangle { color: Ui.raised; McpConnections { x: 20; y: 4; width: parent.width - 40 } }"));
    QTest::qWait(50);
    const QString t = h.texts();
    for (const char *want : {"Connected tools", "Connected", "Signed in · 23 tools · used by 2 projects", "Signed in · 12 tools · used by 2 projects, switched off in 2 projects",
                             "Sign in again", "The sign-in expired or was revoked", "Can't be reached", "Timed out after 60 s", "Disconnect", "Remove", "Replace key",
                             "Add a tool server", "mcp.linear.app", "Everywhere", "On everywhere: Google. Every project's agents carry up to 12 tool names",
                             "Projects' own tools", "Checkout", "Mobile app", "Sentry", "Acme Jira", "2 servers of its own", "Open its settings", "mcp.sentry.dev · 9 tools"})
        QVERIFY2(t.contains(want), qPrintable(QString(want) + " in:\n" + t));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    h.shot("connected-tools-settings");
    // a project's own isn't a global row: no switch, no Disconnect of its own here
    QCOMPARE(t.count("Everywhere"), 4);
    // the link goes to that project's settings, on Network & tools
    QSignalSpy open(&h.backend, &Backend::projectSettingsRequested);
    QMetaObject::invokeMethod(&h.backend, "openProjectSettings", Q_ARG(QString, "pj_2"), Q_ARG(QString, "network"));
    QCOMPARE(open.count(), 1);
    QCOMPARE(open.first().at(0).toString(), QString("pj_2"));
    // only projects' own: the global list's empty state says where they are
    h.backend.m_mcpServers = {h.backend.m_mcpServers[4]};
    emit h.backend.mcpServersChanged();
    QTest::qWait(20);
    QVERIFY(h.texts().contains("No tools for every project yet"));
    h.backend.m_mcpServers = {};
    emit h.backend.mcpServersChanged();
    QTest::qWait(20);
    QVERIFY(h.texts().contains("No tools connected yet"));
    QVERIFY(!h.texts().contains("Projects' own tools"));
}

// Choose tools: reading and changing things apart, each tool's policy, and the badges.
void SwitchboardTests::mcpToolsSheet() {
    QmlHarness h(760, 700);
    QVERIFY(h.load("import QtQuick\nimport QtQuick.Controls\nRectangle { color: Ui.bg; McpTools { objectName: \"tools\" } }"));
    QObject *sheet = h.find("tools");
    QVERIFY(sheet);
    const QVariantList tools{
        QVariantMap{{"name", "getJiraIssue"}, {"title", "Get one issue"}, {"description", ""}, {"read_only", true}, {"policy", "allow"}},
        QVariantMap{{"name", "searchJiraIssuesUsingJql"}, {"title", "Search with JQL"}, {"description", ""}, {"read_only", true}, {"policy", "allow"}},
        QVariantMap{{"name", "createJiraIssue"}, {"title", "Create an issue"}, {"description", ""}, {"read_only", false}, {"policy", "ask"}},
        QVariantMap{{"name", "transitionJiraIssue"}, {"title", "Move an issue"}, {"description", ""}, {"read_only", false}, {"destructive", true}, {"policy", "ask"}},
        QVariantMap{{"name", "addComment"}, {"title", "Comment on an issue"}, {"description", ""}, {"read_only", false}, {"new", true}, {"policy", "ask"}},
        QVariantMap{{"name", "editJiraIssue"}, {"title", "Edit an issue"}, {"description", ""}, {"read_only", false}, {"changed", true}, {"policy", "ask"}},
    };
    sheet->setProperty("server", QVariantMap{{"id", "ms_1"}, {"name", "Jira"}, {"tools", tools}});
    QMetaObject::invokeMethod(sheet, "open");
    QTest::qWait(400);
    const QString t = h.texts();
    for (const char *want : {"Choose tools", "Jira", "Reading", "Changing things", "getJiraIssue", "Search with JQL", "destructive", "new", "changed", "Allow all", "Ask all"})
        QVERIFY2(t.contains(want), want);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    h.shot("connected-tools-choose");
    // a choice reads the tools again: every row stays the item it was (one remade under
    // the pointer would lose its light and fade back in), and shows the new choice
    {
        auto toolRows = [&] {
            QList<QQuickItem *> out;
            std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
                for (QQuickItem *c : i->childItems()) {
                    if (c->objectName() == "mcpToolRow") out << c;
                    walk(c);
                }
            };
            walk(h.view.contentItem());
            return out;
        };
        QCOMPARE(toolRows().size(), 6);
        QList<QPointer<QQuickItem>> kept;
        for (QQuickItem *r : toolRows()) kept << r;
        QVariantList again = tools;
        QVariantMap first = again[2].toMap();
        first["policy"] = "allow";
        again[2] = first;
        sheet->setProperty("server", QVariantMap{{"id", "ms_1"}, {"name", "Jira"}, {"tools", again}});
        QTest::qWait(60);
        QCOMPARE(toolRows().size(), 6);
        for (const auto &r : std::as_const(kept)) QVERIFY2(r, "a tool's row was remade when the tools were read again");
        bool said = false;
        for (QQuickItem *r : toolRows()) {
            const QVariantMap m = asVariant(r->property("modelData")).toMap();
            said = said || (m.value("name") == "createJiraIssue" && m.value("policy") == "allow");
        }
        QVERIFY(said);
    }
}

// Add a tool server: the catalog's choices, the callback to register, and the scopes
// shown before the browser opens.
void SwitchboardTests::mcpConnectDialog() {
    QmlHarness h(760, 760);
    QVERIFY(h.load("import QtQuick\nimport QtQuick.Controls\nRectangle { color: Ui.bg; McpConnect { objectName: \"add\" } }"));
    QObject *dlg = h.find("add");
    QVERIFY(dlg);
    const QVariantList catalog{
        QVariantMap{{"id", "atlassian"}, {"name", "Jira and Confluence"}, {"url", "https://mcp.atlassian.com/v1/mcp/authv2"}, {"auth", QVariantList{"oauth"}},
                    {"notes", "Atlassian's own documents disagree on the endpoint: check the scopes shown before you sign in."},
                    {"alternatives", QVariantList{QVariantMap{{"url", "https://mcp.atlassian.com/v1/mcp/authv2"}, {"note", "Jira, Confluence and Compass, read and write"}},
                                                  QVariantMap{{"url", "https://mcp.atlassian.com/v2/mcp"}, {"note", "About 40 scopes, including delete and manage"}}}}},
        QVariantMap{{"id", "linear"}, {"name", "Linear"}, {"url", "https://mcp.linear.app/mcp"}, {"auth", QVariantList{"oauth", "header"}}},
        QVariantMap{{"id", "github"}, {"name", "GitHub"}, {"url", "https://api.githubcopilot.com/mcp/"}, {"auth", QVariantList{"header", "oauth"}}, {"scheme", "bearer"},
                    {"key_help", "GitHub → Settings → Developer settings → Personal access tokens"}},
    };
    QMetaObject::invokeMethod(dlg, "open");
    dlg->setProperty("catalog", catalog);
    QMetaObject::invokeMethod(dlg, "pick", Q_ARG(QVariant, "atlassian"));
    QTest::qWait(400);
    QString t = h.texts();
    for (const char *want : {"Add a tool server", "Jira and Confluence", "Linear", "GitHub", "Other", "In the browser", "Callback",
                             "http://127.0.0.1:33418/callback", "About 40 scopes, including delete and manage"})
        QVERIFY2(t.contains(want), qPrintable(QString(want) + " in:\n" + t));
    QVERIFY(!t.contains("With a key or token")); // Atlassian: the browser only
    h.shot("connected-tools-add");
    QMetaObject::invokeMethod(dlg, "pick", Q_ARG(QVariant, "github"));
    QTest::qWait(50);
    t = h.texts();
    QVERIFY(t.contains("With a key or token") && t.contains("Sent as") && t.contains("Personal access tokens"));
    QCOMPARE(dlg->property("auth").toString(), QString("header"));
    // the scopes, shown before the browser opens
    QMetaObject::invokeMethod(dlg, "pick", Q_ARG(QVariant, "linear"));
    dlg->setProperty("scopes", QStringList{"read", "write", "offline_access"});
    h.backend.setMcpStep("scopes");
    QTest::qWait(400);
    t = h.texts();
    QVERIFY(t.contains("It will ask for:") && t.contains("offline_access") && t.contains("Continue in browser"));
    h.shot("connected-tools-scopes");
    h.backend.setMcpStep("browser");
    dlg->setProperty("pasting", true);
    QTest::qWait(50);
    t = h.texts();
    QVERIFY(t.contains("Waiting for the browser…") && t.contains("Hide") && t.contains("Finish"));
    h.backend.setMcpStep("");
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The approval card: the exact arguments, three buttons while it waits, and how it ended.
void SwitchboardTests::mcpApprovalCardStates() {
    QmlHarness h(700, 330);
    QVERIFY(h.load("import QtQuick\nRectangle { color: Ui.bg; McpApprovalCard { objectName: \"card\"; x: 20; y: 20; width: parent.width - 40 } }"));
    QObject *card = h.find("card");
    QVERIFY(card);
    card->setProperty("meta", QVariantMap{{"id", "ib_1"}, {"action", "mcp_call"}, {"server_name", "Jira"}, {"tool", "createJiraIssue"}, {"title", "Create an issue"},
                                          {"args", QVariantMap{{"projectKey", "SWB"}, {"summary", "Rate limiter drops bursts over 50 rps"},
                                                               {"description", "Seen in prod.\nline 2\nline 3\nline 4\nline 5\nline 6\nline 7\nline 8"}}}});
    card->setProperty("pending", true);
    QTest::qWait(50);
    QString t = h.texts();
    for (const char *want : {"Jira wants to: Create an issue", "createJiraIssue", "projectKey", "SWB", "8 lines, Show all", "This runs with your Jira sign-in", "Decline", "Approve",
                             "Approve and always allow this tool"})
        QVERIFY2(t.contains(want), want);
    h.shot("connected-tools-approval");
    card->setProperty("pending", false);
    for (const auto &[status, outcome, words] : std::initializer_list<std::tuple<const char *, const char *, const char *>>{
             {"approved", "done", "Approved · done"}, {"approved", "failed", "Approved, but it failed"}, {"declined", "declined", "Declined"},
             {"approved", "stale", "Not run: the tool or its server changed since"}}) {
        QVariantMap m = card->property("meta").toMap();
        m.insert("outcome", outcome);
        card->setProperty("meta", m);
        card->setProperty("status", status);
        QTest::qWait(20);
        t = h.texts();
        QVERIFY2(t.contains(words), words);
        QVERIFY(!t.contains("Approve and always allow this tool"));
    }
    // in the inbox the stored item's args are a JSON string
    card->setProperty("meta", QVariantMap{{"id", "ib_2"}, {"server_name", "Linear"}, {"tool", "save_issue"}, {"args", QStringLiteral("{\"title\":\"x\"}")}, {"destructive", "1"}});
    QTest::qWait(20);
    QVERIFY(h.texts().contains("title"));
    QVERIFY(card->property("destructive").toBool());
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A project's Connected tools: the servers on everywhere with a switch each, its own with
// Add, Sign in and Remove, the ones off everywhere it may switch on; the counts, what they
// cost its agents' instructions, the line for its Network section, and what no network
// means.
void SwitchboardTests::mcpProjectSection() {
    QmlHarness h(760, 860);
    QVERIFY(h.load("import QtQuick\nRectangle { color: Ui.raised; McpProjectSection { objectName: \"sec\"; x: 20; y: 16; width: parent.width - 40 } }"));
    QObject *sec = h.find("sec");
    sec->setProperty("projectId", "pj_1");
    const QVariantList servers{
        QVariantMap{{"id", "ms_g"}, {"name", "Google"}, {"host", "mcp.google.example"}, {"auth", "oauth"}, {"status", "connected"}, {"global_on", true}, {"project_id", ""},
                    {"enabled", true}, {"choice", ""}, {"allowed", 6}, {"asked", 6}, {"off", 0}},
        QVariantMap{{"id", "ms_d"}, {"name", "Docs"}, {"host", "mcp.docs.example"}, {"auth", "none"}, {"status", "connected"}, {"global_on", true}, {"project_id", ""},
                    {"enabled", false}, {"choice", "off"}, {"allowed", 0}, {"asked", 4}, {"off", 0}},
        QVariantMap{{"id", "ms_s"}, {"name", "Sentry"}, {"host", "mcp.sentry.dev"}, {"auth", "oauth"}, {"status", "connected"}, {"project_id", "pj_1"},
                    {"enabled", true}, {"choice", ""}, {"allowed", 5}, {"asked", 2}, {"off", 1}},
        QVariantMap{{"id", "ms_j"}, {"name", "Client Jira"}, {"host", "client.atlassian.example"}, {"auth", "oauth"}, {"status", "needs_auth"}, {"project_id", "pj_1"},
                    {"enabled", true}, {"choice", ""}, {"allowed", 14}, {"asked", 7}, {"off", 2}},
        QVariantMap{{"id", "ms_1"}, {"name", "Jira"}, {"host", "mcp.atlassian.com"}, {"auth", "oauth"}, {"status", "connected"}, {"global_on", false}, {"project_id", ""},
                    {"enabled", true}, {"choice", "on"}, {"allowed", 14}, {"asked", 7}, {"off", 2}},
        QVariantMap{{"id", "ms_2"}, {"name", "Linear"}, {"host", "mcp.linear.app"}, {"auth", "oauth"}, {"status", "needs_auth"}, {"global_on", false}, {"project_id", ""},
                    {"enabled", false}, {"choice", ""}},
        QVariantMap{{"id", "ms_n"}, {"name", "Notion"}, {"host", "mcp.notion.example"}, {"auth", "oauth"}, {"status", "connected"}, {"global_on", false}, {"project_id", ""},
                    {"enabled", false}, {"choice", "off"}},
        QVariantMap{{"id", "ms_w"}, {"name", "Wiki"}, {"host", "wiki.example"}, {"auth", "header"}, {"status", "needs_auth"}, {"project_id", "pj_1"},
                    {"enabled", true}, {"choice", ""}, {"allowed", 0}, {"asked", 3}, {"off", 0}},
    };
    sec->setProperty("servers", servers);
    sec->setProperty("context", QVariantMap{{"servers", 4}, {"tools", 41}, {"chars", 1480}});
    QTest::qWait(50);
    QString t = h.texts();
    for (const char *want : {"Connected tools", "Scope", "Everywhere", "Google", "6 allowed · 6 ask · 0 off", "Docs", "Switched off for this project",
                             "This project", "Sentry", "Client Jira", "Sign in again", "Remove", "Add a tool server",
                             "Off everywhere", "Jira", "14 allowed · 7 ask · 2 off", "Linear", "mcp.linear.app",
                             "Choose tools", "41 tools in agents' instructions from 4 servers · about 370 tokens",
                             "Switched off here, even if on everywhere", "Wiki", "Key refused", "Replace key"})
        QVERIFY2(t.contains(want), qPrintable(QString(want) + " in:\n" + t));
    { // one list, scope as a column: everywhere, then its own, then off everywhere
        QStringList scopes;
        for (QQuickItem *i : itemsNamed(h.view.contentItem(), "mcpScope"))
            scopes << i->property("text").toString();
        QCOMPARE(scopes, QStringList({"Everywhere", "Everywhere", "This project", "This project", "This project", "Off everywhere", "Off everywhere", "Off everywhere"}));
    }
    const QVariantList reach = sec->property("reach").toList();
    QCOMPARE(reach.size(), 5);
    QCOMPARE(reach.first().toMap().value("host").toString(), QString("mcp.google.example"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    h.shot("connected-tools-project");
    sec->setProperty("network", "none");
    QTest::qWait(20);
    QVERIFY(h.texts().contains("Turned off: this project has no network access."));
    QVERIFY(!h.texts().contains("tools in agents' instructions"));
    // nothing yet: its own group says how to add one, and where the global ones are
    sec->setProperty("network", "open");
    sec->setProperty("servers", QVariantList{});
    sec->setProperty("context", QVariantMap{{"servers", 0}, {"tools", 0}, {"chars", 0}});
    QTest::qWait(20);
    t = h.texts();
    for (const char *want : {"No connected tools yet", "Add a tool server for this project", "Tools for every project are added in Settings → Connections.",
                             "No connected tools are on for this project: nothing is added to its agents' instructions."})
        QVERIFY2(t.contains(want), qPrintable(QString(want) + " in:\n" + t));
    QVERIFY(!t.contains("Off everywhere") && !t.contains("Every chat, agent"));
    h.shot("connected-tools-project-empty");
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Add a tool server, from a project or from Settings: what it sends for where it's used.
void SwitchboardTests::mcpConnectScope() {
    QmlHarness h(760, 760);
    QVERIFY(h.load("import QtQuick\nimport QtQuick.Controls\nRectangle { color: Ui.bg; McpConnect { objectName: \"add\" } }"));
    QObject *dlg = h.find("add");
    QMetaObject::invokeMethod(dlg, "openNew", Q_ARG(QVariant, "pj_1"));
    QTest::qWait(400);
    QString t = h.texts();
    QVERIFY2(t.contains("Add a tool server for this project") && t.contains("This project's own") && t.contains("removed with the project"), qPrintable(t));
    h.shot("connected-tools-add-project");
    QCOMPARE(dlg->property("projectId").toString(), QString("pj_1"));
    dlg->setProperty("visible", false);
    QMetaObject::invokeMethod(dlg, "openNew", Q_ARG(QVariant, QVariant()));
    QTest::qWait(50);
    t = h.texts();
    QVERIFY2(t.contains("On for every project") && t.contains("a project can switch it off for itself"), qPrintable(t));
    QCOMPARE(dlg->property("projectId").toString(), QString());
    QVERIFY(dlg->property("everywhere").toBool());
    dlg->setProperty("everywhere", false);
    QTest::qWait(20);
    QVERIFY(h.texts().contains("Only the projects that switch it on in their settings get it."));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The automation's "May use 'Ask' tools without asking": shown when its project has
// connected tools, and it sets the draft's allow_mcp_ask.
void SwitchboardTests::automationMcpAskSwitch() {
    QmlHarness h(760, 1400);
    QVERIFY(h.load(R"(import QtQuick
Rectangle {
    color: Ui.bg
    QtObject {
        id: fake
        objectName: "br"
        property var draft: ({ project_id: "", name: "Nightly triage", task: "Triage new issues", cron: "0 3 * * *", once_at: 0, tz: "UTC", repos: [], model: "",
                               mode: "helper", notify: "attention", after: "archive", allow_push: false, allow_pr: false, allow_mcp_ask: false, enabled: true })
        property bool isNew: true
        property bool dirty: false
        property string selectedId: ""
        property string resolves: ""
        function setField(k, v) { const d = Object.assign({}, draft); d[k] = v; draft = d }
        function setPermission(k, v) { setField(k, v) }
        function setProject(p) {}
        function setSchedule(c, o, z) {}
        function toggleRepo(n, a) { return true }
        function duplicate() {}
        function remove() {}
        function runNow() {}
        function openChat(id) {}
        function setEnabled(on) {}
    }
    AutomationEditor { objectName: "ed"; anchors.fill: parent; br: fake }
})"));
    QObject *ed = h.find("ed"), *br = h.find("br");
    QVERIFY(ed && br);
    QTest::qWait(50);
    QVERIFY(!h.texts().contains("May use 'Ask' tools without asking"));
    ed->setProperty("hasTools", true);
    QTest::qWait(50);
    QVERIFY(h.texts().contains("May use 'Ask' tools without asking"));
    QVERIFY(h.texts().contains("only while this automation is running"));
    QMetaObject::invokeMethod(br, "setField", Q_ARG(QVariant, "allow_mcp_ask"), Q_ARG(QVariant, true));
    QVERIFY(br->property("draft").toMap().value("allow_mcp_ask").toBool());
}

// Settings → Git, a GitHub App account's "Set its icon on GitHub": only on app rows (not on
// token rows, not on GitLab's); it opens the server's icon step for that one connection
// (switchboard-core: internal/api/api.go, /connect/github/icon), its id encoded, and the row's
// actions fit beside its title in a narrow Settings and a wide one.
void SwitchboardTests::gitAppIconLink() {
    MockGitHost host;
    QJsonObject gl{{"id", "g1"}, {"kind", "gitlab"}, {"name", "GitLab"}, {"account", "me"}, {"ready", true}};
    host.conns = {MockGitHost::github("c1", "Personal", "me", "app"), MockGitHost::github("c2", "Work", "acme-dev", "pat"),
                  MockGitHost::github("c 3/x", "Acme org", "acme", "app"), gl};
    GitSettingsHarness h(host.url());
    h.backend.loadConnections();
    QTRY_COMPARE_WITH_TIMEOUT(h.backend.connections().size(), 4, 5000);
    QVERIFY2(h.load(), qPrintable(h.warnings.join("\n")));
    QVERIFY(QTest::qWaitForWindowActive(&h.view));

    // on the two app rows only (the GitLab card isn't showing: the GitHub one is)
    const QList<QQuickItem *> buttons = itemsNamed(h.view.contentItem(), "setAppIcon");
    QCOMPARE(buttons.size(), 3);
    QVERIFY(buttons[0]->isVisible() && !buttons[1]->isVisible() && buttons[2]->isVisible());
    QCOMPARE(buttons[0]->property("tip").toString(), QString("Set its icon on GitHub"));
    QCOMPARE(buttons[0]->property("icon").toString(), QString("image"));

    m_opened.clear();
    h.click(buttons[0]);
    QTRY_COMPARE_WITH_TIMEOUT(m_opened.size(), 1, 3000);
    QCOMPARE(m_opened[0], QUrl(host.url() + "/connect/github/icon?connection=c1"));
    h.click(buttons[2]);
    QTRY_COMPARE_WITH_TIMEOUT(m_opened.size(), 2, 3000);
    QCOMPARE(m_opened[1].toString(QUrl::FullyEncoded), host.url() + "/connect/github/icon?connection=c%203%2Fx");
    QCOMPARE(host.changes().size(), 0); // (nothing sent to the server: the browser asks it)

    // the actions fit in their slot, beside a title that keeps room, narrow and wide; the
    // Disconnect confirmation too
    QQuickItem *root = h.view.rootObject();
    auto fits = [&](int width, const char *state) {
        for (QQuickItem *b : {buttons[0], buttons[1], buttons[2]}) {
            QQuickItem *actions = b->parentItem(), *slot = actions ? actions->parentItem() : nullptr;
            QVERIFY(slot);
            QVERIFY2(actions->implicitWidth() <= slot->width() + 0.5,
                     qPrintable(QString("%1 at %2: the actions need %3, have %4").arg(state).arg(width).arg(actions->implicitWidth()).arg(slot->width())));
            QVERIFY(slot->mapToScene(QPointF(slot->width(), 0)).x() <= root->width());
        }
    };
    for (const int width : {540, 780}) {
        root->setWidth(width);
        QTest::qWait(100);
        fits(width, "idle");
        if (QTest::currentTestFailed())
            return;
        // its tip, on hover
        QTest::mouseMove(&h.view, buttons[0]->mapToScene(QPointF(buttons[0]->width() / 2, buttons[0]->height() / 2)).toPoint());
        QTest::qWait(300); // (with the shot's wait, past the tip's delay)
        h.shot(QString("git-app-icon-%1").arg(width));
    }
    QTest::mouseMove(&h.view, QPoint(5, 5));
    root->setWidth(540);
    QTest::qWait(100);
    // Disconnect asks again with a longer label: still in the slot (one click arms it only)
    QQuickItem *disconnect = nullptr;
    for (QQuickItem *i : buttons[0]->parentItem()->childItems())
        if (i->property("confirmText").isValid())
            disconnect = i;
    QVERIFY(disconnect);
    h.click(disconnect);
    QTRY_VERIFY(disconnect->property("armed").toBool());
    QTest::qWait(100);
    fits(540, "armed");
    h.shot("git-app-icon-540-armed");
    QCOMPARE(host.changes().size(), 0);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Settings → Git, a token account's Replace token: only on token rows; the new token goes
// to PATCH /connections/{id} as {token}, once however often it's submitted; a refusal shows
// under the field, which keeps what was pasted (also when the list reloads meanwhile); a
// good one reloads the list and empties the field, and so does Cancel.
void SwitchboardTests::gitReplaceToken() {
    MockGitHost host;
    QJsonObject old = MockGitHost::github("c3", "Old laptop", "old-account", "pat");
    old["ready"] = false;
    old["expiry"] = "expired";
    old["expires"] = 1700000000;
    old["error"] = "the personal access token has expired: replace it with a new one";
    host.conns = {MockGitHost::github("c1", "Personal", "me", "app"), MockGitHost::github("c2", "Work", "acme-dev", "pat"), old};
    GitSettingsHarness h(host.url());
    h.backend.loadConnections();
    QTRY_COMPARE_WITH_TIMEOUT(h.backend.connections().size(), 3, 5000);
    QVERIFY2(h.load(), qPrintable(h.warnings.join("\n")));
    QVERIFY(QTest::qWaitForWindowActive(&h.view));

    // the action is on the two token rows, not on the app's
    const QList<QQuickItem *> buttons = itemsNamed(h.view.contentItem(), "replaceToken");
    QCOMPARE(buttons.size(), 3);
    QVERIFY(!buttons[0]->isVisible());
    QVERIFY(buttons[1]->isVisible() && buttons[2]->isVisible());
    QVERIFY(!h.showing("replaceField"));
    // the account that doesn't work is not counted as connected
    QCOMPARE(h.eval("git.ghBroken.length").toInt(), 1);
    QVERIFY(h.eval("git.ghTokenTrouble").toBool());
    // each working account's repositories are counted once (the expired one's not at all)
    QTRY_COMPARE_WITH_TIMEOUT(h.eval("git.repoCounts['c2']").toInt(), 2, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(h.eval("git.repoCounts['c1']").toInt(), 2, 5000);
    QTest::qWait(100);
    QCOMPARE(host.count("GET", "/connections/c1/repos"), 1);
    QCOMPARE(host.count("GET", "/connections/c2/repos"), 1);
    QCOMPARE(host.count("GET", "/connections/c3/repos"), 0);

    // open it on the expired account and type a token GitHub refuses
    h.click(buttons[2]);
    QCOMPARE(h.eval("git.replacing").toString(), QString("c3"));
    QQuickItem *field = h.showing("replaceField");
    QVERIFY(field);
    QTRY_VERIFY(field->hasActiveFocus());
    QCOMPARE(field->property("echoMode").toInt(), 2); // TextInput.Password
    h.type("github_pat_refused");
    QCOMPARE(h.eval("git.tokenDraft").toString(), QString("github_pat_refused"));
    h.shot("git-replace-open");
    host.delayMs = 250;
    host.failStatus = 400;
    host.failError = "the token belongs to someone-else, but this connection is old-account's: add it as a new connection instead";
    const int lists = host.count("GET", "/connections");
    QTest::keyClick(&h.view, Qt::Key_Return);
    QCOMPARE(h.eval("git.rowBusy").toString(), QString("c3"));
    QTest::keyClick(&h.view, Qt::Key_Return); // again, and the button too, while it's on its way
    h.click(h.showing("replaceSave"));
    QTRY_COMPARE_WITH_TIMEOUT(h.eval("git.rowBusy").toString(), QString(), 5000);
    QTest::qWait(350); // (a second request would have been answered by now)
    QCOMPARE(host.changes().size(), 1);
    QCOMPARE(host.changes()[0].method, QString("PATCH"));
    QCOMPARE(host.changes()[0].path, QString("/connections/c3"));
    QCOMPARE(host.changes()[0].body, (QJsonObject{{"token", "github_pat_refused"}}));
    // refused: said under the field, which stays with its text; nothing reloaded
    QCOMPARE(h.eval("git.replacing").toString(), QString("c3"));
    QCOMPARE(h.eval("git.rowErr").toString(), host.failError);
    QVERIFY(h.showing("replaceError"));
    QCOMPARE(h.showing("replaceError")->property("text").toString(), host.failError);
    QCOMPARE(h.showing("replaceField")->property("text").toString(), QString("github_pat_refused"));
    QCOMPARE(host.count("GET", "/connections"), lists);
    h.shot("git-replace-error");

    // the list reloads (the window came back from the browser): the rows are rebuilt, the editor isn't lost
    QSignalSpy reloaded(&h.backend, &Backend::connectionsChanged);
    h.backend.loadConnections();
    QVERIFY(reloaded.wait(5000));
    QTRY_VERIFY(h.showing("replaceField"));
    QCOMPARE(h.showing("replaceField")->property("text").toString(), QString("github_pat_refused"));
    QCOMPARE(h.showing("replaceError")->property("text").toString(), host.failError);
    QTRY_VERIFY(h.showing("replaceField")->hasActiveFocus());

    // a good token: sent once (two clicks), the list reloads, the field is emptied and closed
    host.failStatus = 0;
    QTest::keyClick(&h.view, Qt::Key_A, Qt::ControlModifier);
    h.type(" github_pat_good ");
    const int listsBefore = host.count("GET", "/connections");
    QQuickItem *save = h.showing("replaceSave");
    h.click(save, false);
    h.click(save);
    QTRY_COMPARE_WITH_TIMEOUT(h.eval("git.replacing").toString(), QString(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(h.eval("git.githubs[2].ready").toBool(), true, 5000);
    QTest::qWait(350);
    QCOMPARE(host.changes().size(), 2);
    QCOMPARE(host.changes()[1].path, QString("/connections/c3"));
    QCOMPARE(host.changes()[1].body, (QJsonObject{{"token", "github_pat_good"}})); // (trimmed; nothing else sent)
    QCOMPARE(host.count("GET", "/connections"), listsBefore + 1);
    QCOMPARE(h.eval("git.tokenDraft").toString(), QString());
    QCOMPARE(h.eval("git.rowErr").toString(), QString());
    QVERIFY(!h.showing("replaceField"));
    for (QQuickItem *f : itemsNamed(h.view.contentItem(), "replaceField"))
        QCOMPARE(f->property("text").toString(), QString()); // no token left in a hidden field
    QCOMPARE(h.eval("git.ghBroken.length").toInt(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(host.count("GET", "/connections/c3/repos"), 1, 5000); // counted now that it works

    // Cancel forgets what was typed
    host.delayMs = 0;
    h.click(itemsNamed(h.view.contentItem(), "replaceToken")[1]);
    QCOMPARE(h.eval("git.replacing").toString(), QString("c2"));
    QTRY_VERIFY(h.showing("replaceField") && h.showing("replaceField")->hasActiveFocus());
    h.type("github_pat_never_sent");
    QCOMPARE(h.showing("replaceField")->property("text").toString(), QString("github_pat_never_sent"));
    h.click(h.showing("replaceCancel"));
    QCOMPARE(h.eval("git.replacing").toString(), QString());
    QCOMPARE(h.eval("git.tokenDraft").toString(), QString());
    for (QQuickItem *f : itemsNamed(h.view.contentItem(), "replaceField"))
        QCOMPARE(f->property("text").toString(), QString());
    // an app has no token: nothing opens, nothing is sent
    h.eval("git.startReplace(git.githubs[0])");
    QCOMPARE(h.eval("git.replacing").toString(), QString());
    h.eval("git.replacing = 'c1'; git.tokenDraft = 'x'; git.replaceToken(git.githubs[0])"); // (even forced open)
    QCOMPARE(h.eval("git.rowBusy").toString(), QString());
    QVERIFY(!h.showing("replaceField"));
    h.eval("git.closeRowEditor()");
    QCOMPARE(h.eval("git.tokenDraft").toString(), QString());
    QTest::qWait(250);
    QCOMPARE(host.changes().size(), 2);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Settings → Git: renaming keeps what's typed across a reload and a refusal and is sent
// once; names count code points like the server; the add form has a way back from every
// step, sends once, goes back to the name when the server says it's taken (the token
// stays), and is emptied only once the server has accepted.
void SwitchboardTests::gitAccountFormAndRename() {
    MockGitHost host;
    host.conns = {MockGitHost::github("c1", "Personal", "me", "app"), MockGitHost::github("c2", "Work", "acme-dev", "pat")};
    GitSettingsHarness h(host.url());
    h.backend.loadConnections();
    QTRY_COMPARE_WITH_TIMEOUT(h.backend.connections().size(), 2, 5000);
    QVERIFY2(h.load(), qPrintable(h.warnings.join("\n")));
    QVERIFY(QTest::qWaitForWindowActive(&h.view));

    // names: 60 characters, counted as the server does (code points, runs of spaces as one)
    QVERIFY(h.eval("git.nameProblem('😀'.repeat(60), '')").toString().isEmpty());
    QVERIFY(!h.eval("git.nameProblem('😀'.repeat(61), '')").toString().isEmpty());
    QVERIFY(h.eval("git.nameProblem('a'.repeat(30) + '   ' + 'b'.repeat(29), '')").toString().isEmpty());
    QVERIFY(!h.eval("git.nameProblem('a'.repeat(61), '')").toString().isEmpty());
    QVERIFY(!h.eval("git.nameProblem(' work ', '')").toString().isEmpty());
    QVERIFY(h.eval("git.nameProblem('Work', 'c2')").toString().isEmpty());

    // rename: what's typed survives the list reloading under it
    h.eval("git.startRename(git.githubs[0])");
    QQuickItem *field = h.showing("renameField");
    QVERIFY(field);
    QCOMPARE(field->property("text").toString(), QString("Personal"));
    QTRY_VERIFY(field->hasActiveFocus());
    QTest::keyClick(&h.view, Qt::Key_A, Qt::ControlModifier);
    h.type("Home");
    QSignalSpy reloaded(&h.backend, &Backend::connectionsChanged);
    h.backend.loadConnections();
    QVERIFY(reloaded.wait(5000));
    QTRY_VERIFY(h.showing("renameField"));
    QCOMPARE(h.showing("renameField")->property("text").toString(), QString("Home"));
    // refused by the server: said under the field, which stays; sent once for two Enters
    host.delayMs = 200;
    host.failStatus = 409;
    host.failError = "a connection named \"Home\" already exists";
    QTRY_VERIFY(h.showing("renameField")->hasActiveFocus());
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE_WITH_TIMEOUT(h.eval("git.rowErr").toString(), host.failError, 5000);
    QTest::qWait(300);
    QCOMPARE(host.changes().size(), 1);
    QCOMPARE(host.changes()[0].body, (QJsonObject{{"name", "Home"}}));
    QCOMPARE(h.eval("git.renaming").toString(), QString("c1"));
    QCOMPARE(h.showing("renameField")->property("text").toString(), QString("Home"));
    QCOMPARE(h.showing("renameError")->property("text").toString(), host.failError);
    // accepted: closed and reloaded
    host.failStatus = 0;
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE_WITH_TIMEOUT(h.eval("git.githubs[0].name").toString(), QString("Home"), 5000);
    QCOMPARE(h.eval("git.renaming").toString(), QString());
    QCOMPARE(host.changes().size(), 2);

    // add an account with a token: Back from the last step and from the middle one
    h.eval("git.ghAdding = true; ghName.text = 'Work'");
    QVERIFY(!h.eval("git.nameProblem(ghName.text, '')").toString().isEmpty());
    h.eval("ghName.text = 'Client X'; git.ghAuth = 'pat'; git.ghStep = 3");
    QVERIFY(h.showing("ghBack3"));
    h.click(h.showing("ghBack3"));
    QCOMPARE(h.eval("git.ghStep").toInt(), 2);
    QTRY_VERIFY(h.showing("ghBack2"));
    h.click(h.showing("ghBack2"));
    QCOMPARE(h.eval("git.ghStep").toInt(), 1);
    QCOMPARE(h.eval("ghName.text").toString(), QString("Client X"));
    // the server says the name is taken (added elsewhere meanwhile): back to the name, both kept
    h.eval("git.ghStep = 3; ghToken.text = 'github_pat_new'");
    host.failStatus = 409;
    host.failError = "a connection named \"Client X\" already exists";
    h.eval("git.connectGitHubToken(); git.connectGitHubToken()"); // (Enter twice)
    QVERIFY(h.eval("git.busy").toBool());
    QTRY_COMPARE_WITH_TIMEOUT(h.eval("git.busy").toBool(), false, 5000);
    QTest::qWait(300);
    QCOMPARE(host.changes().size(), 3);
    QCOMPARE(host.changes()[2].path, QString("/connections/github/token"));
    QCOMPARE(host.changes()[2].body, (QJsonObject{{"name", "Client X"}, {"token", "github_pat_new"}}));
    QCOMPARE(h.eval("git.ghStep").toInt(), 1);
    QCOMPARE(h.eval("ghName.text").toString(), QString("Client X"));
    QCOMPARE(h.eval("ghToken.text").toString(), QString("github_pat_new"));
    QCOMPARE(h.eval("git.ghNameErr").toString(), host.failError);
    QCOMPARE(h.showing("ghNameProblem")->property("text").toString(), host.failError);
    QCOMPARE(h.eval("git.err").toString(), QString());
    // a refused token is another matter: the step stays, with the token, and the banner says why
    host.failStatus = 400;
    host.failError = "GitHub rejected the token: Bad credentials";
    h.eval("ghName.text = 'Client Y'; git.ghStep = 3; git.connectGitHubToken()");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval("git.err").toString(), host.failError, 5000);
    QCOMPARE(h.eval("git.ghStep").toInt(), 3);
    QCOMPARE(h.eval("ghToken.text").toString(), QString("github_pat_new"));
    // accepted: only now is the form (and the token in it) emptied
    host.failStatus = 0;
    h.eval("git.connectGitHubToken()");
    QCOMPARE(h.eval("ghToken.text").toString(), QString("github_pat_new")); // (still there while it's on its way)
    QTRY_COMPARE_WITH_TIMEOUT(h.eval("git.githubs.length").toInt(), 3, 5000);
    QCOMPARE(h.eval("git.githubs[2].name").toString(), QString("Client Y"));
    QCOMPARE(h.eval("ghToken.text").toString(), QString());
    QCOMPARE(h.eval("ghName.text").toString(), QString());
    QVERIFY(!h.eval("git.ghAdding").toBool());

    // add an account with an app: the form waits for the server's answer
    const int before = host.changes().size();
    host.failStatus = 409;
    host.failError = "a connection named \"Team\" already exists";
    h.eval("git.ghAdding = true; ghName.text = 'Team'; git.ghAuth = 'app'; git.ghStep = 2");
    QTRY_VERIFY(h.showing("ghCreateApp"));
    QStringList permissions;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), "ghPermission"))
        if (i->isVisible())
            permissions << i->property("text").toString();
    QCOMPARE(permissions.filter("Workflows · read & write").size(), 1);
    h.shot("git-github-app-permissions");
    h.click(h.showing("ghCreateApp"), false);
    h.click(h.showing("ghCreateApp"));
    QCOMPARE(h.eval("ghName.text").toString(), QString("Team")); // (not emptied before the answer)
    QTRY_COMPARE_WITH_TIMEOUT(h.eval("git.busy").toBool(), false, 5000);
    QTest::qWait(300);
    QCOMPARE(host.changes().size(), before + 1);
    QCOMPARE(host.changes()[before].body, (QJsonObject{{"name", "Team"}}));
    QVERIFY(h.eval("git.ghAdding").toBool());
    QCOMPARE(h.eval("git.ghStep").toInt(), 1);
    QCOMPARE(h.eval("ghName.text").toString(), QString("Team"));
    QCOMPARE(h.eval("git.ghNameErr").toString(), host.failError);
    host.failStatus = 0;
    h.eval("git.ghStep = 2; git.createGitHubApp()");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval("git.ghAdding").toBool(), false, 5000);
    QCOMPARE(h.eval("ghName.text").toString(), QString());
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Opt-in: several GitHub accounts in Settings → Git and in the repository picker, against a
// mock server (SB_SETTINGS_SERVER) that lists them and accepts PATCH/POST (a token with "other" in it is
// refused); pictures to SB_SHOTS. What it shows is tested without a server in gitReplaceToken.
void SwitchboardTests::gitAccountsShots() {
    const QString server = qEnvironmentVariable("SB_SETTINGS_SERVER"), dir = qEnvironmentVariable("SB_SHOTS");
    if (server.isEmpty() || dir.isEmpty())
        QSKIP("set SB_SETTINGS_SERVER and SB_SHOTS");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    Theme theme;
    Markdown md(&theme);
    Backend backend(server);
    backend.m_projectId = "-";
    backend.loadConnections();
    QTRY_VERIFY_WITH_TIMEOUT(!backend.connections().isEmpty(), 5000);
    QQuickView view;
    backend.setEngine(view.engine());
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &md);
    QQmlComponent c(view.engine());
    c.setData("import QtQuick\nimport QtQuick.Controls\nimport QtQuick.Controls.Material\nRectangle { width: 820; height: 1100; color: Ui.bg;"
              " Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
              " Flickable { anchors.fill: parent; anchors.margins: 24; contentHeight: g.implicitHeight; GitConnections { id: g; objectName: \"git\"; width: parent.width } }"
              " RepoPicker { objectName: \"picker\"; anchors.centerIn: parent; width: 780; height: 528 } }",
              QUrl("qrc:/gitaccountsharness.qml"));
    QObject *root = c.create(view.rootContext());
    QVERIFY2(root, qPrintable(c.errorString()));
    view.setContent(QUrl("qrc:/gitaccountsharness.qml"), nullptr, root);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QObject *git = root->findChild<QObject *>("git");
    QVERIFY(git);
    auto shot = [&](const QString &n) { QTest::qWait(600); view.grabWindow().save(dir + "/git-" + n + ".png"); };
    auto eval = [&](const QString &js) { QQmlExpression e(qmlContext(git->findChildren<QObject *>(Qt::FindDirectChildrenOnly).first()), git, js); const QVariant v = e.evaluate(); if (e.hasError()) qWarning() << e.error().toString(); return v; };
    shot("list"); // every account, PAT near expiry and expired
    QCOMPARE(eval("git.githubs.length").toInt(), 4);
    QCOMPARE(eval("Ui.connLabel(git.githubs[1])").toString(), QString("Work · acme-dev"));
    QCOMPARE(eval("Ui.connLabel({kind:'github', name:'', account:'x'})").toString(), QString("GitHub · x"));
    QCOMPARE(eval("Ui.tokenExpiry(git.githubs[2]).state").toString(), QString("soon"));
    QCOMPARE(eval("Ui.tokenExpiry(git.githubs[3]).state").toString(), QString("expired"));
    QVERIFY(!eval("git.nameProblem(' work ', '')").toString().isEmpty()); // taken (case, spaces aside)
    QVERIFY(eval("git.nameProblem('Work', 'c2')").toString().isEmpty()); // itself
    // rename in place
    eval("git.startRename(git.githubs[0])");
    shot("rename");
    eval("git.rename(git.githubs[0], 'Home')"); // (the field's Save does this)
    QTRY_COMPARE_WITH_TIMEOUT(eval("git.githubs[0].name").toString(), QString("Home"), 5000);
    QCOMPARE(eval("git.renaming").toString(), QString());
    // replace a token in place: open on the expired account, then refused by the server
    eval("git.startReplace(git.githubs[3]); git.tokenDraft = 'github_pat_other_account'");
    shot("replace");
    eval("git.replaceToken(git.githubs[3])");
    QTRY_VERIFY_WITH_TIMEOUT(!eval("git.rowErr").toString().isEmpty(), 5000);
    QCOMPARE(eval("git.tokenDraft").toString(), QString("github_pat_other_account"));
    shot("replace-error");
    eval("git.tokenDraft = 'github_pat_fresh'; git.replaceToken(git.githubs[3])");
    QTRY_COMPARE_WITH_TIMEOUT(eval("git.githubs[3].ready").toBool(), true, 5000);
    QCOMPARE(eval("git.replacing").toString(), QString());
    shot("replaced");
    // add: name + App
    git->setProperty("ghAdding", true);
    eval("ghName.text = 'Client X'");
    shot("add-app");
    git->setProperty("ghStep", 2);
    shot("add-app-step2");
    git->setProperty("ghAuth", "pat");
    shot("add-pat-step2");
    git->setProperty("ghStep", 3);
    shot("add-pat");
    eval("ghToken.text = 'github_pat_secret'; git.connectGitHubToken()");
    QTRY_COMPARE_WITH_TIMEOUT(eval("git.githubs.length").toInt(), 5, 5000);
    QCOMPARE(eval("git.githubs[4].name").toString(), QString("Client X"));
    shot("added");
    // picker: one chip per ready account, named; the filter keys on the id (survives a rename)
    git->setProperty("visible", false);
    QObject *picker = root->findChild<QObject *>("picker");
    QMetaObject::invokeMethod(picker, "open");
    QTest::qWait(400);
    picker->setProperty("source", "c2");
    QMetaObject::invokeMethod(picker, "load");
    QTRY_COMPARE_WITH_TIMEOUT(picker->property("repos").toList().size(), 3, 5000);
    shot("picker");
}
