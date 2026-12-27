#include "switchboard_tests.h"

// A project's advisor survives the server's default arriving (which changes the list of
// choices): opened as "off" or a model, it is saved as it was unless the user picks another.
// A Claude subscription's model is offered too (it advises as an agent), and the choices
// after it still map to their own models.
void SwitchboardTests::projectAdvisorChoiceSurvives() {
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QmlHarness h(900, 800);
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_providers = {QVariantMap{{"id", "pv"}, {"kind", "openai-compatible"}}, QVariantMap{{"id", "ps"}, {"kind", "claude-subscription"}}};
    h.backend.m_models = {QVariantMap{{"id", "pv/a"}, {"name", "a"}, {"provider_id", "pv"}, {"caps", QVariantMap{}}},
                          QVariantMap{{"id", "ps/sub"}, {"name", "sub"}, {"provider_id", "ps"}, {"caps", QVariantMap{}}},
                          QVariantMap{{"id", "pv/b"}, {"name", "b"}, {"provider_id", "pv"}, {"caps", QVariantMap{}}}};
    QVERIFY2(h.load("import QtQuick\nItem { width: 900; height: 800; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    for (const QString &choice : {QString("off"), QString("pv/b"), QString()}) {
        h.backend.m_project = {{"id", "pj"}, {"name", "demo"}, {"advisor", choice}};
        QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
        pd->setProperty("serverAdvisor", "pv/a"); // (the server's default, arriving after)
        QCoreApplication::processEvents();
        QVariant body;
        QMetaObject::invokeMethod(pd, "body", Q_RETURN_ARG(QVariant, body));
        QCOMPARE(body.toMap().value("advisor").toString(), choice);
        QObject *sel = h.find("advisorSelect");
        QCOMPARE(sel->property("value").toString(), choice);
        QCOMPARE(sel->property("displayText").toString(), choice == "off" ? QString("Off for this project") : choice == "pv/b" ? QString("b") : QString("Server default · a"));
        QCOMPARE(asVariant(sel->property("models")).toList(), h.backend.m_models); // (the subscription's too)
        QMetaObject::invokeMethod(sel, "picked", Q_ARG(QString, "pv/b"));
        QCOMPARE(pd->property("advisorChoice").toString(), QString("pv/b"));
        QMetaObject::invokeMethod(pd, "close");
    }
}

// Project settings is one form across its sections: an edit made in one survives a visit to
// another and reaches body(); the section with it is marked and the form is dirty; a bad
// variables line brings Environment up with the error; a new project has no Automations
// or Danger zone, and opens on General.
void SwitchboardTests::projectDialogSections() {
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QmlHarness h(1100, 800);
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_models = {QVariantMap{{"id", "pv/a"}, {"name", "a"}, {"caps", QVariantMap{}}}};
    h.backend.m_modelsLoaded = true;
    h.backend.m_projectId = "pj";
    h.backend.m_project = {{"id", "pj"}, {"name", "demo"}, {"network", "open"}, {"env", QVariantMap{{"A", "1"}}},
                           {"repos", QVariantList{QVariantMap{{"name", "app"}, {"url", "https://example.com/app.git"}}}}};
    QVERIFY2(h.load("import QtQuick\nItem { width: 1100; height: 800; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    auto body = [&] { QVariant b; QMetaObject::invokeMethod(pd, "body", Q_RETURN_ARG(QVariant, b)); return b.toMap(); };
    auto shown = [&] {
        QStringList keys;
        for (const QVariant &s : pd->property("sections").toList())
            if (s.toMap().contains("key") && s.toMap().value("visible", true).toBool())
                keys << s.toMap().value("key").toString();
        return keys;
    };
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QTest::qWait(50);
    QCOMPARE(pd->property("section").toString(), QString("general"));
    QVERIFY(!pd->property("dirty").toBool());
    QVERIFY(shown().contains("danger") && shown().contains("automations"));
    const QVariantMap before = body();
    QCOMPARE(before.value("name").toString(), QString("demo"));
    QCOMPARE(before.value("repos").toList().size(), 1);
    QCOMPARE(before.value("env").toMap().value("A").toString(), QString("1"));
    // the models change while it's open (one added before): the choice stays, and isn't a change
    h.backend.m_project.insert("default_model", "pv/a");
    QMetaObject::invokeMethod(pd, "close");
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    h.backend.m_models = {QVariantMap{{"id", "pv/z"}, {"name", "z"}, {"caps", QVariantMap{}}}, QVariantMap{{"id", "pv/a"}, {"name", "a"}, {"caps", QVariantMap{}}}};
    h.backend.m_modelsLoaded = true;
    emit h.backend.modelsChanged();
    QTest::qWait(20);
    QCOMPARE(body().value("default_model").toString(), QString("pv/a"));
    QVERIFY(!pd->property("dirty").toBool());
    // an edit on Permissions, then another section: it stays, and only Permissions is marked
    pd->setProperty("section", "permissions");
    pd->setProperty("permission", "ask");
    pd->setProperty("section", "models");
    QTest::qWait(50);
    QCOMPARE(body().value("permission").toString(), QString("ask"));
    QVERIFY(pd->property("dirty").toBool());
    QVariantMap marks = pd->property("marks").toMap();
    QVERIFY(marks.value("permissions").toBool());
    QVERIFY(!marks.value("general").toBool() && !marks.value("network").toBool());
    QVERIFY(h.texts().contains("Unsaved changes"));
    // a variables line that isn't KEY=VALUE: Save shows why, on Environment
    QObject *env = nullptr;
    for (QObject *o : pd->findChildren<QObject *>())
        if (o->property("placeholder").toString() == "NAME=value")
            env = o;
    QVERIFY(env);
    env->setProperty("text", "A=1\nnot a pair");
    QTest::qWait(20);
    QVERIFY(pd->property("marks").toMap().value("environment").toBool());
    QMetaObject::invokeMethod(pd, "save");
    QCOMPARE(pd->property("section").toString(), QString("environment"));
    QVERIFY(pd->property("err").toString().contains("not a pair"));
    QVERIFY(!pd->property("saving").toBool()); // (nothing was sent)
    // the script and variables boxes take a click anywhere in them, not only on the first
    // line; a long variable wraps and the box grows; a long script line scrolls sideways
    QObject *hook = nullptr;
    for (QObject *o : pd->findChildren<QObject *>())
        if (o->property("placeholder").toString().startsWith("# quick steps"))
            hook = o;
    QVERIFY(hook);
    auto inner = [](QObject *area, const char *cls) -> QQuickItem * {
        for (QQuickItem *c : area->findChildren<QQuickItem *>())
            if (c->inherits(cls))
                return c;
        return nullptr;
    };
    QQuickItem *envEdit = inner(env, "QQuickTextEdit"), *hookEdit = inner(hook, "QQuickTextEdit");
    QQuickItem *hookFlick = inner(hook, "QQuickFlickable");
    QVERIFY(envEdit && hookEdit && hookFlick);
    auto clickIn = [&](QObject *area, qreal x, qreal y) {
        auto *it = qobject_cast<QQuickItem *>(area);
        QTest::mouseClick(&h.view, Qt::LeftButton, {}, it->mapToScene(QPointF(x, y)).toPoint());
        QTest::qWait(20);
    };
    auto *envItem = qobject_cast<QQuickItem *>(env), *hookItem = qobject_cast<QQuickItem *>(hook);
    env->setProperty("text", "");
    hook->setProperty("text", "abc\ndef");
    QTest::qWait(50);
    clickIn(env, envItem->width() / 2, envItem->height() - 15); // (inside, well below the one line)
    QVERIFY(envEdit->hasActiveFocus());
    h.shot("env-empty-clicked");
    clickIn(hook, hookItem->width() / 2, hookItem->height() - 4); // (the border margin: to the end)
    QVERIFY(hookEdit->hasActiveFocus());
    QCOMPARE(hookEdit->property("cursorPosition").toInt(), 7);
    clickIn(hook, 4, 17); // (the left margin by line 1: its start, not the end)
    QCOMPARE(hookEdit->property("cursorPosition").toInt(), 0);
    clickIn(env, envItem->width() / 2, envItem->height() / 2);
    QVERIFY(envEdit->hasActiveFocus());
    clickIn(hook, 12, 17); // (on line 1: the cursor goes where you click, not to the end)
    QVERIFY(hookEdit->hasActiveFocus());
    QVERIFY(hookEdit->property("cursorPosition").toInt() < 3);
    env->setProperty("text", "A=1");
    QTest::qWait(20);
    const qreal shortHeight = envItem->implicitHeight();
    env->setProperty("text", "A=1\nNODE_OPTIONS=" + QString("--max-old-space-size=4096 ").repeated(12) + QString("x").repeated(150));
    QTRY_VERIFY(envEdit->property("lineCount").toInt() > 3);
    QVERIFY(envEdit->property("contentWidth").toReal() <= envEdit->width());
    QTRY_VERIFY(envItem->implicitHeight() > shortHeight);
    // scripts stay unwrapped: the line runs on, and the box follows the cursor along it
    hook->setProperty("text", "echo " + QString("x").repeated(300));
    QTest::qWait(20);
    QCOMPARE(hookEdit->property("lineCount").toInt(), 1);
    QVERIFY(hookEdit->width() > hookFlick->width());
    hookEdit->forceActiveFocus();
    hookEdit->setProperty("cursorPosition", hookEdit->property("length"));
    QTRY_VERIFY(hookFlick->property("contentX").toReal() > 0);
    h.shot("env-long-wrapped");
    QMetaObject::invokeMethod(pd, "close");
    // a new project: the form is empty, on General, without what needs a project
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, false));
    QTest::qWait(50);
    QCOMPARE(pd->property("section").toString(), QString("general"));
    QVERIFY(!shown().contains("danger") && !shown().contains("automations"));
    QVERIFY(shown().contains("environment") && shown().contains("network"));
    QCOMPARE(body().value("name").toString(), QString());
    QCOMPARE(body().value("repos").toList().size(), 0);
    QVERIFY(!pd->property("dirty").toBool()); // (a new project has nothing to lose)
    QMetaObject::invokeMethod(pd, "close");
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused"))
            bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// Project settings' header close: present and wired, and the click closes the dialog.
void SwitchboardTests::projectDialogCloseButtonCloses() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/connections") { body = "[]"; return true; }
        if (r.path == "/presets" || r.path == "/settings/advisor") { body = "{}"; return true; }
        return false;
    };
    MockGitHost &mhost = host;
    QmlHarness h(1000, 880, mhost.url());
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QTRY_VERIFY(pd->property("opened").toBool());
    QList<QQuickItem *> closeBtns = itemsNamed(h.view.contentItem(), "projectDialogClose");
    QVERIFY(!closeBtns.isEmpty());
    QVERIFY(!itemsNamed(closeBtns.first(), "projectDialogCloseWash").isEmpty());
    QVERIFY(!itemsNamed(closeBtns.first(), "projectDialogCloseIcon").isEmpty());
    h.click(closeBtns.first());
    QTRY_VERIFY_WITH_TIMEOUT(!pd->property("opened").toBool(), 2000);
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// Opt-in pictures of Project settings in states a live server rarely shows (SB_SHOTS: the
// folder, with SB_STATE_SHOTS set): a failed build with its log, secrets, a repository the
// policy refuses, an allowlist with presets, labels no machine has, automations, unsaved
// changes and an error. Nothing is sent.
void SwitchboardTests::projectStateShots() {
    const QString dir = qEnvironmentVariable("SB_SHOTS");
    if (dir.isEmpty() || qEnvironmentVariableIsEmpty("SB_STATE_SHOTS"))
        QSKIP("set SB_SHOTS and SB_STATE_SHOTS");
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QmlHarness h(qEnvironmentVariableIntValue("SB_SHOT_W") > 0 ? qEnvironmentVariableIntValue("SB_SHOT_W") : 1280,
                 qEnvironmentVariableIntValue("SB_SHOT_H") > 0 ? qEnvironmentVariableIntValue("SB_SHOT_H") : 860);
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    h.backend.m_models = {QVariantMap{{"id", "pv_1/claude-opus-5-5"}, {"name", "claude-opus-5-5"}, {"caps", QVariantMap{{"tools", true}}}},
                          QVariantMap{{"id", "pv_1/claude-haiku-5"}, {"name", "claude-haiku-5"}, {"caps", QVariantMap{{"tools", true}}}}};
    h.backend.m_connections = {QVariantMap{{"id", "cn_1"}, {"kind", "gitlab"}, {"ready", true}}, QVariantMap{{"id", "cn_2"}, {"kind", "github"}, {"ready", true}}};
    h.backend.m_machines = {
        QVariantMap{{"id", "local"}, {"name", "This machine"}, {"online", true}, {"state", "active"}, {"labels", QVariantList{}}, {"info", QVariantMap{{"cpus", 16}, {"memory_mb", 65536}}}},
        QVariantMap{{"id", "m_2"}, {"name", "gpu-box"}, {"online", true}, {"state", "active"}, {"labels", QVariantList{"gpu", "linux"}}, {"info", QVariantMap{{"hostname", "gpu-box"}, {"cpus", 32}, {"memory_mb", 131072}}}},
    };
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    h.backend.m_automations = {
        QVariantMap{{"id", "au_1"}, {"project_id", "pj"}, {"name", "Nightly dependency update"}, {"enabled", true}, {"cron", "0 3 * * *"}, {"tz", "Europe/Berlin"}, {"next", QVariantList{now + 9 * 3600 * 1000}}},
        QVariantMap{{"id", "au_2"}, {"project_id", "pj"}, {"name", "Weekly report"}, {"enabled", false}, {"cron", "0 9 * * 1"}, {"tz", "Europe/Berlin"}},
    };
    h.backend.m_projectId = "pj";
    h.backend.m_project = {
        {"id", "pj"}, {"name", "QualiBooth"}, {"network", "restricted"}, {"allow", QVariantList{"@npm", "@github", "api.example.com"}},
        {"machine_labels", QVariantList{"gpu", "arm64"}}, {"build_status", "failed"}, {"image", "switchboard/p-pj:5c1e0a"}, {"permission", "ask"},
        {"bootstrap", "apt-get update\napt-get install -y nodejs npm\nnpm install -g pnpm@9.12.0\n"},
        {"env", QVariantMap{{"NODE_ENV", "development"}, {"TZ", "Europe/Berlin"}}},
        {"repos", QVariantList{QVariantMap{{"name", "portal"}, {"url", "https://gitlab.com/qualibooth/portal.git"}, {"conn", "cn_1"}},
                               QVariantMap{{"name", "infra"}, {"url", "ssh://git.local/infra.git"}, {"conn", ""}}}},
        {"secrets", QVariantList{QVariantMap{{"name", "NPM_TOKEN"}, {"scope", "build"}}, QVariantMap{{"name", "SENTRY_DSN"}, {"scope", "chat"}}}},
        {"repo_problems", QVariantMap{{"infra", "This repository is outside the allowed folders / hosts: add it in Settings or change it"}}},
    };
    h.backend.m_buildLog = "building image switchboard/p-pj:5c1e0a\n#5 [3/4] RUN --mount=type=secret,id=NPM_TOKEN sh /bootstrap.sh\n#5 0.412 + apt-get install -y nodejs npm\n"
                           "#5 2.118 E: Unable to locate package nodejs\n#5 ERROR: process \"/bin/sh -c sh /bootstrap.sh\" did not complete successfully: exit code: 100\n";
    QVERIFY(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                   " Material.background: Ui.raised; Material.foreground: Ui.strong; ProjectDialog { objectName: \"pd\" } }"));
    QObject *pd = h.find("pd");
    QVERIFY(pd);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    pd->setProperty("presetHosts", QVariantMap{{"@npm", QVariantList{"registry.npmjs.org"}}, {"@pypi", QVariantList{"pypi.org"}}, {"@github", QVariantList{"github.com"}},
                                                {"@go", QVariantList{"proxy.golang.org"}}, {"@docker", QVariantList{"registry-1.docker.io"}}, {"@debian", QVariantList{"deb.debian.org"}}});
    for (const char *key : {"general", "image", "environment", "permissions", "network", "machines", "automations"}) {
        pd->setProperty("section", QString(key));
        h.shot(QString("pstate-%1").arg(key));
    }
    pd->setProperty("section", "general");
    { // a repository the policy refuses: a badge on its row, the reason in its tip
        QQuickItem *bad = nullptr;
        for (QQuickItem *i : itemsNamed(h.view.contentItem(), "repoProblem"))
            if (i->isVisible()) bad = i;
        QVERIFY(bad);
        QCOMPARE(bad->property("tip").toString(), QString("This repository is outside the allowed folders / hosts: add it in Settings or change it"));
    }
    // its connected tools: on everywhere, its own, off everywhere (the end of Network & tools)
    if (QObject *mcp = pd->findChild<QObject *>("mcpSection")) {
        mcp->setProperty("servers", QVariantList{
            QVariantMap{{"id", "ms_g"}, {"name", "Google"}, {"host", "mcp.google.example"}, {"auth", "oauth"}, {"status", "connected"}, {"global_on", true},
                        {"project_id", ""}, {"enabled", true}, {"choice", ""}, {"allowed", 6}, {"asked", 6}, {"off", 0}},
            QVariantMap{{"id", "ms_s"}, {"name", "Sentry"}, {"host", "mcp.sentry.dev"}, {"auth", "oauth"}, {"status", "connected"}, {"project_id", "pj"},
                        {"enabled", true}, {"choice", ""}, {"allowed", 5}, {"asked", 2}, {"off", 1}},
            QVariantMap{{"id", "ms_j"}, {"name", "Client Jira"}, {"host", "client.atlassian.example"}, {"auth", "oauth"}, {"status", "needs_auth"}, {"project_id", "pj"},
                        {"enabled", true}, {"choice", ""}, {"allowed", 14}, {"asked", 7}, {"off", 2}},
            QVariantMap{{"id", "ms_l"}, {"name", "Linear"}, {"host", "mcp.linear.app"}, {"auth", "oauth"}, {"status", "connected"}, {"global_on", false},
                        {"project_id", ""}, {"enabled", false}, {"choice", ""}}});
        mcp->setProperty("context", QVariantMap{{"servers", 3}, {"tools", 35}, {"chars", 1210}});
        pd->setProperty("section", "network");
        if (QObject *page = pd->findChild<QObject *>("networkPage")) {
            QTest::qWait(500);
            QMetaObject::invokeMethod(page, "scrollToEnd");
        }
        h.shot("pstate-network-tools");
    }
    // unsaved changes in two sections, and an error from the server
    pd->setProperty("network", "open");
    pd->setProperty("permission", "auto");
    pd->setProperty("err", "Connection refused");
    pd->setProperty("section", "network");
    h.shot("pstate-dirty");
    pd->setProperty("err", "");
    pd->setProperty("section", "danger");
    h.shot("pstate-danger");
    // the image building on a machine (its log follows), then never built
    h.backend.m_project.insert("build_status", "building");
    h.backend.m_project.insert("build_machine", "mc_m3");
    h.backend.m_project.insert("build_machine_name", "GMKtec M3");
    emit h.backend.projectChanged();
    pd->setProperty("section", "image");
    QVERIFY2(h.texts().contains("Building on GMKtec M3…"), qPrintable(h.texts()));
    h.shot("pstate-building");
    // built there: where, and how long it took
    h.backend.m_project.insert("build_status", "ready");
    h.backend.m_project.insert("build_seconds", 127);
    h.backend.m_project.insert("image_hash", "5c1e0a9f3b2d");
    emit h.backend.projectChanged();
    QVERIFY2(h.texts().contains("Built on GMKtec M3 · 2 min"), qPrintable(h.texts()));
    h.shot("pstate-ready-machine");
    // on the server itself
    h.backend.m_project.insert("build_machine", "local");
    h.backend.m_project.insert("build_machine_name", "This machine");
    h.backend.m_project.insert("build_seconds", 45);
    emit h.backend.projectChanged();
    QVERIFY2(h.texts().contains("Built on the server · 45 s"), qPrintable(h.texts()));
    // a server from before machines built images: the image's name, as before
    for (const char *k : {"build_machine", "build_machine_name", "build_seconds"})
        h.backend.m_project.remove(k);
    emit h.backend.projectChanged();
    QVERIFY2(h.texts().contains("switchboard/p-pj:5c1e0a"), qPrintable(h.texts()));
    // no machine online to build it: says so, and that it's built when one is
    h.backend.m_project.insert("build_status", "none");
    h.backend.m_project.insert("build_reason", "no_machine");
    h.backend.m_buildLog.clear();
    emit h.backend.projectChanged();
    emit h.backend.buildLogChanged();
    QVERIFY2(h.texts().contains("Not built yet: no machine is online"), qPrintable(h.texts()));
    QVERIFY2(h.texts().contains("Images are built on the machines that run the chats. It's built as soon as one is online."), qPrintable(h.texts()));
    { // the sentence is read whole: it wraps beside the Rebuild button, not cut with "…"
        QQuickItem *sentence = nullptr;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems()) {
                if (c->isVisible() && c->inherits("QQuickText") && c->property("text").toString().startsWith("Images are built on the machines"))
                    sentence = c;
                walk(c);
            }
        };
        walk(h.view.contentItem());
        QVERIFY(sentence);
        QTRY_VERIFY2(!sentence->property("truncated").toBool(), "the no-machine sentence is cut");
        QVERIFY(sentence->property("lineCount").toInt() > 1);
    }
    h.shot("pstate-no-machine");
    h.backend.m_project.remove("build_reason");
    emit h.backend.projectChanged();
    QVERIFY2(!h.texts().contains("no machine is online"), qPrintable(h.texts()));
    h.backend.m_project.insert("build_reason", "no_machine");
    emit h.backend.projectChanged();
    h.backend.m_project.remove("build_reason");
    emit h.backend.projectChanged();
    QVERIFY(h.texts().contains("Not built yet"));
    h.shot("pstate-none");
    // adding a repository: the picker over the panel
    pd->setProperty("section", "general");
    if (QObject *picker = pd->findChild<QObject *>("repoPicker"))
        QMetaObject::invokeMethod(picker, "open");
    h.shot("pstate-repopicker");
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused"))
            bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// Opt-in pictures of Project settings, every section of a real project and the new-project
// form: SB_SETTINGS_SERVER is the server (only read from: GET /projects, GET /projects/{id}),
// SB_SHOTS the folder, SB_SHOT_PROJECT the project's name or id (the first one otherwise).
// Nothing is saved, built or deleted: the dialog is only opened and shown.
void SwitchboardTests::projectShots() {
    const QString server = qEnvironmentVariable("SB_SETTINGS_SERVER"), dir = qEnvironmentVariable("SB_SHOTS");
    if (server.isEmpty() || dir.isEmpty())
        QSKIP("set SB_SETTINGS_SERVER and SB_SHOTS");
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    Theme theme(qEnvironmentVariable("SB_SHOT_THEME")); // (a folder with theme/colors.toml: another theme)
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Schedule schedule;
    HostSetup hostSetup;
    Backend backend(server);
    backend.m_projectId = "-"; // (none open: refresh() would open the last one, which POSTs for its main chat)
    backend.refresh(); // GETs: projects, models, machines, connections, tools, automations (and the event stream)
    QTest::qWait(2500);
    const QString want = qEnvironmentVariable("SB_SHOT_PROJECT");
    QString pid;
    for (const QVariant &p : std::as_const(backend.m_projects)) {
        const QVariantMap m = p.toMap();
        if (pid.isEmpty() && (want.isEmpty() || m.value("id") == want || m.value("name") == want))
            pid = m.value("id").toString();
    }
    QVERIFY2(!pid.isEmpty(), "no such project on the server");
    // the project as the app holds it once open (selectProject would also ask for its main chat)
    backend.m_projectId = pid;
    backend.loadProject(); // GET /projects/{id}: the project, its secrets and repository problems
    QTest::qWait(1500);
    QQuickView view;
    backend.setEngine(view.engine()); // (request() answers reach QML only through it)
    view.engine()->addImageProvider("icon", new IconProvider);
    for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
             {"theme", &theme}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", &md}, {"preview", &preview}, {"clipboard", &clipboard},
             {"schedule", &schedule}, {"hostSetup", &hostSetup}, {"swbctl", Swbctl::shared()}})
        view.rootContext()->setContextProperty(name, obj);
    QQmlComponent c(view.engine());
    const QByteArray w = qEnvironmentVariable("SB_SHOT_W", "1280").toUtf8(), h = qEnvironmentVariable("SB_SHOT_H", "860").toUtf8();
    c.setData("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { width: " + w + "; height: " + h + "; color: Ui.bg;"
              " Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised;"
              " Material.foreground: Ui.strong; Material.roundedScale: Ui.cardCorner;"
              " ProjectDialog { objectName: \"pd\" } }",
              QUrl("qrc:/projectharness.qml"));
    QObject *root = c.create(view.rootContext());
    QVERIFY2(root, qPrintable(c.errorString()));
    view.setContent(QUrl("qrc:/projectharness.qml"), nullptr, root);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QObject *pd = root->findChild<QObject *>("pd");
    QVERIFY(pd);
    const int wait = qEnvironmentVariableIntValue("SB_SHOT_WAIT") > 0 ? qEnvironmentVariableIntValue("SB_SHOT_WAIT") : 1200;
    // every section the dialog lists (its `sections`, each with a key)
    auto shoot = [&](const QString &prefix) {
        QTest::qWait(wait);
        QStringList keys;
        for (const QVariant &s : pd->property("sections").toList())
            if (s.toMap().value("visible", true).toBool() && s.toMap().contains("key"))
                keys << s.toMap().value("key").toString();
        QVERIFY(!keys.isEmpty());
        for (int i = 0; i < keys.size(); ++i) {
            pd->setProperty("section", keys[i]);
            QTest::qWait(500);
            view.grabWindow().save(dir + QString("/%1-%2-%3.png").arg(prefix).arg(i).arg(keys[i]));
        }
    };
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    shoot("project");
    QMetaObject::invokeMethod(pd, "close");
    QTest::qWait(300);
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, false));
    shoot("new");
    QMetaObject::invokeMethod(pd, "close");
}

// Project settings: the default model with its effort (the stage agents' picker), saved with the form.
void SwitchboardTests::projectDefaultEffort() {
    AppHarness h("http://127.0.0.1:1", "dark", 1100, 760);
    stubMentionModels(h.backend);
    h.backend.m_project = {{"id", "pj"}, {"name", "Demo"}, {"default_model", "pv_w/claude-opus-5-5"}, {"default_effort", "high"}};
    h.backend.m_projectId = "pj";
    QVERIFY2(h.load("Rectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *pd = h.find("pd");
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    pd->setProperty("section", "models");
    QObject *sel = h.find("defaultEffort");
    QVERIFY(sel);
    QCOMPARE(asVariant(sel->property("keys")).toStringList(), QStringList({"", "low", "medium", "high", "xhigh", "max"})); // (Opus 5.5's own)
    QCOMPARE(sel->property("displayText").toString(), QString("High"));
    QVariant body;
    QMetaObject::invokeMethod(pd, "body", Q_RETURN_ARG(QVariant, body));
    QCOMPARE(body.toMap().value("default_effort").toString(), QString("high"));
    QVERIFY(!pd->property("dirty").toBool());
    h.shot("project-default-effort");
    QMetaObject::invokeMethod(sel, "activated", Q_ARG(int, 5));
    QMetaObject::invokeMethod(pd, "body", Q_RETURN_ARG(QVariant, body));
    QCOMPARE(body.toMap().value("default_effort").toString(), QString("max"));
    QVERIFY(pd->property("dirty").toBool());
    QVERIFY(pd->property("marks").toMap().value("models").toBool());
    QMetaObject::invokeMethod(sel, "activated", Q_ARG(int, 0));
    QMetaObject::invokeMethod(pd, "body", Q_RETURN_ARG(QVariant, body));
    QCOMPARE(body.toMap().value("default_effort").toString(), QString()); // the model's own
    // a model without levels: the effort goes back to Default, and is off
    QObject *model = h.find("defaultModel");
    QMetaObject::invokeMethod(sel, "activated", Q_ARG(int, 5));
    QMetaObject::invokeMethod(model, "picked", Q_ARG(QString, "pv_w/claude-opus-5-5")); // (the same one: nothing changes)
    QCOMPARE(pd->property("effortChoice").toString(), QString("max"));
    QMetaObject::invokeMethod(model, "picked", Q_ARG(QString, "pv_w/claude-haiku-5"));
    QCOMPARE(sel->property("displayText").toString(), QString("Default"));
    QVERIFY(!sel->property("enabled").toBool());
    QMetaObject::invokeMethod(pd, "body", Q_RETURN_ARG(QVariant, body));
    QCOMPARE(body.toMap().value("default_effort").toString(), QString());
    // an effort saved before that the model doesn't have: shown, no change, and can be cleared
    QMetaObject::invokeMethod(pd, "close");
    h.backend.m_project.insert("default_model", "pv_w/claude-haiku-5");
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QCOMPARE(sel->property("displayText").toString(), QString("High"));
    QVERIFY(sel->property("enabled").toBool() && !pd->property("dirty").toBool());
    QMetaObject::invokeMethod(sel, "activated", Q_ARG(int, 0));
    QCOMPARE(sel->property("displayText").toString(), QString("Default"));
    QVERIFY(!sel->property("enabled").toBool() && pd->property("dirty").toBool());
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// Project settings: the model list opens on the chosen model under its own account's header, also
// when other accounts have a model of that name (the dialog's own section once kept a reused header stale)
void SwitchboardTests::projectModelListNamesTheAccount() {
    AppHarness h("http://127.0.0.1:1", "dark", 1100, 860);
    QVariantList models, providers;
    auto account = [&](const QString &id, const QString &name, const QString &kind, const QStringList &names) {
        providers << QVariantMap{{"id", id}, {"name", name}, {"kind", kind}};
        for (const QString &n : names)
            models << QVariantMap{{"id", id + "/" + n}, {"provider_id", id}, {"name", n}, {"caps", QVariantMap{{"tools", true}, {"context", 200000}}}};
    };
    QStringList gpts;
    for (int i = 0; i < 28; ++i)
        gpts << QString("gpt%1x").arg(i);
    const QStringList claudes{"claude-opus-5-6", "claude-sonnet-5-6", "claude-opus-5-5", "claude-sonnet-5-5", "claude-haiku-5-5", "claude-fable-5-2"};
    account("pv_oai", "OpenAI", "openai", gpts);
    account("pv_ant", "Anthropic", "anthropic", claudes);
    account("pv_work", "Anthropic Work", "anthropic", claudes);
    account("pv_qb", "Claude QB", "claude-subscription", claudes);
    account("pv_own", "Claude Personal", "claude-subscription", claudes);
    h.backend.m_models = models;
    h.backend.m_providers = providers;
    h.backend.m_modelsLoaded = true;
    h.backend.m_project = {{"id", "pj"}, {"name", "Demo"}, {"default_model", "pv_qb/claude-opus-5-6"}, {"default_agent_model", "pv_qb/claude-opus-5-5"}};
    h.backend.m_projectId = "pj";
    QVERIFY2(h.load("Rectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *pd = h.find("pd");
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    pd->setProperty("section", "models");
    QTRY_VERIFY(h.showing("agentModel"));
    QQuickItem *sel = h.showing("agentModel");

    // the checked rows and the header painted over them: "pv_qb/claude-opus-5-5 under Claude QB, subscription"
    auto checked = [&] {
        QQuickItem *list = h.showing("modelList");
        if (!list)
            return QString("closed");
        const qreal top = list->property("contentY").toReal();
        QStringList ids;
        qreal rowY = 0, rowEnd = 0, headY = -1;
        QQuickItem *head = nullptr;
        const auto items = list->property("contentItem").value<QQuickItem *>()->childItems();
        for (QQuickItem *i : items)
            if (i->isVisible() && i->property("chosen").toBool()) {
                ids << i->property("modelData").toMap().value("id").toString();
                rowY = i->y();
                rowEnd = rowY + i->height();
            }
        if (ids.size() != 1 || rowY < top || rowEnd > top + list->height())
            return QString("checked in sight: %1").arg(ids.join(", "));
        for (QQuickItem *i : items)
            if (i->isVisible() && i->property("account").isValid() && i->y() + i->height() > top && i->y() < rowY && (!head || i->y() > headY)) {
                head = i;
                headY = i->y();
            }
        QStringList painted;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems()) {
                if (c->inherits("QQuickText"))
                    painted << c->property("text").toString();
                walk(c);
            }
        };
        if (head)
            walk(head);
        return ids.first() + " under " + painted.join(", ");
    };
    auto open = [&] {
        QMetaObject::invokeMethod(sel, "clicked");
        return QTest::qWaitFor([&] { QQuickItem *search = h.showing("modelSearch"); return search && search->hasActiveFocus(); });
    };
    auto close = [&] {
        h.key(Qt::Key_Escape);
        return QTest::qWaitFor([&] { return !h.showing("modelSearch"); });
    };

    QCOMPARE(sel->property("displayText").toString(), QString("Opus 5.5 · Claude QB"));
    for (int i = 0; i < 2; ++i) { // (opened again, its headers are reused ones)
        QVERIFY(open());
        QTRY_COMPARE(checked(), QString("pv_qb/claude-opus-5-5 under Claude QB, subscription"));
        h.shot(QString("project-model-list-%1").arg(i));
        QVERIFY(close());
    }
    // the same name on another account
    QVERIFY(open());
    h.type("opus-5-5 work");
    QTRY_COMPARE(h.showing("modelCount")->property("text").toString(), QString("1 of 52"));
    h.key(Qt::Key_Return);
    QTRY_VERIFY(!h.showing("modelSearch"));
    QCOMPARE(sel->property("displayText").toString(), QString("Opus 5.5 · Anthropic Work"));
    QCOMPARE(pd->property("agentChoice").toString(), QString("pv_work/claude-opus-5-5"));
    for (int i = 0; i < 2; ++i) {
        QVERIFY(open());
        QTRY_COMPARE(checked(), QString("pv_work/claude-opus-5-5 under Anthropic Work, API key"));
        QVERIFY(close());
    }
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// Project settings: "Agent model" (index 0: the model of the chat that starts them; then the
// models that can use tools), read from and saved as default_agent_model; a model that's
// gone stays the choice.
void SwitchboardTests::projectAgentModel() {
    AppHarness h("http://127.0.0.1:1", "dark", 1100, 760);
    stubMentionModels(h.backend);
    h.backend.m_project = {{"id", "pj"}, {"name", "Demo"}, {"default_model", "pv_w/claude-opus-5-5"}, {"default_agent_model", "pv_w/claude-haiku-5"}};
    h.backend.m_projectId = "pj";
    QVERIFY2(h.load("Rectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *pd = h.find("pd");
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    pd->setProperty("section", "models");
    QObject *sel = h.find("agentModel");
    QVERIFY(sel);
    QCOMPARE(asVariant(sel->property("models")).toList().size(), 5); // (not the embedding model, nor the one without tools)
    QCOMPARE(sel->property("displayText").toString(), QString("Haiku 5"));
    auto body = [&] { QVariant b; QMetaObject::invokeMethod(pd, "body", Q_RETURN_ARG(QVariant, b)); return b.toMap(); };
    QCOMPARE(body().value("default_agent_model").toString(), QString("pv_w/claude-haiku-5"));
    QVERIFY(!pd->property("dirty").toBool());
    QTest::qWait(50);
    h.shot("project-agent-model");
    QMetaObject::invokeMethod(sel, "picked", Q_ARG(QString, "pv_p/claude-sonnet-5"));
    QCOMPARE(body().value("default_agent_model").toString(), QString("pv_p/claude-sonnet-5"));
    QVERIFY(pd->property("dirty").toBool());
    QVERIFY(pd->property("marks").toMap().value("models").toBool());
    QMetaObject::invokeMethod(sel, "picked", Q_ARG(QString, ""));
    QCOMPARE(body().value("default_agent_model").toString(), QString());
    QCOMPARE(sel->property("displayText").toString(), QString("Same as the chat that starts them"));
    // a model that's gone stays the choice, marked, and untouched it isn't a change
    QMetaObject::invokeMethod(pd, "close");
    h.backend.m_project.insert("default_agent_model", "pv_x/gone");
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QTest::qWait(20);
    QCOMPARE(sel->property("displayText").toString(), QString("gone · not available"));
    QVERIFY(!pd->property("dirty").toBool());
    // its effort: only on a server that has it, picked as a stage agent's
    QObject *effort = h.find("agentEffort");
    pd->setProperty("section", "models");
    QTRY_VERIFY(h.showing("agentModel"));
    QVERIFY(!effort->property("visible").toBool() && !body().contains("default_agent_effort"));
    QMetaObject::invokeMethod(pd, "close");
    h.backend.m_server = {{"api", 4}, {"api_min", 1}};
    h.backend.m_project.insert("default_agent_model", "pv_w/claude-opus-5-5");
    h.backend.m_project.insert("default_agent_effort", "high");
    emit h.backend.serverChanged();
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    pd->setProperty("section", "models");
    QTRY_VERIFY(h.showing("agentEffort"));
    QCOMPARE(effort->property("displayText").toString(), QString("High"));
    QVERIFY(!pd->property("dirty").toBool());
    QMetaObject::invokeMethod(effort, "activated", Q_ARG(int, 5));
    QCOMPARE(body().value("default_agent_effort").toString(), QString("max"));
    QVERIFY(pd->property("marks").toMap().value("models").toBool());
    QMetaObject::invokeMethod(sel, "picked", Q_ARG(QString, "")); // (the chat's that starts them: no effort of its own)
    QCOMPARE(body().value("default_agent_effort").toString(), QString());
    QVERIFY(!effort->property("enabled").toBool());
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// The smallest windows: a model and its effort stay inside their card.
void SwitchboardTests::projectModelsFitNarrowWindows() {
    for (const int width : {900, 935, 936, 1100}) { // (935 | 936: where the model columns widen)
        AppHarness h("http://127.0.0.1:1", "dark", width, 640);
        stubMentionModels(h.backend);
        h.backend.m_server = {{"api", 4}, {"api_min", 1}};
        h.backend.m_project = {{"id", "pj"}, {"name", "Demo"}, {"default_model", "pv_w/claude-opus-5-5"}};
        h.backend.m_projectId = "pj";
        QVERIFY2(h.load("Rectangle { color: Ui.bg; ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
        QObject *pd = h.find("pd");
        QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
        pd->setProperty("section", "models");
        QTRY_VERIFY(h.showing("agentEffort"));
        QTRY_VERIFY(pd->property("opened").toBool()); // (it scales in, and the section list's width animates)
        QQuickItem *list = h.showing("projectSections");
        QVERIFY(list);
        QTRY_COMPARE(list->width(), list->implicitWidth());
        QVERIFY(settledOn(h.view, h.showing("agentEffort")));
        for (const char *name : {"defaultEffort", "agentEffort", "fallbackSelect", "plannerStageEffort", "reviewerStageEffort"}) {
            QQuickItem *item = h.showing(name);
            QVERIFY2(item, name);
            QQuickItem *row = item->parentItem();
            while (row && !row->property("controlWidth").isValid()) row = row->parentItem();
            QVERIFY2(row, name);
            const qreal right = item->mapToItem(row, QPointF(item->width(), 0)).x();
            const qreal inset = row->property("inset").toReal();
            QVERIFY2(right <= row->width() - inset, qPrintable(QString("%1 at %2: %3 of %4").arg(name).arg(width).arg(right).arg(row->width())));
            QVERIFY2(row->width() <= row->parentItem()->width(), qPrintable(QString("%1's row at %2: %3 of %4").arg(name).arg(width).arg(row->width()).arg(row->parentItem()->width())));
        }
        h.shot(qPrintable(QString("project-models-%1").arg(width)));
        QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
    }
}

// Project settings → Models → Stage agents: a row per stage, its effort the picked model's own levels;
// Save sends only the stages that changed. A server before them keeps the advisor in Models.
void SwitchboardTests::projectStageAgents() {
    MockGitHost host;
    auto model = [](const QString &name, bool tools, const QStringList &efforts) {
        return QJsonObject{{"id", "pv/" + name}, {"name", name}, {"provider_id", "pv"},
                           {"caps", QJsonObject{{"tools", tools}, {"efforts", QJsonArray::fromStringList(efforts)}}}};
    };
    const QJsonArray models{model("claude-opus-5-6", true, {"low", "medium", "high", "xhigh", "max"}), model("gpt-5", true, {"minimal", "low", "high"}),
                            model("kimi-k3", true, {}), model("oracle", false, {"low", "high"}), model("text-embed", true, {})};
    QList<QJsonObject> sent;
    int api = 3;
    host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) {
        if (req.method == "GET" && req.path == "/models")
            body = QJsonDocument(models).toJson();
        else if (req.method == "GET" && req.path == "/providers")
            body = R"([{"id":"pv","name":"Work","kind":"openrouter"}])";
        else if (req.path == "/whoami")
            body = QJsonDocument(QJsonObject{{"api", api}, {"api_min", 1}}).toJson();
        else if (req.method == "PATCH" || (req.method == "POST" && req.path == "/projects")) {
            sent << req.body;
            body = "{}";
        } else
            return false;
        return true;
    };
    AppHarness h(host.url(), "dark", 1100, 760);
    h.backend.m_server = {{"api", 3}, {"api_min", 1}};
    h.backend.m_providers = {QVariantMap{{"id", "pv"}, {"name", "Work"}, {"kind", "openrouter"}}};
    h.backend.m_models = models.toVariantList();
    h.backend.m_modelsLoaded = true;
    h.backend.m_projectId = "pj";
    auto stage = [](const char *m, const char *e) { return QVariantMap{{"model", m}, {"effort", e}}; };
    h.backend.m_project = {{"id", "pj"}, {"name", "Demo"}, {"default_model", "pv/kimi-k3"}, {"advisor", "pv/claude-opus-5-6"},
                           {"stages", QVariantMap{{"planner", stage("", "")}, {"advisor", stage("pv/claude-opus-5-6", "high")},
                                                  {"tester", stage("pv/gone", "max")}, {"reviewer", stage("", "")}}}};
    QVERIFY2(h.load("Rectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " ProjectDialog { objectName: \"pd\" } ModelsPane { objectName: \"mp\"; width: 860 } }"), qPrintable(h.warnings.join("\n")));
    QObject *pd = h.find("pd");
    auto item = [&](const QString &name) -> QObject * { // (the rows are a Repeater's: found by the scene, not by parent)
        const QList<QQuickItem *> found = itemsNamed(h.view.contentItem(), name);
        return found.isEmpty() ? nullptr : found.first();
    };
    auto open = [&](bool edit) { QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, edit)); pd->setProperty("section", "models"); QTest::qWait(20); };
    auto shown = [&](const QString &name) { return item(name)->property("displayText").toString(); };
    auto pick = [&](const char *name, const char *id) { QMetaObject::invokeMethod(item(name), "picked", Q_ARG(QString, id)); };
    auto effort = [&](const char *name, const QString &level) {
        QObject *s = item(name);
        QMetaObject::invokeMethod(s, "activated", Q_ARG(int, int(asVariant(s->property("keys")).toStringList().indexOf(level))));
    };
    auto sections = [&] {
        QStringList keys;
        for (const QVariant &s : asVariant(pd->property("sections")).toList())
            if (s.toMap().value("visible", true).toBool() && s.toMap().contains("key"))
                keys << s.toMap().value("key").toString();
        return keys;
    };
    open(true);
    QVERIFY(!sections().contains("stages") && h.showing("stageAgents")); // (part of Models)
    QVERIFY(h.texts().contains("Memory search") && !h.texts().contains("Second opinions")); // (Settings → Models)
    QVERIFY(!pd->property("dirty").toBool());
    QCOMPARE(shown("plannerStageModel"), QString("None"));
    QCOMPARE(shown("advisorStageModel"), QString("Opus 5.6"));
    QCOMPARE(shown("advisorStageEffort"), QString("High"));
    QCOMPARE(shown("testerStageModel"), QString("gone · not available"));
    QVERIFY(!item("plannerStageEffort")->property("enabled").toBool());
    for (const char *n : {"plannerStageModel", "testerStageModel", "reviewerStageModel"})
        QCOMPARE(asVariant(item(n)->property("models")).toList().size(), 3); // (those that run agents)
    QCOMPARE(asVariant(item("advisorStageModel")->property("models")).toList().size(), 5);

    // the effort follows the model: kept when the new one has it, else the default
    QCOMPARE(asVariant(item("advisorStageEffort")->property("keys")).toStringList(), QStringList({"", "low", "medium", "high", "xhigh", "max"}));
    pick("advisorStageModel", "pv/gpt-5");
    QCOMPARE(asVariant(item("advisorStageEffort")->property("keys")).toStringList(), QStringList({"", "minimal", "low", "high"}));
    QCOMPARE(shown("advisorStageEffort"), QString("High"));
    pick("plannerStageModel", "pv/claude-opus-5-6");
    effort("plannerStageEffort", "max");
    QCOMPARE(shown("plannerStageEffort"), QString("Max"));
    pick("plannerStageModel", "pv/gpt-5");
    QCOMPARE(shown("plannerStageEffort"), QString("Default"));
    effort("plannerStageEffort", "minimal");
    pick("reviewerStageModel", "pv/kimi-k3"); // (no levels)
    QVERIFY(!item("reviewerStageEffort")->property("enabled").toBool());
    QVERIFY(pd->property("marks").toMap().value("models").toBool());
    h.shot("project-stage-agents");
    QMetaObject::invokeMethod(pd, "save");
    QTRY_COMPARE(sent.size(), 1);
    QCOMPARE(sent[0]["stages"].toObject(), (QJsonObject{{"planner", QJsonObject{{"model", "pv/gpt-5"}, {"effort", "minimal"}}},
                                                       {"advisor", QJsonObject{{"model", "pv/gpt-5"}, {"effort", "high"}}},
                                                       {"reviewer", QJsonObject{{"model", "pv/kimi-k3"}, {"effort", ""}}}}));
    QCOMPARE(sent[0].keys(), QStringList{"stages"}); // (another field would make the server ask for a confirmation)

    // picked and picked back: nothing to send
    QTRY_VERIFY(!pd->property("visible").toBool());
    open(true);
    pick("plannerStageModel", "pv/gpt-5");
    pick("plannerStageModel", "");
    QVERIFY(!pd->property("dirty").toBool());
    QMetaObject::invokeMethod(pd, "save");
    QTRY_COMPARE(sent.size(), 2);
    QVERIFY(!sent[1].contains("stages") && !sent[1].contains("advisor"));

    // a new project: only those set
    QTRY_VERIFY(!pd->property("visible").toBool());
    open(false);
    QTRY_VERIFY(h.showing("agentModel"));
    QVERIFY(!h.showing("advisorSelect"));
    QCOMPARE(shown("advisorStageModel"), QString("None"));
    pick("testerStageModel", "pv/gpt-5");
    QMetaObject::invokeMethod(pd, "save");
    QTRY_COMPARE(sent.size(), 3);
    QCOMPARE(sent[2]["stages"].toObject(), (QJsonObject{{"tester", QJsonObject{{"model", "pv/gpt-5"}, {"effort", ""}}}}));

    // a server before stage agents
    QTRY_VERIFY(!pd->property("visible").toBool());
    api = 2;
    h.backend.m_server = {{"api", 2}, {"api_min", 1}};
    emit h.backend.serverChanged();
    open(true);
    QVERIFY(h.texts().contains("Second opinions"));
    QTRY_VERIFY(h.showing("advisorSelect"));
    QVERIFY(!h.showing("stageAgents"));
    // the level comes in while the form is open: read again, but never over a change
    auto level = [&](int n) {
        api = n;
        h.backend.m_server = {{"api", n}, {"api_min", 1}};
        emit h.backend.serverChanged();
    };
    level(3);
    QTRY_VERIFY(h.showing("stageAgents"));
    QCOMPARE(pd->property("section").toString(), QString("models"));
    level(2);
    open(true);
    QTRY_VERIFY(h.showing("advisorSelect"));
    QMetaObject::invokeMethod(h.find("advisorSelect"), "picked", Q_ARG(QString, "off"));
    level(3);
    QVERIFY(!h.showing("stageAgents"));
    level(2);
    QVERIFY(pd->property("marks").toMap().value("models").toBool());
    QMetaObject::invokeMethod(pd, "save");
    QTRY_COMPARE(sent.size(), 4);
    QCOMPARE(sent[3]["advisor"].toString(), QString("off"));
    QVERIFY(!sent[3].contains("stages"));
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// The models are the server's: this app's copy follows it. A project on a model the copy lacks
// (assigned on another machine) shows it as the choice, saving its name leaves the models
// alone, and the list is read again when the form opens and when the server says it changed.
void SwitchboardTests::projectKeepsModelsTheListLacks() {
    MockGitHost host;
    auto model = [](const QString &name) {
        return QJsonObject{{"id", "pv/" + name}, {"name", name}, {"provider_id", "pv"}, {"caps", QJsonObject{{"tools", true}}}};
    };
    QJsonArray models{model("gpt-5"), model("claude-opus-5-5")};
    QList<QJsonObject> patches;
    host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) {
        if (req.method == "GET" && req.path == "/models")
            body = QJsonDocument(models).toJson();
        else if (req.method == "GET" && req.path == "/providers")
            body = R"([{"id":"pv","name":"Claude Max","kind":"claude-subscription"}])";
        else if (req.method == "PATCH" && req.path == "/projects/pj") {
            patches << req.body;
            body = "{}";
        } else
            return false;
        return true;
    };
    AppHarness h(host.url(), "dark", 1100, 760);
    h.backend.m_providers = {QVariantMap{{"id", "pv"}, {"name", "Claude Max"}, {"kind", "claude-subscription"}}};
    h.backend.m_models = models.toVariantList();
    h.backend.m_modelsLoaded = true;
    h.backend.m_projectId = "pj";
    h.backend.m_project = {{"id", "pj"}, {"name", "Demo"}, {"default_model", "pv/claude-opus-5-6"}, {"default_agent_model", "pv/claude-sonnet-5-6"},
                           {"fallback_model", "pv/claude-haiku-6"}, {"advisor", "pv/claude-fable-6"}};
    QVERIFY2(h.load("Rectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " ProjectDialog { objectName: \"pd\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *pd = h.find("pd");
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    pd->setProperty("section", "models");
    QTRY_COMPARE(host.count("GET", "/models"), 1); // (opened: read again, the vendors asked too)
    for (const MockGitHost::Req &r : host.log)
        if (r.path == "/models")
            QCOMPARE(r.query, QString("fresh=1"));
    auto shown = [&](const char *name) { return h.find(name)->property("displayText").toString(); };
    QTest::qWait(50);
    QCOMPARE(shown("defaultModel"), QString("Opus 5.6 · not available"));
    QCOMPARE(shown("agentModel"), QString("Sonnet 5.6 · not available"));
    QCOMPARE(shown("fallbackSelect"), QString("Switch to Haiku 6 · not available"));
    QCOMPARE(shown("advisorSelect"), QString("Fable 6 · not available"));
    QVERIFY(!pd->property("dirty").toBool());

    // the server's list has them: shown by their names, still chosen, nothing to save
    for (const char *n : {"claude-opus-5-6", "claude-sonnet-5-6", "claude-haiku-6"})
        models.prepend(model(n));
    h.backend.handleEvent({{"id", 0}, {"type", "models"}, {"payload", QVariantMap{{"provider_id", "pv"}}}});
    QTRY_COMPARE(shown("defaultModel"), QString("Opus 5.6"));
    QCOMPARE(shown("agentModel"), QString("Sonnet 5.6"));
    QCOMPARE(shown("fallbackSelect"), QString("Switch to Haiku 6"));
    QCOMPARE(shown("advisorSelect"), QString("Fable 6 · not available")); // (this one is really gone)
    QVERIFY(!pd->property("dirty").toBool());
    h.shot("project-models-follow");

    // saving with nothing changed sends no model
    QVariant body;
    QMetaObject::invokeMethod(pd, "body", Q_RETURN_ARG(QVariant, body));
    QCOMPARE(body.toMap().value("default_model").toString(), QString("pv/claude-opus-5-6"));
    QMetaObject::invokeMethod(pd, "save");
    QTRY_COMPARE(patches.size(), 1);
    for (const char *k : {"default_model", "default_agent_model", "fallback_model", "advisor", "default_effort"})
        QVERIFY2(!patches[0].contains(k), k);
    QVERIFY(patches[0].isEmpty()); // (nor anything else unchanged)

    // a model picked is sent, the others still aren't
    QTRY_VERIFY(!pd->property("visible").toBool());
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QMetaObject::invokeMethod(h.find("defaultModel"), "picked", Q_ARG(QString, "pv/gpt-5"));
    QVERIFY(pd->property("dirty").toBool());
    QMetaObject::invokeMethod(pd, "save");
    QTRY_COMPARE(patches.size(), 2);
    QCOMPARE(patches[1]["default_model"].toString(), QString("pv/gpt-5"));
    QVERIFY(!patches[1].contains("advisor") && !patches[1].contains("fallback_model"));

    // none set: the first model shows, and saving something else doesn't set it
    QTRY_VERIFY(!pd->property("visible").toBool());
    h.backend.m_project.remove("default_model");
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QMetaObject::invokeMethod(pd, "save");
    QTRY_COMPARE(patches.size(), 3);
    QVERIFY(!patches[2].contains("default_model"));

    // picking the model that shows makes it the default
    QTRY_VERIFY(!pd->property("visible").toBool());
    QMetaObject::invokeMethod(pd, "openFor", Q_ARG(QVariant, true));
    QVERIFY(!pd->property("dirty").toBool());
    QObject *field = h.find("defaultModel");
    const QString id = field->property("value").toString();
    QVERIFY(!id.isEmpty());
    QMetaObject::invokeMethod(field, "picked", Q_ARG(QString, id));
    QVERIFY(pd->property("dirty").toBool());
    QMetaObject::invokeMethod(pd, "save");
    QTRY_COMPARE(patches.size(), 4);
    QCOMPARE(patches[3]["default_model"].toString(), id);
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}
