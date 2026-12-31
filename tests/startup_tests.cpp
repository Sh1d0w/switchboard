// What the app asks for as it starts, against a server whose answers the test holds and lets go
// by hand: the chats don't wait for a settings list, an Owner's lists are asked for only by an
// Owner's app, and an answer an event overtook brings nothing back.
#include "harness.h"
#include "switchboard_tests.h"

namespace {
struct StartupHost : MockGitHost {
    QTemporaryDir config; // (a token file of this test's own)
    QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QString scope = "owner"; // ("" : a server that checks no devices)
    QSet<QString> hold;
    QHash<QString, QByteArray> answers{
        {"/projects", R"([{"id":"p1","name":"Storefront","created":2},{"id":"p2","name":"Payments","created":1}])"},
        {"/threads", R"([{"id":"t0000a1","project_id":"p1","title":"Speed up checkout","kind":"orchestrator","status":"idle"}])"},
        {"/last_event", R"({"id":7})"},
        {"/machines", R"([{"id":"m1","name":"studio","capability":{"docker":true}}])"},
        {"/mcp/servers", R"([{"slug":"jira","name":"Jira"}])"},
        {"/automations", R"({"automations":[{"id":"a1","name":"Changelog"}],"server_tz":"UTC"})"},
        {"/feed", R"({"items":[{"id":"f1","title":"Weekly digest","rev":1}]})"},
        {"/backup", R"({"on":true})"},
        {"/inbox", "[]"}, {"/models", "[]"}, {"/providers", "[]"}, {"/connections", "[]"}};

    explicit StartupHost(const QString &s) : scope(s) {
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        if (!s.isEmpty())
            DeviceToken::save(url(), {"sbd_dev", "dev1", "box", s, {}});
        custom = [this](const Req &r, int &, QByteArray &body) {
            if (r.path == "/whoami") {
                QJsonObject security{{"mode", scope.isEmpty() ? "none" : "enforced"}, {"claimed", true}};
                if (!scope.isEmpty())
                    security["device"] = QJsonObject{{"id", "dev1"}, {"name", "box"}, {"scope", scope}, {"caps", QJsonArray{}}};
                body = QJsonDocument(QJsonObject{{"version", "1.28.0"}, {"api", Backend::clientApi}, {"api_min", 1}, {"feed", true}, {"security", security}}).toJson();
                return true;
            }
            if (!answers.contains(r.path))
                return false;
            body = answers.value(r.path);
            return true;
        };
        held = [this](const Req &r) { return r.path == "/stream" || hold.contains(r.path); }; // (a stream that is open and says nothing)
    }
    ~StartupHost() { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); }
    int asked(const QString &path) const { return count("GET", path); }
    void letGo(const QString &path) {
        hold.remove(path);
        release("GET", path);
    }
};

QStringList namesOf(const QVariantList &l, const QString &key = "name") {
    QStringList out;
    for (const auto &v : l)
        out << v.toMap().value(key).toString();
    return out;
}
const QStringList settingsLists{"/machines", "/mcp/servers", "/backup", "/inbox", "/connections", "/automations", "/feed", "/uploads/limits", "/models", "/providers"};
}

void SwitchboardTests::chatsDontWaitForSettingsLists() {
    StartupHost host("owner");
    host.hold = QSet<QString>(settingsLists.cbegin(), settingsLists.cend());
    Backend b(host.url());
    b.refresh();
    QTRY_VERIFY(b.m_threads.contains("t0000a1") && host.asked("/stream") == 1);
    QCOMPARE(namesOf(b.m_projects), (QStringList{"Storefront", "Payments"}));
    QVERIFY(b.m_connected);
    QVERIFY(b.m_machines.isEmpty() && b.m_mcpServers.isEmpty());
    for (const QString &path : settingsLists) // (all at once: more than Qt's 6 connections)
        QTRY_VERIFY(host.holding("GET", path));
    QStringList order;
    for (const auto &r : std::as_const(host.log))
        order << r.path;
    QCOMPARE(order.first(), QString("/whoami"));
    order.removeIf([](const QString &p) { return p != "/last_event" && p != "/threads" && p != "/stream"; });
    QCOMPARE(order, (QStringList{"/last_event", "/threads", "/stream"}));
    for (const QString &path : settingsLists) {
        QCOMPARE(host.asked(path), 1);
        host.letGo(path);
    }
    QTRY_VERIFY(!b.m_machines.isEmpty() && !b.m_mcpServers.isEmpty() && !b.m_automations.isEmpty() && !b.m_feed.isEmpty() && !b.m_backup.isEmpty());
}

void SwitchboardTests::aDeviceNeverAsksForOwnerLists() {
    StartupHost host("device");
    Backend b(host.url());
    b.refresh();
    QTRY_VERIFY(b.m_threads.contains("t0000a1") && !b.m_automations.isEmpty());
    const int inbox = host.asked("/inbox");
    for (const char *type : {"machines", "mcp_servers", "mcp_auth", "backup"}) // (nor when an event says they changed)
        b.handleEvent({{"type", type}});
    QTRY_VERIFY(host.asked("/inbox") > inbox); // (mcp_auth reads the inbox too: the events are through)
    QCOMPARE(host.asked("/machines") + host.asked("/mcp/servers") + host.asked("/backup"), 0);
}

void SwitchboardTests::ownerListsFollowTheScope() {
    StartupHost host("owner");
    host.scope = "device"; // (demoted since it last ran: /whoami says so before anything is asked)
    Backend b(host.url());
    b.refresh();
    QTRY_VERIFY(b.m_threads.contains("t0000a1") && !b.m_automations.isEmpty());
    QCOMPARE(host.asked("/machines") + host.asked("/mcp/servers"), 0);
    host.scope = "owner";
    b.whoamiAgain();
    QTRY_VERIFY(!b.m_machines.isEmpty() && !b.m_mcpServers.isEmpty() && !b.m_backup.isEmpty());
    QVERIFY(b.resourcesSupported());
    // demoted while they are on their way again: the late answers don't bring them back
    host.hold = {"/machines", "/mcp/servers", "/backup"};
    b.loadMachines();
    b.loadMcpServers();
    b.loadBackup();
    QTRY_VERIFY(host.holding("GET", "/machines") && host.holding("GET", "/mcp/servers") && host.holding("GET", "/backup"));
    host.scope = "device";
    b.whoamiAgain();
    QTRY_VERIFY(!b.ownerSurface());
    QVERIFY(b.m_machines.isEmpty() && b.m_mcpServers.isEmpty() && b.m_backup.isEmpty() && b.m_resources.isEmpty());
    for (const char *path : {"/machines", "/mcp/servers", "/backup"})
        host.letGo(path);
    QTRY_VERIFY(!b.m_loads["/machines"].busy && !b.m_loads["/mcp/servers"].busy && !b.m_loads["/backup"].busy);
    QVERIFY(b.m_machines.isEmpty() && b.m_mcpServers.isEmpty() && b.m_backup.isEmpty());
}

void SwitchboardTests::anUnpairedAppHasTheOwnerLists() {
    StartupHost host("");
    Backend b(host.url());
    b.refresh();
    QTRY_VERIFY(!b.m_machines.isEmpty() && !b.m_mcpServers.isEmpty() && b.m_threads.contains("t0000a1"));
}

void SwitchboardTests::overtakenListsBringNothingBack() {
    StartupHost host("owner");
    Backend b(host.url());
    b.refresh();
    QTRY_VERIFY(b.m_threads.contains("t0000a1") && b.m_projects.size() == 2 && !b.m_automations.isEmpty() && !b.m_feed.isEmpty());
    // the stream came back and everything is read again; meanwhile the replay says what changed
    host.hold = {"/projects", "/automations", "/feed"};
    b.resync();
    b.loadAutomations();
    QTRY_VERIFY(host.holding("GET", "/projects") && host.holding("GET", "/automations") && host.holding("GET", "/feed"));
    QList<QStringList> projects, automations, feed;
    connect(&b, &Backend::projectsChanged, &b, [&] { projects << namesOf(b.m_projects); });
    connect(&b, &Backend::automationsChanged, &b, [&] { automations << namesOf(b.m_automations, "id"); });
    connect(&b, &Backend::feedChanged, &b, [&] { feed << namesOf(b.m_feed, "id"); });
    b.handleEvent({{"id", 8}, {"type", "project"}, {"payload", QVariantMap{{"id", "p1"}, {"name", "Shop"}}}});
    b.handleEvent({{"id", 9}, {"type", "automation"}, {"payload", QVariantMap{{"action", "deleted"}, {"automation", QVariantMap{{"id", "a1"}}}}}});
    b.handleEvent({{"id", 10}, {"type", "feed"}, {"payload", QVariantMap{{"item", QVariantMap{{"id", "f1"}, {"rev", 2}, {"dismissed", true}}}}}});
    host.answers["/projects"] = R"([{"id":"p1","name":"Shop"},{"id":"p2","name":"Payments"},{"id":"p4","name":"New"}])";
    host.answers["/automations"] = R"({"automations":[{"id":"a2"}],"server_tz":"UTC"})";
    host.answers["/feed"] = R"({"items":[{"id":"f2","rev":1}]})";
    for (const char *path : {"/projects", "/automations", "/feed"})
        host.letGo(path);
    QTRY_VERIFY(b.m_projects.size() == 3 && !b.m_automations.isEmpty() && !b.m_feed.isEmpty());
    QCOMPARE(projects, (QList<QStringList>{{"Shop", "Payments"}, {"Shop", "Payments", "New"}}));
    QCOMPARE(automations, (QList<QStringList>{{}, {"a2"}}));
    QCOMPARE(feed, (QList<QStringList>{{}, {"f2"}}));
}

void SwitchboardTests::aDeletedProjectStaysDeleted() {
    StartupHost host("owner");
    Backend b(host.url());
    b.refresh();
    QTRY_VERIFY(b.m_threads.contains("t0000a1") && b.m_projects.size() == 2);
    host.hold = {"/projects"};
    b.resync();
    QTRY_VERIFY(host.holding("GET", "/projects"));
    QList<QStringList> projects;
    connect(&b, &Backend::projectsChanged, &b, [&] { projects << namesOf(b.m_projects); });
    host.answers["/projects"] = R"([{"id":"p2","name":"Payments"}])";
    b.handleEvent({{"id", 8}, {"type", "project_deleted"}, {"payload", QVariantMap{{"id", "p1"}}}});
    host.letGo("/projects");
    QTRY_COMPARE(namesOf(b.m_projects), (QStringList{"Payments"}));
    QTRY_COMPARE(b.m_projectId, QString("p2"));
    for (const QStringList &shown : std::as_const(projects))
        QCOMPARE(shown, (QStringList{"Payments"}));
}

void SwitchboardTests::anOlderProjectListDoesntReplaceANewer() {
    StartupHost host("owner");
    Backend b(host.url());
    b.refresh();
    QTRY_VERIFY(b.m_threads.contains("t0000a1") && b.m_projects.size() == 2);
    host.hold = {"/projects"};
    int answered = 0;
    b.loadProjects([&] { ++answered; });
    QTRY_COMPARE(host.holding("GET", "/projects"), 1);
    host.answers["/projects"] = R"([{"id":"p1","name":"Shop"}])";
    b.loadProjects([&] { ++answered; });
    QTRY_COMPARE(host.holding("GET", "/projects"), 2);
    host.waiting.takeLast().second(); // (the newer one's answer first)
    QTRY_COMPARE(answered, 1);
    host.letGo("/projects");
    QTRY_COMPARE(answered, 2);
    QCOMPARE(namesOf(b.m_projects), (QStringList{"Shop"}));
}

// The connections a host gets are set by the first request to it, whichever that is.
void SwitchboardTests::everyFirstRequestAllowsTheConnections() {
    StartupHost host("owner");
    host.hold = QSet<QString>(settingsLists.cbegin(), settingsLists.cend());
    Backend b(host.url());
    bool answered = false;
    b.sendAt(host.url(), host.url(), "GET", "/whoami", {}, [&](const QString &, const QVariant &) { answered = true; });
    QTRY_VERIFY(answered);
    b.refresh();
    for (const QString &path : settingsLists)
        QTRY_VERIFY(host.holding("GET", path));
    QTRY_VERIFY(b.m_threads.contains("t0000a1"));
}

void SwitchboardTests::anOlderProjectFailureSaysNothing() {
    StartupHost host("owner");
    Backend b(host.url());
    b.refresh();
    QTRY_VERIFY(b.m_threads.contains("t0000a1") && b.m_projects.size() == 2);
    host.hold = {"/projects"};
    host.cutAfter = 3; // (the older one's answer breaks off)
    b.loadProjects([] {});
    QTRY_COMPARE(host.holding("GET", "/projects"), 1);
    host.cutAfter = -1;
    bool shown = false;
    b.loadProjects([&] { shown = true; });
    QTRY_COMPARE(host.holding("GET", "/projects"), 2);
    host.waiting.takeLast().second();
    QTRY_VERIFY(shown);
    QSignalSpy changed(&b, &Backend::projectsChanged);
    host.letGo("/projects");
    QTRY_COMPARE(b.m_net.findChildren<QNetworkReply *>().size(), 1); // (its answer is through: the stream's is left)
    QVERIFY(!b.m_projectsFailed && changed.isEmpty());
}
