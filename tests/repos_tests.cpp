#include "switchboard_tests.h"

// The add-repository picker stays open across taps (the filter survives), adds the rows
// with a green check for the ones already in the project, and a second tap removes one.
// The plain-URL form is add-only and leaves the picker open too.
void SwitchboardTests::repoPickerToggles() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/connections") {
            body = R"([{"id":"cn_1","kind":"github","name":"Work","account":"acme","ready":true}])";
            return true;
        }
        if (r.path == "/presets" || r.path == "/settings/advisor") { body = "{}"; return true; }
        if (r.path == "/connections/cn_1/repos") {
            const QString q = QUrlQuery(r.query).queryItemValue("q").toLower();
            QJsonArray list;
            for (const QString &repo : {QString("one"), QString("one-two"), QString("two")}) {
                const QString full = "o/" + repo;
                if (q.isEmpty() || full.toLower().contains(q))
                    list.append(QJsonObject{{"name", repo}, {"full_name", full}, {"private", false}, {"url", QString("https://example.com/%1.git").arg(repo)}});
            }
            body = QJsonDocument(list).toJson();
            return true;
        }
        return false;
    };
    MockGitHost &mhost = host;
    QmlHarness h(1000, 880, mhost.url());
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_projectId = "pj";
    h.backend.m_project = {
        {"id", "pj"}, {"name", "demo"},
        {"repos", QVariantList{QVariantMap{{"name", "already"}, {"url", "https://example.com/already.git"}, {"conn", "cn_1"}}}},
    };
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine()); // (the requests' callbacks run in it)
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QTest::qWait(50);
    QObject *picker = pd->findChild<QObject *>("repoPicker");
    QVERIFY(picker);
    QMetaObject::invokeMethod(picker, "open");
    // every repository of the ready connection, then the filter narrows the list
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 3, 5000);
    QObject *search = h.find("repoSearch");
    QVERIFY(search);
    h.click(qobject_cast<QQuickItem *>(search));
    h.type("one");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 2, 5000);
    QCOMPARE(h.eval(picker, "search.text").toString(), QString("one"));
    // clicking a row adds it: the picker stays open, the filter stays, the check shows
    auto rows = [&] { QList<QQuickItem *> out;
        for (QQuickItem *i : itemsNamed(h.view.contentItem(), "repoRow"))
            if (i->isVisible()) out << i;
        return out; };
    auto checks = [&] { int n = 0;
        for (QQuickItem *i : itemsNamed(h.view.contentItem(), "addedCheck"))
            if (i->isVisible()) ++n;
        return n; };
    QCOMPARE(checks(), 0);
    QList<QQuickItem *> rowsNow = rows();
    QCOMPARE(rowsNow.size(), 2);
    h.click(rowsNow.first()); // o/one
    QTRY_VERIFY_WITH_TIMEOUT(h.eval(picker, "addedUrls.indexOf('https://example.com/one') >= 0").toBool(), 5000);
    // the check: one for o/one
    QTRY_COMPARE_WITH_TIMEOUT(checks(), 1, 5000);
    QCOMPARE(h.eval(picker, "search.text").toString(), QString("one"));
    QCOMPARE(picker->property("opened").toBool(), true);
    QList<QQuickItem *> rowsAgain = rows();
    QCOMPARE(rowsAgain.size(), 2);
    h.click(rowsAgain.last()); // o/one-two
    QTRY_COMPARE_WITH_TIMEOUT(checks(), 2, 5000);
    QCOMPARE(h.eval(picker, "search.text").toString(), QString("one"));
    // a second tap on the same row removes it: the check goes, the form shrinks
    h.click(rows().first()); // o/one again
    QTRY_COMPARE_WITH_TIMEOUT(checks(), 1, 5000);
    // the project's form now holds the initial repo and o/one-two, nothing else
    QCOMPARE(h.eval(pd, "repoRows.count").toInt(), 2);
    QCOMPARE(h.eval(pd, "repoRows.get(1).url").toString(), QString("https://example.com/one-two.git"));
    QCOMPARE(picker->property("opened").toBool(), true); // (still open)
    h.shot("repo-picker-toggles");
    QMetaObject::invokeMethod(picker, "close");
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// A repository's branch (switchboard-core: docs/site/reference/features.md, GIT-015): read
// from the project, kept on a save that doesn't touch it (the server clears one left out),
// edited in the row's Branch field, which marks the section changed; a new row has none.
void SwitchboardTests::repoBranchField() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path == "/connections") { body = "[]"; return true; }
        if (r.path == "/presets" || r.path == "/settings/advisor") { body = "{}"; return true; }
        return false;
    };
    QmlHarness h(1000, 880, host.url());
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_projectId = "pj";
    h.backend.m_project = {
        {"id", "pj"}, {"name", "demo"},
        {"repos", QVariantList{
            QVariantMap{{"name", "api"}, {"url", "https://example.com/api.git"}, {"conn", "cn_1"}, {"branch", "develop"}},
            QVariantMap{{"name", "web"}, {"url", "https://example.com/web.git"}}}},
    };
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QTest::qWait(50);
    // read, and sent back as read
    QCOMPARE(h.eval(pd, "body().repos[0].branch").toString(), QString("develop"));
    QCOMPARE(h.eval(pd, "body().repos[0].conn").toString(), QString("cn_1"));
    QCOMPARE(h.eval(pd, "body().repos[1].branch").toString(), QString(""));
    QCOMPARE(h.eval(pd, "dirty").toBool(), false);
    // the fields show it: the first row's holds develop, the second's is empty (the default)
    QList<QQuickItem *> fields;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), "repoBranch"))
        if (i->isVisible()) fields << i;
    QCOMPARE(fields.size(), 2);
    QCOMPARE(fields[0]->property("text").toString(), QString("develop"));
    QCOMPARE(fields[1]->property("text").toString(), QString(""));
    h.shot("repo-branch-field");
    // typing a branch into the second row marks General changed and goes into the body
    h.click(fields[1]);
    h.type("release/2");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(pd, "body().repos[1].branch").toString(), QString("release/2"), 5000);
    QCOMPARE(h.eval(pd, "marks.general").toBool(), true);
    QCOMPARE(h.eval(pd, "body().repos[0].branch").toString(), QString("develop"));
    // spaces around it aren't sent
    h.eval(pd, "(repoRows.setProperty(1, 'branch', '  next '), repoRev++)");
    QCOMPARE(h.eval(pd, "body().repos[1].branch").toString(), QString("next"));
    // a row added by the picker has none
    QObject *picker = pd->findChild<QObject *>("repoPicker");
    QVERIFY(picker);
    QMetaObject::invokeMethod(picker, "picked", Q_ARG(QString, "new"), Q_ARG(QString, "https://example.com/new.git"), Q_ARG(QString, ""));
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(pd, "repoRows.count").toInt(), 3, 5000);
    QCOMPARE(h.eval(pd, "body().repos[2].branch").toString(), QString(""));
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// Resync (switchboard-core: docs/site/reference/client-contract.md): a chip for a shared copy
// that's missing or damaged, a button on saved repositories, and the server's own answer
// under the row; no button on a server without repo_mirrors.
void SwitchboardTests::repoResync() {
    const QVariantMap project = {
        {"id", "pj"}, {"name", "Storefront"},
        {"repos", QVariantList{
            QVariantMap{{"name", "api"}, {"url", "https://github.com/northwind/api.git"}, {"branch", "develop"}},
            QVariantMap{{"name", "web"}, {"url", "https://github.com/northwind/web.git"}},
            QVariantMap{{"name", "docs"}, {"url", "https://github.com/northwind/docs.git"}}}},
    };
    QVariantMap mirrors = {
        {"api", QVariantMap{{"state", "damaged"}, {"message", "the commit of refs/heads/develop is missing"}}},
        {"web", QVariantMap{{"state", "missing"}, {"message", "the server's shared copy is gone"}}},
        {"docs", QVariantMap{{"state", "ok"}}}};
    MockGitHost host;
    QStringList asked;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path.endsWith("/resync")) {
            asked << r.path;
            if (r.path.contains("/web/")) {
                status = 400;
                body = R"x({"error":"the shared copy of web is damaged and can't be repaired without losing work that isn't on its remote: sb/main (1f2e3d4c5b)"})x";
            } else {
                mirrors["api"] = QVariantMap{{"state", "ok"}, {"message", "it was damaged, and was repaired"}};
                body = R"({"state":"ok","message":"it was damaged, and was repaired","problems":["Couldn't update api: the remote didn't answer"]})";
            }
            return true;
        }
        if (r.path == "/connections") { body = "[]"; return true; }
        if (r.path == "/projects/pj") {
            body = QJsonDocument::fromVariant(QVariantMap{{"project", project}, {"secrets", QVariantList()}, {"repo_mirrors", mirrors}}).toJson();
            return true;
        }
        body = "{}";
        return true;
    };
    QmlHarness h(1000, 880, host.url());
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_projectId = "pj";
    h.backend.m_project = project;
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QTest::qWait(50);
    auto shown = [&](const char *name) {
        QList<QQuickItem *> l;
        for (QQuickItem *i : itemsNamed(h.view.contentItem(), name))
            if (i->isVisible()) l << i;
        return l;
    };
    QCOMPARE(shown("repoResync").size(), 0); // (a server from before)
    h.backend.m_project.insert("repo_mirrors", mirrors);
    emit h.backend.projectChanged();
    QTRY_COMPARE(shown("repoResync").size(), 3);
    QCOMPARE(shown("repoMirror").size(), 2);
    QCOMPARE(shown("repoMirror")[0]->property("tip").toString(), QString("The commit of refs/heads/develop is missing"));
    QCOMPARE(shown("repoResyncResult").size(), 0);
    h.shot("repo-resync-state");
    h.click(shown("repoResync")[0]);
    QTRY_COMPARE(shown("repoResyncResult").size(), 1);
    QTRY_COMPARE(shown("repoResyncResult")[0]->property("text").toString(), QString("Resynced: It was damaged, and was repaired\nCouldn't update api: the remote didn't answer"));
    QTRY_COMPARE(shown("repoMirror").size(), 1); // (the project is read again)
    h.click(shown("repoResync")[1]);
    QTRY_COMPARE(shown("repoResyncResult").size(), 2);
    QTRY_VERIFY(shown("repoResyncResult")[1]->property("text").toString().startsWith("Resync failed: The shared copy of web is damaged"));
    QCOMPARE(asked, QStringList({"/projects/pj/repos/api/resync", "/projects/pj/repos/web/resync"}));
    QCOMPARE(h.eval(pd, "dirty").toBool(), false);
    h.shot("repo-resync-result");
    // a repository not saved yet has nothing to resync
    h.eval(pd, "repoRows.append({ rname: 'new', url: 'https://github.com/northwind/new.git', conn: '', branch: '' })");
    QTest::qWait(50);
    QCOMPARE(shown("repoResync").size(), 3);
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// Registry logins (switchboard-core: docs/site/reference/client-contract.md, "Registry
// logins"): the project carries them beside its secrets (GET /projects/{id}'s registry_logins,
// kept through a project event); a server without them shows nothing and isn't asked for the
// machines. Project settings → Environment lists them, adds one (a multi-line password sent
// whole, the server's 400 shown as it is, the fields kept to correct), removes one on a second
// click, and never fills the password in. A machine with a VM whose agent can't use them gets
// a line; one that can, or one without a VM, doesn't. A host with a port is one path segment,
// encoded once; the line break a paste ends with isn't sent; Tab leaves the password field;
// an answer that comes after the form closed, opened again or showed another project changes
// nothing typed there and shows no error in it.
void SwitchboardTests::registryLogins() {
    QJsonArray logins{QJsonObject{{"host", "gcr.io"}, {"username", "_json_key"}}};
    int mode = 0; // 0: an older server (no registry_logins), 1: the logins, 2: null
    bool refuseRemove = false;
    const QJsonArray machines{
        QJsonObject{{"machine_id", "m1"}, {"machine", "gmktec"}, {"online", true}, {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}, {"registry_logins", false}}}}}},
        QJsonObject{{"machine_id", "m2"}, {"machine", "box"}, {"online", true}, {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}, {"registry_logins", true}}}}}},
        QJsonObject{{"machine_id", "m3"}, {"machine", "laptop"}, {"online", true}, {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "compose"}, {"registry_logins", false}}}}}},
        QJsonObject{{"machine_id", "m4"}, {"machine", "old-nuc"}, {"online", false}, {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}}}}}},
        QJsonObject{{"machine_id", "m5"}, {"machine", "pi"}, {"online", true}, {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "none"}, {"reason", "no KVM"}}}}}},
    };
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/connections") { body = "[]"; return true; }
        if (r.path == "/presets" || r.path == "/settings/advisor") { body = "{}"; return true; }
        if (r.method == "GET" && r.path == "/projects/pj") {
            QJsonObject o{{"project", QJsonObject{{"id", "pj"}, {"name", "demo"}}}, {"secrets", QJsonArray{}}};
            if (mode == 1)
                o["registry_logins"] = logins;
            else if (mode == 2)
                o["registry_logins"] = QJsonValue::Null;
            body = QJsonDocument(o).toJson();
            return true;
        }
        if (r.method == "GET" && r.path == "/projects/pj/resources") {
            body = QJsonDocument(QJsonObject{{"resources", QJsonArray{}}, {"shared", QJsonArray{}}, {"machines", machines}}).toJson();
            return true;
        }
        const QString prefix = "/projects/pj/registry-logins/";
        if (!r.path.startsWith(prefix))
            return false;
        // (the path as it came: one segment, decoded once, as the server's router does)
        if (r.path.mid(prefix.size()).contains('/'))
            return false;
        const QString name = QUrl::fromPercentEncoding(r.path.mid(prefix.size()).toUtf8());
        if (r.method == "DELETE" && refuseRemove) {
            status = 500;
            body = R"({"error":"the store is read-only"})";
            return true;
        }
        if (r.method == "PUT" && (name == "nope" || name.contains('/'))) {
            status = 400;
            body = QJsonDocument(QJsonObject{{"error", name + " is not a registry host"}}).toJson();
            return true;
        }
        QJsonArray kept;
        for (const QJsonValue &l : std::as_const(logins))
            if (l.toObject().value("host").toString() != name)
                kept.append(l);
        if (r.method == "PUT") {
            const QJsonObject added{{"host", name}, {"username", r.body.value("username").toString().trimmed()}};
            kept.append(added);
            body = QJsonDocument(added).toJson();
        } else if (r.method == "DELETE") {
            body = R"({"ok":true})";
        } else {
            return false;
        }
        logins = kept;
        return true;
    };
    QmlHarness h(1000, 880, host.url());
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_projectId = "pj";
    h.backend.loadProject();
    QTRY_COMPARE(h.backend.m_project.value("name").toString(), QString("demo"));
    QVERIFY(!h.backend.m_project.contains("registry_logins")); // (an older server: absent, not empty)
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    pd->setProperty("section", "environment");
    QTest::qWait(200);
    auto *sec = qobject_cast<QQuickItem *>(pd->findChild<QObject *>("registryLogins"));
    QVERIFY(sec);
    QVERIFY(!sec->isVisible());
    QVERIFY(!h.texts().contains("Registry logins"));
    QCOMPARE(host.count("GET", "/projects/pj/resources"), 0);

    // a server with them: the section shows the login, and the machines that can't use it
    mode = 1;
    h.backend.reloadProject();
    QTRY_VERIFY(sec->isVisible());
    QCOMPARE(h.backend.m_project.value("registry_logins").toList().size(), 1);
    auto shown = [&](const char *name) { QList<QQuickItem *> out; for (QQuickItem *i : itemsNamed(h.view.contentItem(), name)) if (i->isVisible()) out << i; return out; };
    QCOMPARE(shown("registryLogin").size(), 1);
    QVERIFY2(h.texts().contains("gcr.io · _json_key"), qPrintable(h.texts()));
    QTRY_COMPARE(shown("registryOlderMachine").size(), 2);
    const QString older = h.texts();
    QVERIFY2(older.contains("gmktec runs an older Switchboard: update this machine to cache this project's private images there."), qPrintable(older));
    QVERIFY(older.contains("old-nuc runs an older Switchboard")); // (no registry_logins said: an older agent)
    QVERIFY(!older.contains("box runs") && !older.contains("laptop runs") && !older.contains("pi runs"));
    QVERIFY(older.contains("Use read-only credentials"));
    QVERIFY(shown("registryLearn").size() == 1);
    QVERIFY(sec->property("docs").toString().endsWith("docker-for-agents.md#registry-logins"));
    // the password is never filled in: the server sends none, and the field starts empty
    QObject *hostField = sec->findChild<QObject *>("registryHost");
    QObject *userField = sec->findChild<QObject *>("registryUser");
    QObject *password = sec->findChild<QObject *>("registryPassword");
    QVERIFY(hostField && userField && password);
    QCOMPARE(hostField->property("text").toString(), QString());
    QCOMPARE(userField->property("text").toString(), QString());
    QCOMPARE(password->property("text").toString(), QString());
    h.shot("registry-logins");

    // a project event keeps them until the project is read again
    h.backend.handleEvent({{"id", 0}, {"type", "project"}, {"payload", QVariantMap{{"id", "pj"}, {"name", "demo"}}}});
    QCOMPARE(h.backend.m_project.value("registry_logins").toList().size(), 1);
    QVERIFY(sec->isVisible());
    // ... and the same logins are the same rows: a Remove that waits for its second click still does
    {
        QPointer<QQuickItem> armed = shown("registryLoginRemove").value(0);
        QVERIFY(armed);
        QMetaObject::invokeMethod(armed, "clicked");
        QVERIFY(armed->property("armed").toBool());
        h.backend.handleEvent({{"id", 0}, {"type", "project"}, {"payload", QVariantMap{{"id", "pj"}, {"name", "demo"}}}});
        h.backend.reloadProject();
        QTest::qWait(200);
        QVERIFY(armed);
        QVERIFY(armed->property("armed").toBool());
        armed->setProperty("armed", false);
        QCOMPARE(host.count("DELETE", "/projects/pj/registry-logins/gcr.io"), 0);
    }
    // a machine changed (updated, say): the machines are read again
    {
        const int reads = host.count("GET", "/projects/pj/resources");
        emit h.backend.machinesChanged();
        QTRY_VERIFY(host.count("GET", "/projects/pj/resources") > reads);
        QCOMPARE(shown("registryOlderMachine").size(), 2);
    }

    // the server refuses one: its words, the fields kept to correct
    hostField->setProperty("text", "nope");
    userField->setProperty("text", "me");
    password->setProperty("text", "secret");
    h.eval(sec, "add()");
    QTRY_COMPARE(pd->property("err").toString(), QString("nope is not a registry host"));
    QCOMPARE(hostField->property("text").toString(), QString("nope"));
    QCOMPARE(password->property("text").toString(), QString("secret"));
    QCOMPARE(shown("registryLogin").size(), 1);

    // nothing to send: a password of one line break alone
    auto *addButton = qobject_cast<QQuickItem *>(sec->findChild<QObject *>("registryAdd"));
    QVERIFY(addButton && addButton->isEnabled());
    password->setProperty("text", "\n");
    QVERIFY(!addButton->isEnabled());
    h.eval(sec, "add()");
    QTest::qWait(100);
    QCOMPARE(host.count("PUT", "/projects/pj/registry-logins/nope"), 1);

    // added: the multi-line key sent whole (but the line break it ends with), the username
    // without the spaces around it, the fields cleared, the list read again
    const QString key = "{\n  \"type\": \"service_account\",\n  \"private_key\": \"-----BEGIN PRIVATE KEY-----\\nabc\\n\"\n}\n";
    hostField->setProperty("text", " ghcr.io ");
    userField->setProperty("text", " octo ");
    password->setProperty("text", key);
    const int reads = host.count("GET", "/projects/pj");
    h.eval(sec, "add()");
    QTRY_COMPARE(host.count("PUT", "/projects/pj/registry-logins/ghcr.io"), 1);
    QJsonObject sent;
    for (const auto &r : host.changes())
        if (r.method == "PUT" && r.path == "/projects/pj/registry-logins/ghcr.io")
            sent = r.body;
    QCOMPARE(sent.value("username").toString(), QString("octo"));
    QVERIFY(key.endsWith("\"\n}\n"));
    QCOMPARE(sent.value("password").toString(), key.chopped(1)); // (its own line breaks kept, the last one not)
    QTRY_COMPARE(shown("registryLogin").size(), 2);
    QVERIFY(host.count("GET", "/projects/pj") > reads);
    QVERIFY(h.texts().contains("ghcr.io · octo"));
    QCOMPARE(pd->property("err").toString(), QString());
    QCOMPARE(hostField->property("text").toString(), QString());
    QCOMPARE(userField->property("text").toString(), QString());
    QCOMPARE(password->property("text").toString(), QString());

    // a host with a port: one path segment, its colon encoded once (never %253A), for the add
    // and for the remove; a token pasted with its line break (\r\n too) is sent without it
    {
        auto raw = [&](const QString &method) {
            QStringList out;
            for (const auto &r : host.changes())
                if (r.method == method && r.path.startsWith("/projects/pj/registry-logins/localhost"))
                    out << r.path;
            return out;
        };
        hostField->setProperty("text", "localhost:5000");
        userField->setProperty("text", "ci");
        password->setProperty("text", "tok_123\r\n");
        h.eval(sec, "add()");
        QTRY_COMPARE(shown("registryLogin").size(), 3);
        QVERIFY2(h.texts().contains("localhost:5000 · ci"), qPrintable(h.texts()));
        QCOMPARE(raw("PUT").size(), 1);
        const QString put = raw("PUT").value(0);
        QVERIFY2(!put.contains("%25") && !put.mid(1).contains("//"), qPrintable(put));
        QCOMPARE(QUrl::fromPercentEncoding(put.toUtf8()), QString("/projects/pj/registry-logins/localhost:5000"));
        for (const auto &r : host.changes())
            if (r.method == "PUT" && r.path == put)
                QCOMPARE(r.body.value("password").toString(), QString("tok_123"));
        h.eval(sec, "remove(\"localhost:5000\")");
        QTRY_COMPARE(shown("registryLogin").size(), 2);
        QCOMPARE(raw("DELETE").size(), 1);
        const QString del = raw("DELETE").value(0);
        QVERIFY2(!del.contains("%25"), qPrintable(del));
        QCOMPARE(QUrl::fromPercentEncoding(del.toUtf8()), QString("/projects/pj/registry-logins/localhost:5000"));
        // a name with a slash in it stays one segment (the server refuses it, in its own words)
        hostField->setProperty("text", "ghcr.io/acme");
        userField->setProperty("text", "ci");
        password->setProperty("text", "tok");
        const int before = host.changes().size();
        h.eval(sec, "add()");
        QTRY_COMPARE(host.changes().size(), before + 1);
        QCOMPARE(host.changes().last().path, QString("/projects/pj/registry-logins/ghcr.io%2Facme"));
        QTRY_VERIFY(!sec->property("busy").toBool());
        QVERIFY(!pd->property("err").toString().isEmpty());
        h.eval(sec, "reset()");
        pd->setProperty("err", "");
    }

    // removed on the second click, not the first
    QList<QQuickItem *> removes = shown("registryLoginRemove");
    QCOMPARE(removes.size(), 2);
    QMetaObject::invokeMethod(removes[0], "clicked");
    QVERIFY(removes[0]->property("armed").toBool());
    QTest::qWait(100);
    QCOMPARE(host.count("DELETE", "/projects/pj/registry-logins/gcr.io"), 0);
    QTest::qWait(500);
    QMetaObject::invokeMethod(removes[0], "clicked");
    QTRY_COMPARE(host.count("DELETE", "/projects/pj/registry-logins/gcr.io"), 1);
    QTRY_COMPARE(shown("registryLogin").size(), 1);
    QVERIFY(h.texts().contains("ghcr.io · octo"));
    QVERIFY(!h.texts().contains("gcr.io · _json_key"));

    // a remove the server refuses: its words, and the login stays
    refuseRemove = true;
    h.eval(sec, "remove(\"ghcr.io\")");
    QTRY_COMPARE(pd->property("err").toString(), QString("the store is read-only"));
    refuseRemove = false;
    QTest::qWait(100);
    QCOMPARE(shown("registryLogin").size(), 1);
    pd->setProperty("err", "");

    // Tab leaves the password field: no tab is typed into it
    {
        QQuickItem *edit = nullptr;
        for (QQuickItem *i : password->findChildren<QQuickItem *>())
            if (i->inherits("QQuickTextEdit"))
                edit = i;
        QVERIFY(edit);
        edit->forceActiveFocus();
        QTRY_VERIFY(edit->hasActiveFocus());
        QTest::keyClick(&h.view, Qt::Key_Tab);
        QTRY_VERIFY(!edit->hasActiveFocus());
        QCOMPARE(password->property("text").toString(), QString());
        edit->forceActiveFocus();
        QTRY_VERIFY(edit->hasActiveFocus());
        QTest::keyClick(&h.view, Qt::Key_Backtab, Qt::ShiftModifier);
        QTRY_VERIFY(!edit->hasActiveFocus());
        QCOMPARE(password->property("text").toString(), QString());
    }

    // an answer that comes late. While an add is on its way a second one isn't sent; the
    // dialog is closed and opened again meanwhile: the refusal is a toast, not an error in the
    // form that is open now, and what was typed there since stays
    {
        QSignalSpy toasts(&h.backend, &Backend::toast);
        host.delayMs = 400;
        const int refused = host.count("PUT", "/projects/pj/registry-logins/nope");
        hostField->setProperty("text", "nope");
        userField->setProperty("text", "me");
        password->setProperty("text", "secret");
        h.eval(sec, "add()");
        QVERIFY(sec->property("busy").toBool());
        h.eval(sec, "add()");
        QMetaObject::invokeMethod(pd, "close");
        QTRY_COMPARE(password->property("text").toString(), QString());
        QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
        pd->setProperty("section", "environment");
        hostField->setProperty("text", "quay.io");
        QVERIFY(!sec->property("busy").toBool()); // (the earlier form's add doesn't hold this one)
        QTRY_COMPARE(toasts.size(), 1);
        QCOMPARE(host.count("PUT", "/projects/pj/registry-logins/nope"), refused + 1);
        QCOMPARE(pd->property("err").toString(), QString());
        QCOMPARE(toasts.value(0).value(0).toString(), QString("nope is not a registry host"));
        QCOMPARE(hostField->property("text").toString(), QString("quay.io"));
        // ... one that is stored after the form opened again: listed, and the typing kept
        userField->setProperty("text", "bot");
        password->setProperty("text", "pw");
        h.eval(sec, "add()");
        QMetaObject::invokeMethod(pd, "close");
        QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
        pd->setProperty("section", "environment");
        hostField->setProperty("text", "next.io");
        password->setProperty("text", "typed since");
        QTRY_COMPARE(shown("registryLogin").size(), 2);
        QVERIFY(h.texts().contains("quay.io · bot"));
        QVERIFY(!sec->property("busy").toBool());
        QCOMPARE(hostField->property("text").toString(), QString("next.io"));
        QCOMPARE(password->property("text").toString(), QString("typed since"));
        // ... and one for a project that isn't the open one any more: nothing typed is left
        // from the other project, its machines' lines are gone, the other project's form is
        // free at once, and the refusal is a toast there too (never lost)
        hostField->setProperty("text", "nope");
        userField->setProperty("text", "me");
        h.eval(sec, "add()");
        QVERIFY(sec->property("busy").toBool());
        const QVariantMap was = h.backend.m_project;
        h.backend.m_projectId = "other";
        h.backend.m_project = QVariantMap{{"id", "other"}, {"name", "other"}, {"registry_logins", QVariantList{}}};
        emit h.backend.projectChanged();
        QCOMPARE(password->property("text").toString(), QString());
        QCOMPARE(hostField->property("text").toString(), QString());
        QCOMPARE(shown("registryOlderMachine").size(), 0);
        QVERIFY(!sec->property("busy").toBool());
        QTRY_COMPARE(toasts.size(), 2);
        QCOMPARE(toasts.value(1).value(0).toString(), QString("nope is not a registry host"));
        QCOMPARE(pd->property("err").toString(), QString());
        host.delayMs = 0;
        h.backend.m_projectId = "pj";
        h.backend.m_project = was;
        emit h.backend.projectChanged();
        QTRY_COMPARE(shown("registryLogin").size(), 2);
        QTRY_COMPARE(shown("registryOlderMachine").size(), 2);
        h.eval(sec, "remove(\"quay.io\")");
        QTRY_COMPARE(shown("registryLogin").size(), 1);
    }

    // closed and opened again: nothing typed stays
    password->setProperty("text", "typed");
    QMetaObject::invokeMethod(pd, "close");
    QTRY_COMPARE(password->property("text").toString(), QString());
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QCOMPARE(password->property("text").toString(), QString());
    pd->setProperty("section", "environment");
    QTest::qWait(100);

    // no logins: no machine line
    logins = QJsonArray{};
    h.backend.reloadProject();
    QTRY_COMPARE(shown("registryLogin").size(), 0);
    QTRY_COMPARE(shown("registryOlderMachine").size(), 0);
    QVERIFY(sec->isVisible()); // (still offered: the server has them)

    // null reads as none, and the section still shows
    mode = 2;
    h.backend.reloadProject();
    QTest::qWait(300);
    QVERIFY(h.backend.m_project.contains("registry_logins"));
    QVERIFY(h.backend.m_project.value("registry_logins").toList().isEmpty());
    QVERIFY(sec->isVisible());

    // a new project's form: none (they're stored on a project that exists)
    QMetaObject::invokeMethod(pd, "close");
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, false));
    pd->setProperty("section", "environment");
    QTest::qWait(100);
    QVERIFY(!sec->isVisible());
    QMetaObject::invokeMethod(pd, "close");
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused"))
            bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// The plain-URL form: it adds the address and stays open (fields clear, picker doesn't),
// and a duplicate is a no-op that keeps the fields.
void SwitchboardTests::repoPickerUrlForm() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/connections") {
            body = R"([{"id":"cn_1","kind":"github","name":"Work","account":"acme","ready":true}])";
            return true;
        }
        if (r.path == "/presets" || r.path == "/settings/advisor") { body = "{}"; return true; }
        if (r.path == "/connections/cn_1/repos") { body = "[]"; return true; }
        return false;
    };
    MockGitHost &mhost = host;
    QmlHarness h(1000, 880, mhost.url());
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_projectId = "pj";
    h.backend.m_project = {
        {"id", "pj"}, {"name", "demo"},
        {"repos", QVariantList{QVariantMap{{"name", "already"}, {"url", "https://example.com/already.git"}, {"conn", "cn_1"}}}},
    };
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine()); // (the requests' callbacks run in it)
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QTest::qWait(50);
    QObject *picker = pd->findChild<QObject *>("repoPicker");
    QVERIFY(picker);
    QMetaObject::invokeMethod(picker, "open");
    // wait for the connections, then switch to the plain-URL form
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "backend.connections.length").toInt(), 1, 5000);
    picker->setProperty("source", QString(""));
    QTest::qWait(50);
    QObject *urlField = h.find("urlField");
    QObject *nameField = h.find("nameField");
    QVERIFY(urlField);
    QVERIFY(nameField);
    urlField->setProperty("text", QString("https://github.com/o/app.git"));
    QTest::qWait(20);
    QObject *addBtn = h.find("urlAdd");
    QVERIFY(addBtn);
    h.click(qobject_cast<QQuickItem *>(addBtn));
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(pd, "repoRows.count").toInt(), 2, 5000);
    QCOMPARE(h.eval(pd, "repoRows.get(1).url").toString(), QString("https://github.com/o/app.git"));
    QCOMPARE(h.eval(pd, "repoRows.get(1).rname").toString(), QString("app")); // (name from the URL)
    // the form cleared and the picker stayed open
    QCOMPARE(h.eval(picker, "urlField.text").toString(), QString(""));
    QCOMPARE(picker->property("opened").toBool(), true);
    h.shot("repo-picker-url");
    // a duplicate is a no-op: the fields survive, the form does not change
    urlField->setProperty("text", QString("https://github.com/o/app.git"));
    QTest::qWait(20);
    h.click(qobject_cast<QQuickItem *>(addBtn));
    QCOMPARE(h.eval(pd, "repoRows.count").toInt(), 2);
    QCOMPARE(h.eval(picker, "urlField.text").toString(), QString("https://github.com/o/app.git"));
    // the duplicate hint shows while the typed URL is already in the project
    QObject *hint = h.find("duplicateHint");
    QCOMPARE(hint->property("visible").toBool(), true);
    h.shot("repo-picker-duplicate");
    // Enter in the field adds too, and an address ending in "/" is named by its last part
    urlField->setProperty("text", QString("https://github.com/o/r/"));
    h.click(qobject_cast<QQuickItem *>(urlField));
    QTRY_VERIFY(urlField->property("activeFocus").toBool());
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(pd, "repoRows.count").toInt(), 3, 5000);
    QCOMPARE(h.eval(pd, "repoRows.get(2).url").toString(), QString("https://github.com/o/r/"));
    QCOMPARE(h.eval(pd, "repoRows.get(2).rname").toString(), QString("r"));
    QCOMPARE(urlField->property("text").toString(), QString());
    // the names other addresses give
    QCOMPARE(h.eval(picker, "nameFromUrl('git@github.com:o/r.git')").toString(), QString("r"));
    QCOMPARE(h.eval(picker, "nameFromUrl('https://git.example.com/')").toString(), QString("git.example.com"));
    // the form starts empty on the next open
    urlField->setProperty("text", QString("https://github.com/o/left-over"));
    nameField->setProperty("text", QString("left over"));
    QMetaObject::invokeMethod(picker, "close");
    QTRY_VERIFY(!picker->property("visible").toBool());
    QMetaObject::invokeMethod(picker, "open");
    QTRY_VERIFY(picker->property("opened").toBool());
    QCOMPARE(urlField->property("text").toString(), QString());
    QCOMPARE(nameField->property("text").toString(), QString());
    QMetaObject::invokeMethod(picker, "close");
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// The floating corner close of the picker: the hover wash and the icon color are its only
// feedback (no tooltip), so they are what this checks — a test that only clicks the X passes
// whether or not anything lights up under the cursor. The wash covers the whole 40px hit area
// (the corner's outer ring included), leaving clears it, and the X closes the picker.
void SwitchboardTests::repoPickerCornerCloseHover() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/connections") {
            body = R"([{"id":"cn_1","kind":"github","name":"Work","account":"acme","ready":true}])";
            return true;
        }
        if (r.path == "/presets" || r.path == "/settings/advisor") { body = "{}"; return true; }
        if (r.path == "/connections/cn_1/repos") {
            const QString q = QUrlQuery(r.query).queryItemValue("q").toLower();
            QJsonArray list;
            for (const QString &repo : {QString("one"), QString("one-two"), QString("two")}) {
                const QString full = "o/" + repo;
                if (q.isEmpty() || full.toLower().contains(q))
                    list.append(QJsonObject{{"name", repo}, {"full_name", full}, {"private", false}, {"url", QString("https://example.com/%1.git").arg(repo)}});
            }
            body = QJsonDocument(list).toJson();
            return true;
        }
        return false;
    };
    MockGitHost &mhost = host;
    QmlHarness h(1000, 880, mhost.url());
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_projectId = "pj";
    h.backend.m_project = {
        {"id", "pj"}, {"name", "demo"},
        {"repos", QVariantList{QVariantMap{{"name", "already"}, {"url", "https://example.com/already.git"}, {"conn", "cn_1"}}}},
    };
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QTest::qWait(50);
    QObject *picker = pd->findChild<QObject *>("repoPicker");
    QVERIFY(picker);
    QMetaObject::invokeMethod(picker, "open");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 3, 5000);
    // the filter stays and a repo is added: the check and the filter are in the picture
    QObject *search = h.find("repoSearch");
    QVERIFY(search);
    h.click(qobject_cast<QQuickItem *>(search));
    h.type("one");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 2, 5000);
    QList<QQuickItem *> rows = itemsNamed(h.view.contentItem(), "repoRow");
    QVERIFY(rows.size() >= 2);
    h.click(rows.first()); // o/one
    QTRY_VERIFY_WITH_TIMEOUT(h.eval(picker, "addedUrls.indexOf('https://example.com/one') >= 0").toBool(), 5000);
    // the corner close: its state, its wash and its icon are the only feedback it has
    QList<QQuickItem *> closeBtns = itemsNamed(h.view.contentItem(), "pickerClose");
    QVERIFY(!closeBtns.isEmpty());
    QQuickItem *btn = closeBtns.first();
    QVERIFY2(btn->property("closeHovered").isValid(),
             "pickerClose has no hover state to check: this cannot tell a lit button from a dead one");
    QList<QQuickItem *> washes = itemsNamed(btn, "pickerCloseWash");
    QVERIFY(!washes.isEmpty());
    QQuickItem *wash = washes.first();
    QList<QQuickItem *> icons = itemsNamed(btn, "pickerCloseIcon");
    QVERIFY(!icons.isEmpty());
    QQuickItem *icon = icons.first();
    const auto washAlpha = [wash] { return wash->property("color").value<QColor>().alpha(); };
    const auto iconColor = [icon] { return icon->property("color").value<QColor>().name(); };
    QCOMPARE(btn->property("closeHovered").toBool(), false);
    QCOMPARE(wash->width(), btn->width()); // (the feedback covers the whole hit area)
    QCOMPARE(wash->height(), btn->height());
    QCOMPARE(washAlpha(), 0);
    QCOMPARE(iconColor(), QColor(h.theme.foreground()).name()); // (Ui.text, not Ui.muted)
    h.shot("picker-close-rest");
    // hovering lights it up: the state, the wash and the icon together
    const QPoint at = btn->mapToScene(QPointF(btn->width() / 2, btn->height() / 2)).toPoint();
    QTest::mouseMove(&h.view, at);
    QTRY_VERIFY_WITH_TIMEOUT(btn->property("closeHovered").toBool(), 2000);
    QTRY_VERIFY_WITH_TIMEOUT(washAlpha() > 0, 2000);
    QCOMPARE(iconColor(), QColor(h.theme.strong()).name());
    h.shot("picker-close-hover");
    // the hit area is a little bigger than the visual: the corner's outer ring is covered
    QTest::mouseMove(&h.view, btn->mapToScene(QPointF(btn->width() - 3, 3)).toPoint());
    QTRY_VERIFY_WITH_TIMEOUT(btn->property("closeHovered").toBool(), 2000);
    h.shot("picker-close-hover-ring");
    // leaving clears it, inside the modal away from the button and out on the overlay
    QTest::mouseMove(&h.view, btn->mapToScene(QPointF(-400, 300)).toPoint());
    QTRY_VERIFY_WITH_TIMEOUT(!btn->property("closeHovered").toBool(), 2000);
    QTRY_VERIFY_WITH_TIMEOUT(washAlpha() == 0, 2000);
    h.shot("picker-close-left");
    QTest::mouseMove(&h.view, QPoint(5, 5));
    QTRY_VERIFY_WITH_TIMEOUT(!btn->property("closeHovered").toBool(), 2000);
    // and the X closes the picker
    QTest::mouseMove(&h.view, at);
    QTRY_VERIFY_WITH_TIMEOUT(btn->property("closeHovered").toBool(), 2000);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, at);
    QCOMPARE(h.eval(picker, "opened").toBool(), false); // (the X closes the picker)
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// The source list on the left scrolls with enough connections, while "Add from URL" stays
// pinned to the bottom of the column after its divider (artboard B): it is visible without
// scrolling, and a tap on it picks the URL form.
void SwitchboardTests::repoPickerSourceListScrolls() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/connections") {
            QJsonArray list;
            for (int i = 0; i < 14; ++i)
                list.append(QJsonObject{{"id", "cn_" + QString::number(i)}, {"kind", "github"}, {"name", "Work " + QString::number(i)},
                                        {"account", "acme"}, {"ready", true}});
            body = QJsonDocument(list).toJson();
            return true;
        }
        if (r.path == "/presets" || r.path == "/settings/advisor") { body = "{}"; return true; }
        if (r.path.endsWith("/repos")) { body = "[]"; return true; }
        return false;
    };
    MockGitHost &mhost = host;
    QmlHarness h(1000, 880, mhost.url());
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_projectId = "pj";
    h.backend.m_project = {{"id", "pj"}, {"name", "demo"}, {"repos", QVariantList{}}};
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QTest::qWait(50);
    QObject *picker = pd->findChild<QObject *>("repoPicker");
    QVERIFY(picker);
    QMetaObject::invokeMethod(picker, "open");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "backend.connections.length").toInt(), 14, 5000);
    QTest::qWait(150); // (the rows have laid out)
    QVERIFY2(h.eval(picker, "accounts.count").toInt() == 14, "the source list did not build its rows");
    // the accounts list overflows: 14 rows of 43px do not fit the column
    QQuickItem *list = nullptr;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), "sourceRow")) {
        auto p = i->parentItem();
        while (p && !p->inherits("QQuickListView")) p = p->parentItem();
        if (p) list = p;
    }
    QVERIFY2(list, "the source rows sit in no ListView");
    QVERIFY2(list->property("contentHeight").toDouble() > list->property("height").toDouble(),
             "the source list should overflow with 14 connections above the fold");
    // the "Add from URL" row is pinned below the list, outside it: visible without scrolling
    QQuickItem *urlRow = nullptr;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), "sourceRow")) {
        auto lbl = i->findChild<QQuickItem *>("connLabel");
        if (lbl && lbl->property("text").toString() == "Add from URL") urlRow = i;
    }
    QVERIFY2(urlRow, "no 'Add from URL' row");
    QVERIFY2(urlRow->isVisible(), "the 'Add from URL' row should be pinned at the bottom, visible without scrolling");
    bool urlRowInList = false;
    for (QQuickItem *p = urlRow->parentItem(); p; p = p->parentItem())
        urlRowInList = urlRowInList || p->inherits("QQuickListView");
    QVERIFY2(!urlRowInList, "the 'Add from URL' row should sit outside the scrolling list");
    h.shot("picker-source-pinned");
    // and its tap picks the URL form
    const QPoint at = urlRow->mapToScene(QPointF(urlRow->width() / 2, urlRow->height() / 2)).toPoint();
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, at);
    QTest::qWait(150);
    QCOMPARE(h.eval(picker, "sourceChosen").toBool(), true);
    QCOMPARE(h.eval(picker, "source").toString(), QString(""));
    // the right column is the URL form: its field shows, the search doesn't
    QObject *urlField = h.find("urlField");
    QObject *searchField = h.find("repoSearch");
    QVERIFY(urlField && searchField);
    QTRY_VERIFY(urlField->property("visible").toBool());
    QVERIFY(!searchField->property("visible").toBool());
    QMetaObject::invokeMethod(picker, "close");
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// The keyboard flow (artboard B): the search is focused on open, ↓/↑ move through the
// rows, Enter adds the highlighted one.
void SwitchboardTests::repoPickerKeyboard() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/connections") {
            body = R"([{"id":"cn_1","kind":"github","name":"Work","account":"acme","ready":true}])";
            return true;
        }
        if (r.path == "/presets" || r.path == "/settings/advisor") { body = "{}"; return true; }
        if (r.path == "/connections/cn_1/repos") {
            const QString q = QUrlQuery(r.query).queryItemValue("q").toLower();
            QJsonArray list;
            for (const QString &repo : {QString("one"), QString("one-two"), QString("two")}) {
                const QString full = "o/" + repo;
                if (q.isEmpty() || full.toLower().contains(q))
                    list.append(QJsonObject{{"name", repo}, {"full_name", full}, {"private", false}, {"url", QString("https://example.com/%1.git").arg(repo)}});
            }
            body = QJsonDocument(list).toJson();
            return true;
        }
        return false;
    };
    MockGitHost &mhost = host;
    QmlHarness h(1000, 880, mhost.url());
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_projectId = "pj";
    h.backend.m_project = {{"id", "pj"}, {"name", "demo"}, {"repos", QVariantList{}}};
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QTest::qWait(50);
    QObject *picker = pd->findChild<QObject *>("repoPicker");
    QVERIFY(picker);
    QMetaObject::invokeMethod(picker, "open");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 3, 5000);
    // nothing is tinted before the first arrow key: a model reset parks the list's
    // currentIndex on 0, and that must not read as a selection
    for (QQuickItem *r : itemsNamed(h.view.contentItem(), "repoRow"))
        if (r->isVisible())
            QVERIFY2(!h.eval(r, "keyboardRow").toBool() && h.eval(r, "color").toString() == QLatin1String("#00000000"),
                     "a repository row is tinted with no cursor");
    // the search is focused on open: typing filters right away
    QQuickItem *search = qobject_cast<QQuickItem *>(h.find("repoSearch"));
    QVERIFY(search);
    QVERIFY2(search->property("activeFocus").toBool(), "the picker's search is not focused on open");
    h.type("one");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 2, 5000);
    // nothing is highlighted before the first arrow key
    QCOMPARE(h.eval(picker, "cursor").toInt(), -1);
    // ↓ highlights the first row (the search keeps focus), Enter adds it
    QTest::keyClick(&h.view, Qt::Key_Down);
    QTest::qWait(100);
    QCOMPARE(h.eval(picker, "cursor").toInt(), 0);
    QVERIFY2(h.eval(picker, "list.currentIndex").toInt() == 0, "the list did not follow the cursor");
    QCOMPARE(search->property("activeFocus").toBool(), true); // (the search keeps focus)
    h.shot("picker-keyboard-highlight");
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(pd, "repoRows.count").toInt(), 1, 5000);
    QCOMPARE(h.eval(pd, "repoRows.get(0).url").toString(), QString("https://example.com/one.git"));
    QCOMPARE(picker->property("opened").toBool(), true); // (the picker stays open)
    // the row now carries the green check; Enter on it again removes it
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 2, 5000);
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(pd, "repoRows.count").toInt(), 0, 5000);
    QCOMPARE(h.eval(picker, "cursor").toInt(), 0); // (the highlight stays on the row)
    // a filter replaces the list: the highlight must not survive at its stale index
    h.type("x");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 0, 5000);
    QCOMPARE(h.eval(picker, "cursor").toInt(), -1);
    QMetaObject::invokeMethod(picker, "close");
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// The picker's other states and its requests (on the keyboard test's setup): the counts
// cost no extra requests (the shown connection's comes from its own list, the others are
// asked once, a reload of the same connections asks nothing and keeps the rows), a
// connection to reconnect shows dimmed and can't be picked, ↑ from no cursor goes to the
// last row, Enter while a query waits does nothing, a late answer to an older query is
// dropped, an error shows, the keyboard follows the source, and Esc closes the picker only.
void SwitchboardTests::repoPickerStates() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        host.getDelayMs = 0;
        if (r.path == "/connections") {
            body = R"([{"id":"cn_1","kind":"github","name":"Work","account":"acme","ready":true},{"id":"cn_2","kind":"github","name":"Personal","account":"me","ready":true},{"id":"cn_3","kind":"github","name":"Old","account":"old","auth":"pat","ready":false,"expiry":"expired"}])";
            return true;
        }
        if (r.path == "/presets" || r.path == "/settings/advisor") { body = "{}"; return true; }
        if (r.path == "/connections/cn_2/repos") {
            body = R"([{"name":"scratch","full_name":"me/scratch","url":"https://example.com/scratch.git"},{"name":"dotfiles","full_name":"me/dotfiles","url":"https://example.com/dotfiles.git"}])";
            return true;
        }
        if (r.path == "/connections/cn_1/repos") {
            const QString q = QUrlQuery(r.query).queryItemValue("q").toLower();
            if (q == "boom") { // the host refuses: the picker says why
                status = 400;
                body = R"({"error":"GitHub refused the token"})";
                return true;
            }
            if (q == "slow") // answered after a newer query's list
                host.getDelayMs = 600;
            QJsonArray list;
            for (const QString &repo : {QString("one"), QString("one-two"), QString("two")}) {
                const QString full = "o/" + repo;
                if (q.isEmpty() || full.toLower().contains(q))
                    list.append(QJsonObject{{"name", repo}, {"full_name", full}, {"private", false}, {"url", QString("https://example.com/%1.git").arg(repo)}});
            }
            body = QJsonDocument(list).toJson();
            return true;
        }
        return false;
    };
    MockGitHost &mhost = host;
    QmlHarness h(1000, 880, mhost.url());
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_projectId = "pj";
    h.backend.m_project = {{"id", "pj"}, {"name", "demo"}, {"repos", QVariantList{}}};
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QTest::qWait(50);
    QObject *picker = pd->findChild<QObject *>("repoPicker");
    QVERIFY(picker);
    auto sourceRow = [&](const QString &label) -> QQuickItem * {
        for (QQuickItem *i : itemsNamed(h.view.contentItem(), "sourceRow")) {
            auto lbl = i->findChild<QQuickItem *>("connLabel");
            if (lbl && lbl->property("text").toString() == label)
                return i;
        }
        return nullptr;
    };
    const QString list1 = "/connections/cn_1/repos", list2 = "/connections/cn_2/repos", list3 = "/connections/cn_3/repos";
    QMetaObject::invokeMethod(picker, "open");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 3, 5000);
    QCOMPARE(h.eval(picker, "source").toString(), QString("cn_1"));

    // the counts: the shown connection's from its list, the other asked once, the expired one never
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repoCounts['cn_2']").toInt(), 2, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repoCounts['cn_1']").toInt(), 3, 5000);
    QTest::qWait(300); // (nothing else on its way)
    QCOMPARE(host.count("GET", list1), 1);
    QCOMPARE(host.count("GET", list2), 1);
    QCOMPARE(host.count("GET", list3), 0);
    // a connection event reloads the same connections: no request, and the rows stay
    QPointer<QQuickItem> workRow = sourceRow("Work");
    QVERIFY(workRow);
    const int connGets = host.count("GET", "/connections");
    QMetaObject::invokeMethod(&h.backend, "loadConnections");
    QTRY_VERIFY_WITH_TIMEOUT(host.count("GET", "/connections") > connGets, 5000);
    QTest::qWait(300);
    QVERIFY2(workRow, "a reload of the same connections rebuilt the source rows");
    QCOMPARE(host.count("GET", list1), 1);
    QCOMPARE(host.count("GET", list2), 1);
    QCOMPARE(h.eval(picker, "repos.length").toInt(), 3);

    // ↑ from no cursor lands on the last row
    QQuickItem *search = qobject_cast<QQuickItem *>(h.find("repoSearch"));
    QVERIFY(search);
    QTRY_VERIFY(search->property("activeFocus").toBool());
    QCOMPARE(h.eval(picker, "cursor").toInt(), -1);
    QTest::keyClick(&h.view, Qt::Key_Up);
    QTRY_COMPARE(h.eval(picker, "cursor").toInt(), 2);
    // typing drops the cursor; ↓ then lands on the old list, and Enter before the new list
    // comes adds nothing
    QTest::keyClick(&h.view, 't'); // (not h.type: its pause while filmed outlasts the 300 ms wait)
    QTRY_COMPARE(h.eval(picker, "cursor").toInt(), -1);
    QTest::keyClick(&h.view, Qt::Key_Down);
    QTRY_COMPARE(h.eval(picker, "cursor").toInt(), 0);
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 2, 5000); // (o/one-two, o/two)
    QTest::qWait(50);
    QCOMPARE(h.eval(pd, "repoRows.count").toInt(), 0);

    // a late answer to an older query is dropped
    const int before = host.count("GET", list1);
    h.eval(picker, "search.text = 'slow'; load()");
    QTRY_VERIFY_WITH_TIMEOUT(host.count("GET", list1) > before, 5000); // (its answer is held back)
    h.eval(picker, "search.text = 'one-'; load()");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 1, 5000);
    QTest::qWait(900); // (the older answer has come by now)
    QCOMPARE(h.eval(picker, "repos.length").toInt(), 1);
    QCOMPARE(h.eval(picker, "loading").toBool(), false);

    // an error shows instead of the list
    h.eval(picker, "search.text = 'boom'; load()");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "err").toString(), QString("GitHub refused the token"), 5000);
    QCOMPARE(h.eval(picker, "repos.length").toInt(), 0);
    QVERIFY2(h.texts().contains("GitHub refused the token"), "the error isn't shown");
    h.shot("picker-error");

    // the expired connection: listed, dimmed with its red light and where to reconnect it,
    // and a tap doesn't pick it
    QQuickItem *old = sourceRow("Old");
    QVERIFY2(old && old->isVisible(), "the expired connection is not in the source list");
    QCOMPARE(old->property("usable").toBool(), false);
    QVERIFY(old->opacity() < 1);
    QCOMPARE(old->property("lamp").value<QColor>(), h.eval(old, "Ui.bad").value<QColor>());
    QVERIFY2(h.texts(old).contains("Reconnect it in Settings"), qPrintable(h.texts(old)));
    QCOMPARE(sourceRow("Work")->property("usable").toBool(), true);
    h.shot("picker-expired-source");
    h.click(old);
    QTest::qWait(200);
    QCOMPARE(h.eval(picker, "source").toString(), QString("cn_1"));
    QCOMPARE(host.count("GET", list3), 0);

    // the keyboard follows the source: the URL form's field, then the search again
    QQuickItem *urlField = qobject_cast<QQuickItem *>(h.find("urlField"));
    QVERIFY(urlField);
    h.click(sourceRow("Add from URL"));
    QTRY_VERIFY(urlField->property("activeFocus").toBool());
    QVERIFY(urlField->isVisible());
    QVERIFY(!search->isVisible());
    h.click(sourceRow("Personal"));
    QTRY_COMPARE(h.eval(picker, "source").toString(), QString("cn_2"));
    QTRY_VERIFY(search->property("activeFocus").toBool());
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 2, 5000);
    // a source row picked from the keyboard (Enter on it)
    QQuickItem *urlPill = sourceRow("Add from URL");
    urlPill->forceActiveFocus();
    QTRY_VERIFY(urlPill->hasActiveFocus());
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE(h.eval(picker, "source").toString(), QString(""));
    QTRY_VERIFY(urlField->property("activeFocus").toBool());

    // Esc closes the picker, not the dialog under it
    pressEscapeOnPopup(&h.view, picker);
    QTRY_VERIFY(!picker->property("opened").toBool());
    QVERIFY(pd->property("opened").toBool());
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// Pictures of the redesigned picker with realistic data (SB_SHOTS): a list with a token
// expiring soon, private repositories, one already in the project, the hover +, the keyboard
// highlight, the URL form with a typed duplicate and the no-match state. Clicked through the
// same handlers a user's clicks take.
void SwitchboardTests::repoPickerDesignShots() {
    const QString dir = qEnvironmentVariable("SB_SHOTS");
    if (dir.isEmpty())
        QSKIP("set SB_SHOTS");
    const qint64 soon = QDateTime::currentSecsSinceEpoch() + 3 * 86400;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/connections") {
            body = QJsonDocument(QJsonArray{
                QJsonObject{{"id", "cn_1"}, {"kind", "github"}, {"name", "Work"}, {"account", "acme"}, {"ready", true}},
                QJsonObject{{"id", "cn_2"}, {"kind", "github"}, {"name", "Personal"}, {"account", "me"}, {"ready", true},
                            {"auth", "pat"}, {"expires", soon}, {"expiry", "soon"}},
                QJsonObject{{"id", "cn_3"}, {"kind", "gitlab"}, {"name", ""}, {"account", "rv-senteca"}, {"base_url", "https://gitlab.com"}, {"ready", true}},
            }).toJson();
            return true;
        }
        if (r.path == "/presets" || r.path == "/settings/advisor") { body = "{}"; return true; }
        // the other connections hold a few repositories of their own, so the source rows'
        // counts read like a real account list
        if (r.path == "/connections/cn_2/repos") { body = R"([{"name":"scratch"},{"name":"dotfiles"}])"; return true; }
        if (r.path == "/connections/cn_3/repos") { body = R"([{"name":"widget"},{"name":"docs"},{"name":"infra"}])"; return true; }
        if (r.path == "/connections/cn_1/repos") {
            const QString q = QUrlQuery(r.query).queryItemValue("q").toLower();
            struct R { const char *name; const char *desc; bool priv; };
            const QList<R> all = {
                {"a11y-violation-fixtures", "Fixtures for the accessibility violation rules", true},
                {"accessibility-reporter", "Reports violations to the team channel", true},
                {"accessibility-scanner", "", false},
                {"accessibility-scanner-backend", "The scanner's rule engine and its corpus", false},
                {"accessibility-testing-hub", "", true},
                {"accessibility-utilities", "Small helpers shared by the scanners", false},
                {"accessibility-widget", "The screen-reader widget the scanners drive", false},
            };
            QJsonArray list;
            for (const R &x : all) {
                const QString full = QString("qualibooth/%1").arg(x.name);
                if (q.isEmpty() || full.toLower().contains(q) || QString(x.name).contains(q))
                    list.append(QJsonObject{{"name", x.name}, {"full_name", full}, {"description", x.desc},
                                            {"private", x.priv}, {"url", QString("https://git.example.com/qualibooth/%1.git").arg(x.name)}});
            }
            body = QJsonDocument(list).toJson();
            return true;
        }
        if (r.path.endsWith("/repos")) { body = "[]"; return true; }
        return false;
    };
    MockGitHost &mhost = host;
    QmlHarness h(1000, 880, mhost.url());
    // the realistic dark palette, as the app's own picture harnesses use: without a theme
    // installed the fallback's selection is nearly the raised background, and the hover
    // highlight would be invisible in the pictures
    QTemporaryDir themeDir;
    QDir(themeDir.path()).mkpath("theme");
    QFile colors(themeDir.path() + "/theme/colors.toml");
    QVERIFY(colors.open(QIODevice::WriteOnly));
    colors.write(paletteToml("dark"));
    colors.close();
    const std::unique_ptr<Theme> palette = std::make_unique<Theme>(themeDir.path());
    h.view.rootContext()->setContextProperty("theme", palette.get());
    Markdown md(palette.get());
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_projectId = "pj";
    h.backend.m_project = {
        {"id", "pj"}, {"name", "demo"},
        {"repos", QVariantList{QVariantMap{{"name", "accessibility-widget"}, {"url", "https://git.example.com/qualibooth/accessibility-widget.git"}, {"conn", "cn_1"}}}},
    };
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QTest::qWait(50);
    QObject *picker = pd->findChild<QObject *>("repoPicker");
    QVERIFY(picker);
    QMetaObject::invokeMethod(picker, "open");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 7, 5000);
    QTest::qWait(400); // (the repo counts land and the rows settle)
    // the hover +: the cursor over a row that isn't added yet
    auto rows = [&] { QList<QQuickItem *> out;
        for (QQuickItem *i : itemsNamed(h.view.contentItem(), "repoRow"))
            if (i->isVisible()) out << i;
        return out; };
    QList<QQuickItem *> now = rows();
    QCOMPARE(now.size(), 7);
    const QPoint over = now[2]->mapToScene(QPointF(now[2]->width() / 2, now[2]->height() / 2)).toPoint();
    QTest::mouseMove(&h.view, over);
    QTest::qWait(250);
    h.shot("picker-list");
    // the keyboard highlight: ↓ from the search
    QTest::keyClick(&h.view, Qt::Key_Down);
    QTest::qWait(150);
    QCOMPARE(h.eval(picker, "cursor").toInt(), 0);
    QVERIFY2(h.eval(picker, "list.currentIndex").toInt() == 0, "the list did not follow the cursor");
    h.shot("picker-list-keyboard");
    // the URL form with a typed duplicate of a repository already in the project
    QQuickItem *urlRow = nullptr;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), "sourceRow")) {
        auto lbl = i->findChild<QQuickItem *>("connLabel");
        if (lbl && lbl->property("text").toString() == "Add from URL") urlRow = i;
    }
    QVERIFY(urlRow);
    h.click(urlRow);
    QTest::qWait(200);
    QObject *urlField = h.find("urlField");
    QVERIFY(urlField);
    urlField->setProperty("text", QString("https://git.example.com/qualibooth/accessibility-widget.git"));
    QTest::qWait(100);
    h.shot("picker-url-duplicate");
    // back to the connection, a query that matches nothing
    QQuickItem *firstRow = nullptr;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), "sourceRow")) {
        auto lbl = i->findChild<QQuickItem *>("connLabel");
        if (lbl && lbl->property("text").toString().startsWith("Work")) firstRow = i;
    }
    QVERIFY(firstRow);
    h.click(firstRow);
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 7, 5000);
    h.click(qobject_cast<QQuickItem *>(h.find("repoSearch")));
    h.type("zzz");
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(picker, "repos.length").toInt(), 0, 5000);
    QTest::qWait(200);
    h.shot("picker-no-match");
    QMetaObject::invokeMethod(picker, "close");
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// Settings → Repositories loads without QML warnings, empty (with its guidance) and with
// entries, each with a remove button.
void SwitchboardTests::repoPolicyPaneLoads() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    Theme theme;
    Backend backend("http://127.0.0.1:1");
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
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/RepoPolicy.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(640, 600);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QQuickItem *pane = view.rootObject();
    // every item drawn (a Repeater's delegates are children of its parent item only)
    std::function<void(QQuickItem *, QList<QQuickItem *> &)> walk = [&](QQuickItem *i, QList<QQuickItem *> &out) {
        for (QQuickItem *c : i->childItems())
            if (c->isVisible()) {
                out << c;
                walk(c, out);
            }
    };
    auto items = [&] {
        QList<QQuickItem *> out;
        walk(pane, out);
        return out;
    };
    auto texts = [&] {
        QStringList out;
        for (QQuickItem *i : items())
            if (QString(i->metaObject()->className()).startsWith("QQuickText"))
                out << i->property("text").toString();
        return out.join("\n");
    };
    QTest::qWait(20);
    QVERIFY(texts().contains("Local repository folders"));
    QVERIFY(texts().contains("Where local repositories may live."));
    QVERIFY(texts().contains("Your own git servers, reachable without a connection."));
    QVERIFY(texts().contains("None: projects can't use repositories"));
    pane->setProperty("folders", QStringList{"/home/me/code"});
    pane->setProperty("hosts", QStringList{"git.example.lan", "10.0.0.5"});
    QTest::qWait(20);
    QVERIFY(texts().contains("/home/me/code"));
    QVERIFY(texts().contains("10.0.0.5"));
    QVERIFY(!texts().contains("None: projects can't use repositories"));
    int removes = 0;
    for (QQuickItem *i : items())
        if (i->property("icon").toString() == "x" && i->property("tip").toString() == "Remove")
            ++removes;
    QCOMPARE(removes, 3);
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
}
