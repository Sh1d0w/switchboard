#include "switchboard_tests.h"

// Every modal closes on ESC (the user's rule: "All modals should be closable with escape on
// desktop"): the settings dialogs, the sheets, the browsers, the pickers, the dock dialogs and
// the delete confirmation. Unsaved input is discarded on ESC (the desktop convention: nothing
// is saved, and reopening shows the server's state); a modal over a modal closes the topmost
// only. Each of these popups needs the active focus to see the key (Popup.CloseOnEscape closes
// only with active focus), so every one of them carries focus: true.
void SwitchboardTests::windowModalsCloseOnEscape() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    QStringList &warnings = mw.warnings;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(warnings.join("\n")));
    auto modal = [&](const char *name) -> QObject * {
        QObject *m = w->findChild<QObject *>(name);
        if (!m)
            qWarning() << "no modal named" << name; // (the QVERIFY at the call site catches it)
        return m;
    };
    auto evalOn = [](QObject *o, const QString &js) -> QVariant {
        // (js in the component's own scope: a child's context sees the ids inside it)
        QObject *child = o->findChildren<QObject *>(Qt::FindDirectChildrenOnly).value(0);
        QQmlExpression e(qmlContext(child ? child : o), o, js);
        const QVariant v = e.evaluate();
        if (e.hasError())
            qWarning() << e.error().toString();
        return v;
    };
    auto closesOnEsc = [&](QObject *m) {
        pressEscapeOnPopup(w, m);
        QTRY_VERIFY(!m->property("visible").toBool());
    };
    auto noProjectWrites = [&] { // (nothing reached the server: an ESC discards, never saves)
        for (const MockGitHost::Req &r : mw.host.changes())
            QVERIFY2(!(r.method != "GET" && r.path.contains("/projects/")), qPrintable(r.method + " " + r.path));
    };

    // the global settings
    QObject *settings = modal("settings");
    QVERIFY(settings);
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 0));
    QTRY_VERIFY(settings->property("opened").toBool());
    closesOnEsc(settings);

    // the project settings, with an unsaved edit: ESC discards it
    QObject *projectDlg = modal("projectDlg");
    QVERIFY(projectDlg);
    QMetaObject::invokeMethod(projectDlg, "openFor", Q_ARG(QVariant, true));
    QTRY_VERIFY(projectDlg->property("opened").toBool());
    QVERIFY(evalOn(projectDlg, "name.text = 'Demo, renamed'; dirty").toBool());
    closesOnEsc(projectDlg);
    noProjectWrites();
    QMetaObject::invokeMethod(projectDlg, "openFor", Q_ARG(QVariant, true));
    QTRY_VERIFY(projectDlg->property("opened").toBool());
    QCOMPARE(evalOn(projectDlg, "name.text").toString(), QString("Demo")); // (the draft is gone)
    closesOnEsc(projectDlg);

    // a modal over a modal: ESC closes the topmost only
    QMetaObject::invokeMethod(projectDlg, "openFor", Q_ARG(QVariant, true));
    QTRY_VERIFY(projectDlg->property("opened").toBool());
    QObject *repoPicker = modal("repoPicker");
    QVERIFY(repoPicker);
    QMetaObject::invokeMethod(repoPicker, "open");
    QTRY_VERIFY(repoPicker->property("opened").toBool());
    QTest::qWait(300); // (the picker's entrance settles before the key goes)
    closesOnEsc(repoPicker);
    QVERIFY(projectDlg->property("visible").toBool()); // (the one under it stays)
    closesOnEsc(projectDlg);

    // the browsers and the model picker
    QObject *artifactsBrowser = modal("artifactsBrowser");
    QVERIFY(artifactsBrowser);
    QMetaObject::invokeMethod(artifactsBrowser, "open");
    QTRY_VERIFY(artifactsBrowser->property("opened").toBool());
    closesOnEsc(artifactsBrowser);

    QObject *picker = modal("picker");
    QVERIFY(picker);
    QMetaObject::invokeMethod(picker, "open");
    QTRY_VERIFY(picker->property("opened").toBool());
    closesOnEsc(picker);

    // the dock dialogs
    QObject *memoryDialog = modal("memoryDialog");
    QVERIFY(memoryDialog);
    QMetaObject::invokeMethod(memoryDialog, "open");
    QTRY_VERIFY(memoryDialog->property("opened").toBool());
    closesOnEsc(memoryDialog);

    // the automations browser: its ESC is its own (it asks first when an edit is unsaved;
    // clean here, so it closes at once). Its search holds the focus, and the key travels from there.
    QObject *automations = modal("automations");
    QVERIFY(automations);
    mw.backend.m_automations = {QVariantMap{{"id", "au_seed"}, {"project_id", mw.pid}, {"name", "Nightly link check"},
                                            {"task", "Check the links"}, {"cron", "0 3 * * *"}, {"once_at", 0}, {"tz", "UTC"},
                                            {"enabled", true}, {"next", QVariantList{QVariant::fromValue<qint64>(1765000000000)}}}};
    emit mw.backend.automationsChanged();
    QMetaObject::invokeMethod(automations, "open");
    QTRY_VERIFY(automations->property("opened").toBool());
    QTRY_VERIFY(evalOn(automations, "search.activeFocus").toBool());
    // (opening selects the first automation and loads the editor a moment later, Qt.callLater:
    // that load closes the More menu, so the menu opens only after it ran)
    QTRY_COMPARE(automations->property("selectedId").toString(), QString("au_seed"));
    QCoreApplication::processEvents();
    // the editor's more menu over the browser: ESC closes the menu — the browser's pressEscape
    // asks the editor first, and the menu is the editor's — and the browser stays; the next ESC
    // is the browser's own, and it closes (the draft is clean, so nothing is asked)
    QObject *moreMenu = modal("automationMoreMenu");
    QVERIFY(moreMenu);
    QMetaObject::invokeMethod(moreMenu, "open");
    QTRY_VERIFY(moreMenu->property("opened").toBool());
    pointerLightsRows(w, moreMenu);
    pressEscapeOnPopup(w, moreMenu);
    QTRY_VERIFY(!moreMenu->property("visible").toBool());
    QVERIFY(automations->property("visible").toBool()); // (the browser under the menu stays)
    pressEscapeOnPopup(w, automations);
    QTRY_VERIFY(!automations->property("visible").toBool());

    // the archive-delete confirmation: ESC cancels (the deletion needs its own button)
    QObject *archiveDelete = modal("archiveConfirm");
    QVERIFY(archiveDelete);
    winDo(w, "settings.openArchived('')");
    QTRY_VERIFY(modal("settings")->property("opened").toBool());
    QMetaObject::invokeMethod(modal("archivedPane"), "ask", Q_ARG(QVariant, (QVariantList{QVariantMap{{"id", "h9"}, {"project_id", mw.pid}, {"title", "Old checkout spike"}, {"agents", 1}, {"artifacts", 2}, {"holds", QVariantMap{{"state", "clear"}}}}})));
    QTRY_VERIFY(archiveDelete->property("opened").toBool());
    closesOnEsc(archiveDelete);
    noProjectWrites();

    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// ---- the window's modals (ModalFrame.qml) ----
// A project as its owner would see it, for the modal tests: requests in two agents' names, a
// question and a push to approve, skills, memory, artifacts, an automation, two machines.
void SwitchboardTests::seedModals(MainWindowHarness &mw) {
    Backend &b = mw.backend;
    seedWindow(b, mw.pid);
    const qint64 now = QDateTime::currentMSecsSinceEpoch(), min = 60 * 1000;
    b.m_projects = {QVariantMap{{"id", mw.pid}, {"name", "Storefront"}}, QVariantMap{{"id", "pj_two"}, {"name", "Website"}}};
    b.m_project = {{"id", mw.pid}, {"name", "Storefront"}, {"network", "open"}, {"permission", "auto"}, {"build_status", "ready"},
                   {"bootstrap", "apt-get update\napt-get install -y nodejs npm\n"}, {"env", QVariantMap{{"NODE_ENV", "development"}}},
                   {"repos", QVariantList{QVariantMap{{"name", "shop-web"}, {"url", "https://github.com/harbor-goods/shop-web.git"}, {"conn", "cn_1"}, {"branch", "main"}},
                                          QVariantMap{{"name", "gateway"}, {"url", "https://github.com/harbor-goods/gateway.git"}, {"conn", "cn_1"}}}}};
    b.m_connections = {QVariantMap{{"id", "cn_1"}, {"kind", "github"}, {"account", "harbor-goods"}, {"ready", true}}};
    for (auto [id, title] : std::initializer_list<std::pair<const char *, const char *>>{
             {"main", "Storefront"}, {"h1", "Fix the checkout retry"}, {"h2", "Add gateway rate limits"}}) {
        QVariantMap t = b.m_threads.value(id).toMap();
        t["title"] = title;
        b.m_threads[id] = t;
    }
    b.m_models = {QVariantMap{{"id", "pv/claude-opus-5-5"}, {"name", "claude-opus-5-5"}, {"caps", QVariantMap{{"tools", true}}}},
                  QVariantMap{{"id", "pv/claude-haiku-5"}, {"name", "claude-haiku-5"}, {"caps", QVariantMap{{"tools", true}}}}};
    auto pr = [&](const char *thread, const char *repo, int number, const char *title, bool draft, bool conflict) {
        return QVariantMap{{"thread_id", thread}, {"repo", repo}, {"project_id", mw.pid}, {"kind", "pull_request"}, {"number", number},
                           {"url", QString("https://example.invalid/%1/pull/%2").arg(repo).arg(number)}, {"title", title}, {"branch", "sb/x"}, {"base", "main"},
                           {"state", "open"}, {"draft", draft}, {"checks", "passing"}, {"conflict", conflict}, {"reviews", 1}, {"changes_requested", false},
                           {"checked", now - 2 * min}, {"created", now - 60 * min}, {"updated", now}};
    };
    b.m_pulls = {pr("h1", "shop-web", 212, "Checkout: stop the flaky retry", false, false),
                 pr("h2", "gateway", 214, "Rate limiting for the gateway", true, true), pr("h2", "gateway", 205, "Bump the router", false, false)};
    b.m_inbox = {QVariantMap{{"id", "ib_q"}, {"project_id", mw.pid}, {"thread_id", "h1"}, {"kind", "question"}, {"created", now - 4 * min},
                             {"body", "Which store should sessions use?"},
                             {"ask", QVariantMap{{"kind", "choice"}, {"allow_other", true},
                                                 {"options", QVariantList{QVariantMap{{"label", "Redis"}, {"description", "Fast, one more service to run"}, {"recommended", true}},
                                                                          QVariantMap{{"label", "Postgres"}, {"description", "Nothing new to run, slower at peak"}}}}}}},
                 QVariantMap{{"id", "ib_push"}, {"project_id", mw.pid}, {"thread_id", "h2"}, {"kind", "approval"}, {"created", now - 12 * min},
                             {"body", R"({"action":"push_branch","repo":"gateway","chat_branch":"sb/rate-limit","commit":"4c1e9a7b02d3"})"}}};
    b.m_automations = {QVariantMap{{"id", "au_1"}, {"project_id", mw.pid}, {"name", "Nightly dependency check"}, {"enabled", true}, {"cron", "0 3 * * *"}, {"tz", "Europe/Berlin"},
                                   {"task", "Check both lockfiles for known advisories and open a request for each fix."}, {"next", QVariantList{now + 540 * min}}},
                       QVariantMap{{"id", "au_2"}, {"project_id", mw.pid}, {"name", "Monday changelog"}, {"enabled", true}, {"cron", "0 9 * * 1"}, {"tz", "Europe/Berlin"},
                                   {"task", "Write the changelog from last week's merged pull requests."}, {"next", QVariantList{now + 4000 * min}}},
                       QVariantMap{{"id", "au_3"}, {"project_id", mw.pid}, {"name", "Broken link sweep"}, {"enabled", false}, {"cron", "0 6 1 * *"}, {"tz", "Europe/Berlin"},
                                   {"task", "Find broken links in the help pages."}}};
    b.m_machines = {QVariantMap{{"id", "local"}, {"name", "This machine"}, {"online", true}, {"state", "active"}, {"capacity", 4}, {"labels", QVariantList{}}, {"info", QVariantMap{{"cpus", 16}, {"memory_mb", 65536}}}},
                    QVariantMap{{"id", "m_2"}, {"name", "gpu-box"}, {"online", true}, {"state", "active"}, {"capacity", 2}, {"labels", QVariantList{"gpu"}},
                                {"info", QVariantMap{{"hostname", "atlas"}, {"cpus", 16}, {"memory_mb", 64512}}}}};
    QVariantList arts;
    int n = 0;
    for (const char *t : {"Checkout retry: what happened", "Gateway rate limits", "Session store comparison", "Product page redesign", "Release plan 4.2"})
        arts << QVariantMap{{"id", QString("ar_%1").arg(++n, 10, 10, QChar('0'))}, {"project_id", mw.pid}, {"thread_id", n % 2 ? "h1" : "h2"}, {"title", t},
                            {"kind", n % 3 ? "plan" : "markdown"}, {"version", n}, {"versions", n}, {"latest", n}, {"size", 2100 * n}, {"author", "h1"},
                            {"created", now - 900 * min}, {"updated", now - n * 47 * min}};
    b.m_artifacts = arts;
    mw.custom = [arts, &mw](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method != "GET") {
            out = "{}";
            return true;
        }
        const QString p = "/projects/" + mw.pid;
        if (r.path == p + "/skills") {
            out = R"([{"name":"release-notes","source":"project","description":"Write the release notes from merged pull requests","files":[{"path":"scripts/collect.sh","size":66,"text":true}]},
                          {"name":"code-review","source":"system","description":"Review a change against the whole codebase"}])";
        } else if (r.path.startsWith(p + "/skills/release-notes")) {
            if (r.path.contains("/files/"))
                out = "#!/bin/sh\nset -eu\ngh pr list --state merged --limit 50\n";
            else
                out = R"({"name":"release-notes","source":"project","description":"Write the release notes from merged pull requests","files":[{"path":"scripts/collect.sh","size":66,"text":true}],
                              "body":"# What to do\n\n1. Run `scripts/collect.sh`.\n2. Group the requests by area.\n3. Write one line for each.\n"})";
        } else if (r.path == p + "/memory") {
            out = R"(["RULES.md","MEMORY.md","notes/deploy.md","notes/testing.md","work/2026-12.md"])";
        } else if (r.path.startsWith(p + "/memory/") && r.path.endsWith(".md")) {
            out = R"({"content":"# Deploying\n\n- Deploys go out from `main` at 10:00 and 15:00.\n- The gateway goes first, then the shop.\n- Roll back with `make rollback`.\n"})";
        } else if (r.path == p + "/artifacts") {
            out = QJsonDocument(QJsonArray::fromVariantList(arts)).toJson();
        } else if (r.path.startsWith("/artifacts/ar_")) {
            QVariantMap a = arts.at(r.path.mid(11, 13).mid(3).toInt() - 1).toMap();
            a["content"] = "# " + a["title"].toString() + "\n\nThe retry loop sent the order twice when the gateway answered late.\n\n## What changes\n\n- One request id per checkout.\n- The gateway drops the second one.\n";
            out = QJsonDocument(QJsonObject::fromVariantMap(a)).toJson();
        } else if (r.path == "/mcp/catalog") {
            out = R"({"callback_port":33418,"presets":[{"id":"linear","name":"Linear","url":"https://mcp.linear.app/mcp","auth":["oauth"]},{"id":"github","name":"GitHub","url":"https://api.githubcopilot.com/mcp/","auth":["header"]},{"id":"sentry","name":"Sentry","url":"https://mcp.sentry.dev/mcp","auth":["oauth"]}]})";
        } else if (r.path == p + "/mcp") {
            out = R"({"servers":[{"id":"ms_1","name":"Jira","host":"mcp.atlassian.com","auth":"oauth","status":"connected","global_on":true,"project_id":"","enabled":true,"choice":"","allowed":2,"asked":2,"off":0,"tools":[
                          {"name":"getJiraIssue","title":"Get one issue","description":"","read_only":true,"policy":"allow"},{"name":"searchJiraIssuesUsingJql","title":"Search with JQL","description":"","read_only":true,"policy":"allow"},
                          {"name":"createJiraIssue","title":"Create an issue","description":"","read_only":false,"policy":"ask"},{"name":"transitionJiraIssue","title":"Move an issue","description":"","read_only":false,"destructive":true,"policy":"ask"}]},
                          {"id":"ms_2","name":"Sentry","host":"mcp.sentry.dev","auth":"oauth","status":"needs_auth","global_on":false,"project_id":"pj_one","enabled":true,"choice":"","allowed":0,"asked":0,"off":0,"tools":[]}]})";
        } else if (r.path == "/providers/pv/catalog") {
            QJsonArray ms;
            for (auto [id, name, ctx, in, ex, on] : std::initializer_list<std::tuple<const char *, const char *, int, double, double, bool>>{
                     {"anthropic/claude-opus-5.5", "Claude Opus 5.5", 1000000, 5, 25, true}, {"anthropic/claude-haiku-5", "Claude Haiku 5", 200000, 1, 5, true},
                     {"google/gemini-3-pro", "Gemini 3 Pro", 1000000, 2, 12, false}, {"mistral/large-3", "Mistral Large 3", 256000, 2, 6, false},
                     {"openai/gpt-5.5", "GPT-5.5", 400000, 1.25, 10, false}, {"qwen/qwen3-coder", "Qwen3 Coder", 256000, 0.3, 1.2, false},
                     {"x-ai/grok-4", "Grok 4", 256000, 3, 15, false}, {"z-ai/glm-5", "GLM 5", 200000, 0.6, 2.2, false}})
                ms << QJsonObject{{"id", id}, {"name", name}, {"context", ctx}, {"price_in", in}, {"price_out", ex}, {"enabled", on}, {"usable", true}, {"vision", in > 1}, {"reasoning", in > 1.5}};
            out = QJsonDocument(ms).toJson();
        } else if (r.path == "/machines/m_2/usage") {
            out = R"({"hostname":"atlas","os":"Arch Linux","kernel":"6.18.4-arch1-1","arch":"amd64","uptime_s":180000,"cpu":{"percent":23,"cores":16,"load":[1.85,1.75,1.30]},
                      "memory":{"used":31138512896,"total":67645734912,"available":35433480192,"swap_used":8375186227,"swap_total":67645734912},
                      "disks":[{"mount":"/","fs":"btrfs","roles":["system","docker"],"total":510027366400,"free":126701535232,"percent":74}],
                      "docker":{"chats":1,"containers":5,"images":8,"root":"/var/lib/docker"}})";
        } else
            return false;
        return true;
    };
    b.rebuildTree();
}

// One of the modals, opened as the app opens it: its popup, once it's in place
QObject *SwitchboardTests::openModal(MainWindowHarness &mw, QQuickWindow *w, const QString &key) {
    Backend &b = mw.backend;
    const char *name = nullptr;
    auto up = [&](const char *under) { QVERIFY2(QTest::qWaitFor([&] { QObject *o = w->findChild<QObject *>(under); return o && o->property("opened").toBool(); }), under); };
    if (key.startsWith("settings")) {
        winDo(w, qPrintable("settings.openTab(" + key.mid(9) + ")"));
        name = "settings";
    } else if (key.startsWith("project-")) {
        winDo(w, qPrintable("projectDlg.openFor(true); projectDlg.section = '" + key.mid(8) + "'"));
        name = "projectDlg";
    } else if (key == "new-project") {
        winDo(w, "projectDlg.openFor(false)");
        name = "projectDlg";
    } else if (key == "help") {
        winDo(w, "help.toggle()");
        name = "help";
    } else if (key == "skill-file") {
        winDo(w, "skillsDialog.open()");
        up("skillsDialog");
        QMetaObject::invokeMethod(w->findChild<QObject *>("skillsDialog")->findChild<QObject *>("skillFileViewer"), "showText",
                                  Q_ARG(QVariant, "release-notes/scripts/collect.sh"), Q_ARG(QVariant, "#!/bin/sh\nset -eu\ngh pr list --state merged --limit 50\n"));
        name = "skillFileViewer";
    } else if (key == "memory-note") {
        winDo(w, "memoryViewer.openFile('notes/deploy.md')");
        name = "memoryViewerPopup";
    } else if (key == "artifact") {
        b.openArtifact("ar_0000000001", 0, false, true);
        name = "artifactViewer";
    } else if (key == "confirm") {
        b.m_confirm.active = true;
        b.m_confirm.method = "POST";
        b.m_confirm.path = "/api/v1/backup/enable";
        b.m_confirm.purpose = "Turn backups on";
        emit b.confirmChanged();
        name = "confirmDialog";
    } else if (key == "approve") {
        b.m_secDevices = {QVariantMap{{"id", "dev_p"}, {"name", "Pixel 9"}}};
        b.m_approvals = {QVariantMap{{"id", "cf_1"}, {"device_id", "dev_p"}, {"method", "POST"}, {"path", "/api/v1/backup/enable"}, {"purpose", "Turn backups on"},
                                     {"status", "pending"}, {"created", QDateTime::currentMSecsSinceEpoch() - 90000}, {"expires_at", QDateTime::currentMSecsSinceEpoch() + 208000}}};
        emit b.approvalsChanged();
        name = "approvalRequest";
    } else if (key == "archive-delete") {
        winDo(w, "settings.openArchived('')");
        up("settings");
        QMetaObject::invokeMethod(w->findChild<QObject *>("archivedPane"), "ask", Q_ARG(QVariant, (QVariantList{QVariantMap{{"id", "h9"}, {"project_id", mw.pid}, {"title", "Old checkout spike"}, {"agents", 1}, {"artifacts", 2}, {"holds", QVariantMap{{"state", "clear"}}}}})));
        name = "archiveConfirm";
    } else if (key == "machine-usage") {
        winDo(w, "settings.openTab(4)");
        up("settings");
        QMetaObject::invokeMethod(w->findChild<QObject *>("machineSheet"), "show",
                                  Q_ARG(QVariant, (QVariantMap{{"id", "m_2"}, {"name", "gpu-box"}, {"online", true}, {"info", QVariantMap{{"hostname", "atlas"}}}})),
                                  Q_ARG(QVariant, "usage"));
        name = "machineSheet";
    } else if (key == "or-models") {
        winDo(w, "settings.openTab(0)");
        up("settings");
        QMetaObject::invokeMethod(w->findChild<QObject *>("orModels"), "show", Q_ARG(QVariant, "pv"));
        name = "orModels";
    } else if (key == "mcp-connect") {
        winDo(w, "settings.openTab(1)");
        up("settings");
        QMetaObject::invokeMethod(w->findChild<QObject *>("mcpConnect"), "openNew", Q_ARG(QVariant, ""));
        name = "mcpConnect";
    } else if (key == "mcp-tools") {
        winDo(w, "projectDlg.openFor(true); projectDlg.section = 'network'");
        up("projectDlg");
        QMetaObject::invokeMethod(w->findChild<QObject *>("mcpTools"), "openFor", Q_ARG(QVariant, mw.pid), Q_ARG(QVariant, "ms_1"));
        name = "mcpTools";
    } else if (key == "repo-picker") {
        winDo(w, "projectDlg.openFor(true)");
        QMetaObject::invokeMethod(w->findChild<QObject *>("repoPicker"), "open");
        name = "repoPicker";
    } else {
        static const QHash<QString, std::pair<const char *, const char *>> plain{
            {"pulls", {"pullsDialog.open()", "pullsDialog"}}, {"memory", {"memoryDialog.open()", "memoryDialog"}},
            {"skills", {"skillsDialog.open()", "skillsDialog"}}, {"artifacts", {"artifactsBrowser.open()", "artifactsBrowser"}},
            {"automations", {"automations.open()", "automations"}}, {"switcher", {"switcher.open()", "switcher"}}, {"actions", {"actions.open()", "actions"}}};
        const auto p = plain.value(key);
        if (!p.first)
            return nullptr;
        winDo(w, p.first);
        name = p.second;
    }
    QObject *m = w->findChild<QObject *>(name);
    if (m && m->metaObject()->indexOfProperty("opened") >= 0 && !QTest::qWaitFor([&] { return m->property("opened").toBool(); }, 5000))
        qWarning() << key << "didn't open";
    return m;
}

// Opt-in pictures of every modal at the window's usual and smallest size (SB_SHOTS: the
// folder, with SB_MODAL_SHOTS set). Nothing is sent.
void SwitchboardTests::modalShots() {
    const QString dir = qEnvironmentVariable("SB_SHOTS");
    if (dir.isEmpty() || qEnvironmentVariableIsEmpty("SB_MODAL_SHOTS"))
        QSKIP("set SB_SHOTS and SB_MODAL_SHOTS");
    const QString only = qEnvironmentVariable("SB_MODAL_SHOTS");
    for (const QSize size : {QSize(1440, 900), QSize(900, 560)})
        for (const char *k : {"confirm", "approve", "archive-delete", "pulls", "memory", "skills", "mcp-connect", "mcp-tools", "or-models", "skill-file",
                              "settings-0", "settings-1", "settings-5", "settings-3", "project-general", "project-models", "project-danger", "new-project", "automations",
                              "artifacts", "machine-usage", "help", "memory-note", "artifact", "repo-picker", "switcher", "actions"}) {
            const QString key(k);
            if (only != "1" && !only.split(",").contains(key))
                continue;
            MainWindowHarness mw;
            QVERIFY(mw.ready);
            seedModals(mw);
            WorkSeed work;
            work.serve(mw);
            std::unique_ptr<QQmlApplicationEngine> engine;
            QQuickWindow *w = mw.open(engine);
            QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
            w->resize(size);
            QTest::qWait(200);
            QObject *m = openModal(mw, w, key);
            QTest::qWait(900); // (its rows, and what moves)
            w->grabWindow().save(dir + QString("/%1-%2.png").arg(size.width()).arg(key));
            qInfo().noquote() << size.width() << key << (m ? m->property("width").toInt() : 0) << "x" << (m ? m->property("height").toInt() : 0);
        }
}

// A GlanceRow read once: by its own name, without the key that is off inside it.
QString SwitchboardTests::readOnce(QQuickItem *row) {
    QAccessibleInterface *ax = QAccessible::queryAccessibleInterface(row);
    if (!ax || ax->text(QAccessible::Name).trimmed().isEmpty()) return "a row without a name";
    for (int i = 0; i < ax->childCount(); ++i)
        if (ax->child(i) && ax->child(i)->object() && ax->child(i)->object()->property("beside").isValid())
            return ax->text(QAccessible::Name) + ": read twice";
    return {};
}

// A control to a screen reader (else at most a container).
bool SwitchboardTests::pressable(QQuickItem *i) {
    QAccessibleInterface *ax = QAccessible::queryAccessibleInterface(i);
    return ax && QList<QAccessible::Role>{QAccessible::Button, QAccessible::CheckBox, QAccessible::RadioButton}.contains(ax->role());
}

// Goes round a modal with Tab: what can be clicked or typed in (whatever its type) and
// wasn't reached, or how Tab left it. Empty when all is well.
QString SwitchboardTests::tabMisses(QQuickWindow *w, QQuickItem *body) {
    QSet<QQuickItem *> reached;
    QStringList order, missed, unseen, unnamed;
    auto tabAway = [&](Qt::Key key, Qt::KeyboardModifiers with) {
        QQuickItem *from = w->activeFocusItem();
        QTest::keyClick(w, key, with);
        if (from && !qmlContext(from)) // (a web page answers the key from its own process)
            (void)QTest::qWaitFor([&] { return w->activeFocusItem() != from; }, 3000);
    };
    for (int i = 0; i < 150; ++i) {
        tabAway(Qt::Key_Tab, {});
        QQuickItem *at = w->activeFocusItem();
        if (!at || !body->isAncestorOf(at))
            return "Tab left it (to " + QString(at ? at->metaObject()->className() : "nothing") + ") after " + order.join(" > ");
        bool hidden = at->width() <= 0 || at->height() <= 0 || !at->isVisible();
        for (QQuickItem *p = at; p && p != body; p = p->parentItem()) // (faded out, or in something folded)
            hidden |= p->opacity() < 0.05 || (p->clip() && (p->width() < 1 || p->height() < 1));
        if (hidden)
            return QString("Tab stops on something unseen (%1 %2 %3x%4, in %5) after ").arg(at->metaObject()->className(), at->objectName()).arg(at->width()).arg(at->height()).arg(at->parentItem()->objectName()) + order.join(" > ");
        if (reached.contains(at) && i > 2 * reached.size())
            break;
        if (at->property("beside").isValid() && !reached.contains(at)) { // (what a screen reader says there)
            QAccessibleInterface *ax = QAccessible::queryAccessibleInterface(at);
            const QString said = ax ? ax->text(QAccessible::Name).trimmed() : QString();
            const bool box = ax && (ax->role() == QAccessible::CheckBox || ax->role() == QAccessible::RadioButton);
            if (said.isEmpty() || !(box || ax->role() == QAccessible::Button) || !said.contains(at->parentItem()->property("title").toString())
                || (at->parentItem()->property("title").isValid() && pressable(at->parentItem())) // (a project choice said twice; rows that name themselves still are)
                || box != ax->actionInterface()->actionNames().contains(QAccessibleActionInterface::toggleAction()))
                unnamed << QString("\"%1\" [%2]").arg(textsIn(at->parentItem()).simplified().left(40), qmlContext(at->parentItem()) ? qmlContext(at->parentItem())->baseUrl().fileName() : QString());
        }
        // (seen where it is: the ring, or the cursor of what's typed in)
        bool shown = at->property("cursorPosition").isValid();
        const QObject *theme = qmlContext(body)->contextProperty("theme").value<QObject *>();
        const QColor accent(theme->property("accent").toString()), strong(theme->property("strong").toString());
        QList<QQuickItem *> nearby = QList<QQuickItem *>{at} + at->findChildren<QQuickItem *>() + at->childItems();
        if (at->parentItem())
            nearby += at->parentItem()->childItems();
        if (!qmlContext(at)) // (a web page's view is made in C++, one level down)
            nearby += at->parentItem()->parentItem()->childItems();
        for (QQuickItem *near : std::as_const(nearby)) {
            const QColor line = QQmlProperty(near, "border.color").read().value<QColor>();
            const bool bordered = line.isValid() && QQmlProperty(near, "border.width").read().toReal() > 0 && line.alphaF() > 0.5
                                  && (line.rgb() == accent.rgb() || line.rgb() == strong.rgb());
            shown |= near->isVisible() && (bordered || QString(near->metaObject()->className()).startsWith("FocusRing"));
        }
        if (!shown && !reached.contains(at))
            unseen << QString("%1 \"%2\" %3 [%4]").arg(at->metaObject()->className(), textsIn(at).simplified().left(40), at->objectName(), qmlContext(at) ? qmlContext(at)->baseUrl().fileName() : QString());
        reached << at;
        // (the arrows go on from a list's current row)
        for (QQuickItem *p = at; p && p != body; p = p->parentItem())
            if (QQuickItem *row = p->inherits("QQuickListView") ? p->property("currentItem").value<QQuickItem *>() : nullptr; row && (row == at || row->isAncestorOf(at)))
                reached << p;
        order << QString(at->metaObject()->className()).section("_QMLTYPE_", 0, 0) + ":" + at->property("text").toString().left(20);
    }
    int found = 0;
    std::function<void(QQuickItem *)> go = [&](QQuickItem *parent) {
        for (QQuickItem *c : parent->childItems()) {
            if (!c->isVisible() || !c->isEnabled() || c->width() <= 0 || c->height() <= 0)
                continue;
            bool uses = c->property("cursorPosition").isValid() && c->property("readOnly").isValid() && !c->property("readOnly").toBool();
            for (QObject *o : c->findChildren<QObject *>(Qt::FindDirectChildrenOnly))
                uses |= o->inherits("QQuickTapHandler") && o->property("enabled").toBool();
            if (uses) {
                ++found;
                // (itself, a part of it, or the control it's a part of; a diff's lines go by its cursor)
                if (std::none_of(reached.begin(), reached.end(), [&](QQuickItem *r) { return r == c || (c->objectName() == "diffLine" && r->objectName() == "diffKeys") || c->isAncestorOf(r) || r->isAncestorOf(c); }))
                    missed << QString("%1 \"%2\" %3 [%4]").arg(c->metaObject()->className(), textsIn(c).simplified().left(40), c->objectName(), qmlContext(c) ? qmlContext(c)->baseUrl().fileName() : QString());
            }
            go(c);
        }
    };
    go(body);
    QSet<QQuickItem *> back, comes; // (and the other way round; some show only on the row the keyboard is on)
    for (int i = 0; i < 150; ++i) {
        tabAway(Qt::Key_Backtab, Qt::ShiftModifier);
        back << w->activeFocusItem();
        for (QQuickItem *r : std::as_const(reached))
            if (!r->isVisible())
                comes << r;
    }
    for (QQuickItem *r : std::as_const(reached))
        if (!comes.contains(r) && !back.contains(r) && !r->inherits("QQuickListView"))
            missed << "(Shift+Tab) " + QString(r->metaObject()->className()) + " " + textsIn(r).simplified().left(40) + " " + r->objectName();
    if (!unseen.isEmpty())
        return "no ring on " + unseen.join(", ");
    if (!unnamed.isEmpty())
        return "no name or role for " + unnamed.join(", ");
    return !found ? QString("nothing to press in it") : missed.isEmpty() ? QString() : "Tab misses " + missed.join(", ") + " (went " + order.join(" > ") + ")";
}

// A row without a name of its own is read by its words, before the keyboard is on it too;
// one that is off does nothing when a screen reader presses it.
void SwitchboardTests::keyPressSaysWhatItsRowShows() {
    QmlHarness h(400, 200);
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport Switchboard\nRectangle { width: 400; height: 200; property int hits: 0;"
                    " Item { width: 300; height: 40;"
                    " Row { Text { text: \"if a < b and c > d\" } Text { textFormat: Text.StyledText; text: \"<b>Tom &amp;amp; Jerry</b> &lt;3\" } Text { visible: false; text: \"unseen\" } }"
                    " KeyPress { objectName: \"key\"; enabled: false; onPressed: parent.parent.hits++ } }"
                    " Item { y: 50; width: 300; height: 40; Accessible.role: Accessible.CheckBox; Accessible.checkable: true; TextEdit { textFormat: TextEdit.RichText; text: \"typed\" } Text { text: \"Tick\" }"
                    " KeyPress { objectName: \"box\"; enabled: false; onPressed: parent.parent.hits++ } } }"),
             qPrintable(h.warnings.join("\n")));
    QVERIFY2(h.find("key"), qPrintable(h.warnings.join("\n")));
    QAccessibleInterface *ax = QAccessible::queryAccessibleInterface(h.find("key"));
    QVERIFY(ax && ax->actionInterface());
    QCOMPARE(ax->text(QAccessible::Name), QString("if a < b and c > d, Tom &amp; Jerry <3"));
    ax->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QCOMPARE(h.view.rootObject()->property("hits").toInt(), 0);
    h.find("key")->setProperty("enabled", true);
    ax->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QCOMPARE(h.view.rootObject()->property("hits").toInt(), 1);
    QVERIFY(h.find("box"));
    ax = QAccessible::queryAccessibleInterface(h.find("box"));
    QVERIFY(ax && ax->actionInterface());
    QCOMPARE(ax->text(QAccessible::Name), QString("Tick"));
    ax->actionInterface()->doAction(QAccessibleActionInterface::toggleAction());
    QCOMPARE(h.view.rootObject()->property("hits").toInt(), 1);
    h.find("box")->setProperty("enabled", true);
    ax->actionInterface()->doAction(QAccessibleActionInterface::toggleAction());
    QCOMPARE(h.view.rootObject()->property("hits").toInt(), 2);
}

// Every modal at two window sizes: its width goes by what it holds, its height by its content
// (never past 720 px or the window's margins), Tab goes round every control and never leaves,
// and Esc closes it; Esc on Approve answers nothing.
void SwitchboardTests::modalsShareOneFrame_data() {
    QTest::addColumn<QString>("key");
    QTest::addColumn<int>("width");  // (at 1440; a smaller window leaves 24 px a side)
    QTest::addColumn<int>("height"); // (0: by its content)
    const std::initializer_list<std::tuple<const char *, int, int>> all{
        {"confirm", 440, 0}, {"approve", 440, 0}, {"archive-delete", 440, 0}, {"pulls", 640, 0}, {"memory", 640, 0}, {"skills", 640, 240},
        {"mcp-connect", 640, 0}, {"mcp-tools", 640, 0}, {"or-models", 640, 0}, {"skill-file", 640, 240}, {"project-danger", 960, 600},
        {"new-project", 960, 600}, {"artifacts", 960, 0}, {"machine-usage", 960, 684}, {"help", 960, 0}, {"memory-note", 960, 0}, {"artifact", 1392, 852}};
        // (Settings and Automations are main-area pages now, not modals: settingsAndAutomationsArePages)
    for (auto [key, width, height] : all)
        QTest::newRow(key) << QString(key) << width << height;
}

void SwitchboardTests::modalsShareOneFrame() {
    QFETCH(QString, key);
    QFETCH(int, width);
    QFETCH(int, height);
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedModals(mw);
    WorkSeed work;
    work.serve(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    QObject *m = openModal(mw, w, key);
    QVERIFY(m && m->property("opened").toBool());
    auto size = [&] { return QSize(m->property("width").toInt(), m->property("height").toInt()); };
    const bool small = width == 440, viewer = key == "artifact";
    QTRY_COMPARE(size().width(), width);
    if (height > 0)
        QTRY_COMPARE(size().height(), height);
    QTRY_VERIFY2(size().height() <= (viewer ? 852 : 720), qPrintable(QString::number(size().height())));
    w->resize(900, 560);
    QTRY_COMPARE(size().width(), qMin(width, 900 - 48));
    QTRY_VERIFY2(size().height() <= 560 - 48, qPrintable(QString::number(size().height())));
    QTRY_VERIFY(m->property("y").toReal() >= 24 && m->property("y").toReal() + m->property("height").toReal() <= 560 - 24);

    auto *body = m->property("contentItem").value<QQuickItem *>();
    QVERIFY(body);
    if (key == "approve") { // (its answers wait a moment, against a key meant for something else)
        QTRY_VERIFY(m->property("armed").toBool());
        m->setProperty("armed", false); // that moment again, for as long as this takes
        QTest::keyClick(w, Qt::Key_Return);
        QTest::keyClick(w, Qt::Key_Space);
        QTest::qWait(200);
        QVERIFY(m->property("opened").toBool());
        m->setProperty("armed", true);
    }
    QTRY_VERIFY2(w->activeFocusItem() && body->isAncestorOf(w->activeFocusItem()), "the modal didn't take the keyboard");
    QVERIFY(still(w, body));
    QCOMPARE(tabMisses(w, body), QString());
    if (key == "or-models") { // a model is ticked on and off, also by a screen reader
        for (int i = 0; i < 60 && !w->activeFocusItem()->property("beside").isValid(); ++i)
            QTest::keyClick(w, Qt::Key_Tab);
        QAccessibleInterface *ax = QAccessible::queryAccessibleInterface(w->activeFocusItem());
        QVERIFY(ax && ax->role() == QAccessible::CheckBox);
        QVERIFY(!pressable(w->activeFocusItem()->parentItem())); // (once, not the row too)
        const bool was = ax->state().checked;
        for (const bool now : {!was, was}) {
            ax->actionInterface()->doAction(QAccessibleActionInterface::toggleAction());
            QTRY_COMPARE(bool(ax->state().checked), now);
        }
    }

    // a click outside: nothing on a small one; the others hold nothing here, so they close
    const bool nested = QStringList{"mcp-connect", "mcp-tools", "or-models", "skill-file", "machine-usage"}.contains(key);
    QTest::mouseClick(w, Qt::LeftButton, {}, QPoint(8, 8));
    if (small) {
        QTest::qWait(250);
        QVERIFY(m->property("opened").toBool());
        QTest::keyClick(w, Qt::Key_Escape);
    }
    QTRY_VERIFY(!m->property("visible").toBool());
    if (key == "approve") {
        QCOMPARE(mw.host.count("POST", "/auth/confirmations/cf_1/answer"), 0);
    }
    if (!small && !nested) { // Esc
        m = openModal(mw, w, key);
        QVERIFY(m && m->property("opened").toBool());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!m->property("visible").toBool());
    }
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Tab also reaches everything on every page of the ones with pages, and in the forms.
void SwitchboardTests::modalPagesReachedByTab() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedModals(mw);
    const auto machines = mw.backend.m_machines;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    QStringList wrong;
    auto check = [&](const char *dialog, const QString &open, const QString &what) {
        winDo(w, open.toUtf8().constData());
        if (!QTest::qWaitFor([&] { QObject *o = w->findChild<QObject *>(dialog); return o && o->property("opened").toBool(); })) { wrong << what + ": didn't open"; return; }
        QObject *m = w->findChild<QObject *>(dialog);
        // (Settings and Automations are pages now: no contentItem, and Tab may leave to the
        //  sidebar — they settle and take the keyboard, but the modal Tab-walk doesn't apply)
        if (QString(dialog) == "settings" || QString(dialog) == "automations") {
            auto *body = qobject_cast<QQuickItem *>(m);
            if (!still(w, body)) { wrong << what + ": never settled"; return; }
            if (!(body == w->activeFocusItem() || body->isAncestorOf(w->activeFocusItem()))) wrong << what + ": didn't take the keyboard";
            return;
        }
        if (!still(w, m->property("contentItem").value<QQuickItem *>())) { wrong << what + ": never settled"; return; }
        if (const QString miss = tabMisses(w, m->property("contentItem").value<QQuickItem *>()); miss != "")
            wrong << what + ": " + miss;
    };
    for (int tab = 0; tab <= 11; ++tab)
        check("settings", QString("settings.openTab(%1)").arg(tab), QString("Settings %1").arg(tab));
    winDo(w, "settings.close(); projectDlg.openFor(true)"); // (one closes as the next opens: it keeps the keyboard)
    for (const char *section : {"general", "image", "environment", "models", "permissions", "network", "machines", "automations", "resources"})
        check("projectDlg", QString("projectDlg.section = '%1'").arg(section), QString("Project ") + section);
    // in a narrow window every row still says what it is
    w->resize(900, 560);
    mw.backend.m_project["repo_problems"] = QVariantMap{{"shop-web", "Not on the list"}};
    mw.backend.m_project["repo_mirrors"] = QVariantMap{{"shop-web", QVariantMap{{"state", "missing"}, {"message", "gone"}}}};
    mw.backend.m_project["secrets"] = QVariantList{QVariantMap{{"name", "NPM_REGISTRY_TOKEN"}, {"scope", "runtime"}}};
    emit mw.backend.projectChanged();
    mw.backend.m_machines = machines; // (Settings asked the server for them)
    emit mw.backend.machinesChanged();
    std::function<void(QQuickItem *, QList<QQuickItem *> &)> under = [&](QQuickItem *item, QList<QQuickItem *> &out) {
        for (QQuickItem *c : item->childItems())
            if (c->isVisible()) {
                out << c;
                under(c, out);
            }
    };
    for (const char *section : {"general", "image", "environment", "network", "machines", "automations"}) {
        winDo(w, QString("projectDlg.section = '%1'").arg(section).toUtf8().constData());
        QVERIFY(still(w, w->findChild<QObject *>("projectDlg")->property("contentItem").value<QQuickItem *>()));
        mw.shot(w, QString("narrow-") + section);
        int rows = 0;
        QList<QQuickItem *> all;
        under(w->findChild<QObject *>("projectDlg")->property("contentItem").value<QQuickItem *>(), all);
        for (QQuickItem *row : std::as_const(all)) {
            if (!row->property("subtitleWraps").isValid() || row->property("title").toString().isEmpty())
                continue;
            ++rows;
            QList<QQuickItem *> parts;
            under(row, parts);
            for (QQuickItem *t : std::as_const(parts))
                if (t->property("text") == row->property("title") && t->width() < std::min(t->implicitWidth(), 90.0))
                    wrong << QString("%1: no room for \"%2\" (%3 px)").arg(section, row->property("title").toString()).arg(t->width());
        }
        if (!rows)
            wrong << QString(section) + ": no rows";
    }
    w->resize(1440, 900);
    winDo(w, "projectDlg.close()");
    check("automations", "automations.open()", "Automations");
    winDo(w, "automations.close()");
    check("skillsDialog", "skillsDialog.open(); skillsEditor.create()", "New skill");
    // (typed straight through with Tab: a space in the instructions presses nothing)
    winDo(w, "skillsEditor.create()");
    QVERIFY(still(w, w->findChild<QObject *>("skillsDialog")->property("contentItem").value<QQuickItem *>()));
    for (const char *text : {"notes", "Writes notes", "version", "First run"}) {
        for (const char *c = text; *c; ++c)
            QTest::keyClick(w, *c);
        QTest::keyClick(w, Qt::Key_Tab);
    }
    QStringList typed;
    for (QQuickItem *i : w->findChild<QObject *>("skillsDialog")->findChildren<QQuickItem *>())
        if (i->isVisible() && i->property("cursorPosition").isValid() && !i->property("readOnly").toBool())
            typed << i->property("text").toString();
    QCOMPARE(typed, (QStringList{"notes", "Writes notes", "version", "First run# What to do\n\n"})); // (before the template it starts with)
    winDo(w, "skillsEditor.mode = 'list'; skillsDialog.close()");
    QObject *memory = openModal(mw, w, "memory-note");
    QVERIFY(memory);
    winDo(w, "memoryViewer.startEdit()");
    check("memoryViewerPopup", "", "Memory note, edited");
    winDo(w, "memoryViewer.cancelEdit(); memoryViewer.close()");
    QObject *artifact = openModal(mw, w, "artifact");
    QVERIFY(artifact);
    artifact->property("panel").value<QObject *>()->setProperty("editing", true);
    check("artifactViewer", "", "Artifact, edited");
    artifact->property("panel").value<QObject *>()->setProperty("editing", false);
    winDo(w, "artifactViewer.close()");
    // the help holds nothing to press but its X: the arrows and Page Down scroll it
    w->resize(900, 560);
    QObject *help = openModal(mw, w, "help");
    QVERIFY(help);
    QVariant view;
    QMetaObject::invokeMethod(help, "scroller", Q_RETURN_ARG(QVariant, view));
    auto *scroller = view.value<QQuickItem *>();
    QVERIFY(scroller);
    QTest::keyClick(w, Qt::Key_Down);
    QTRY_COMPARE(scroller->property("contentY").toReal(), 60.0);
    QTest::keyClick(w, Qt::Key_End);
    QTRY_COMPARE(scroller->property("contentY").toReal(), scroller->property("contentHeight").toReal() - scroller->height());
    winDo(w, "help.close(); settings.openTab(0)"); // (its panes scroll themselves)
    QTRY_VERIFY(w->findChild<QObject *>("settings")->property("opened").toBool());
    QVERIFY(still(w, qobject_cast<QQuickItem *>(w->findChild<QObject *>("settings"))));
    QMetaObject::invokeMethod(w->findChild<QObject *>("settings"), "scroller", Q_RETURN_ARG(QVariant, view));
    scroller = view.value<QQuickItem *>();
    QVERIFY(scroller);
    QTest::keyClick(w, Qt::Key_End);
    QTRY_VERIFY(scroller->property("atYEnd").toBool());
    QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join("\n")));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// What a modal opened (another one, a menu) gives the keyboard back to the control that had it.
void SwitchboardTests::modalsGiveTheFocusBack() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedModals(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(900, 560);
    auto tabTo = [&](const std::function<bool(QQuickItem *)> &is) {
        for (int i = 0; i < 300; ++i) {
            QTest::keyClick(w, Qt::Key_Tab);
            if (w->activeFocusItem() && is(w->activeFocusItem()))
                return w->activeFocusItem();
        }
        return static_cast<QQuickItem *>(nullptr);
    };
    auto isOpen = [&](const char *name) { QObject *o = w->findChild<QObject *>(name); return o && o->property("opened").toBool(); };
    auto shut = [&](const char *name) { return !w->findChild<QObject *>(name)->property("visible").toBool(); };

    // a confirmation over Project settings
    winDo(w, "projectDlg.openFor(true)");
    QTRY_VERIFY(isOpen("projectDlg"));
    winDo(w, "projectDlg.section = 'danger'");
    QVERIFY(still(w, w->findChild<QObject *>("projectDlg")->property("contentItem").value<QQuickItem *>()));
    QQuickItem *opener = tabTo([](QQuickItem *i) { return i->objectName() == "projectDelete"; });
    QVERIFY(opener);
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_VERIFY(isOpen("projectDeleteAsk"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(shut("projectDeleteAsk"));
    QTRY_COMPARE(w->activeFocusItem(), opener);
    const auto rings = opener->findChildren<QQuickItem *>();
    QVERIFY(std::any_of(rings.begin(), rings.end(), [](QQuickItem *i) { return i->isVisible() && QString(i->metaObject()->className()).startsWith("FocusRing"); }));
    winDo(w, "projectDlg.close()");
    QTRY_VERIFY(shut("projectDlg"));

    // the keyboard lost to the window goes to the modal on top, not to the one under it
    for (auto [key, top, under] : std::initializer_list<std::tuple<const char *, const char *, const char *>>{{"mcp-connect", "mcpConnect", "settings"}, {"mcp-tools", "mcpTools", "projectDlg"}}) {
        QVERIFY2(openModal(mw, w, key), key);
        QTRY_VERIFY2(isOpen(top) && isOpen(under), key);
        auto *in = w->findChild<QObject *>(top)->property("contentItem").value<QQuickItem *>();
        QTRY_VERIFY2(in->isAncestorOf(w->activeFocusItem()), key);
        QVERIFY2(still(w, in), key);
        winDo(w, "win.contentItem.forceActiveFocus()");
        QVERIFY2(!in->isAncestorOf(w->activeFocusItem()), key);
        QTRY_VERIFY2(in == w->activeFocusItem() || in->isAncestorOf(w->activeFocusItem()), key);
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY2(shut(top), key);
        QVERIFY2(isOpen(under), key);
        winDo(w, QString("%1.close()").arg(under).toUtf8().constData());
        QTRY_VERIFY2(shut(under), key);
    }

    // a note over Memory
    winDo(w, "memoryDialog.open()");
    QTRY_VERIFY(isOpen("memoryDialog"));
    QVERIFY(tabTo([](QQuickItem *i) { return textsIn(i->parentItem()).startsWith("RULES.md"); }));
    QTest::keyClick(w, Qt::Key_Down);
    QTest::keyClick(w, Qt::Key_Down);
    opener = w->activeFocusItem();
    QVERIFY(textsIn(opener->parentItem()).contains("deploy.md"));
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_VERIFY(isOpen("memoryViewerPopup"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(shut("memoryViewerPopup"));
    QTRY_COMPARE(w->activeFocusItem(), opener);
    winDo(w, "memoryDialog.close()");
    QTRY_VERIFY(shut("memoryDialog"));

    // a skill, opened from its row: the row's page went, and the arrows scroll the skill's
    winDo(w, "skillsDialog.open()");
    QTRY_VERIFY(isOpen("skillsDialog"));
    QObject *skills = w->findChild<QObject *>("skillsDialog");
    QVERIFY(tabTo([](QQuickItem *i) { return QString(i->metaObject()->className()).startsWith("KeyPress") && textsIn(i->parentItem()).contains("/"); }));
    winDo(w, "skillsEditor.open = { name: 'release-notes', description: '', source: 'project', body: 'A line of the skill.\\n\\n'.repeat(80) }; skillsEditor.mode = 'view'");
    QVariant view;
    QTRY_VERIFY(QMetaObject::invokeMethod(skills, "scroller", Q_RETURN_ARG(QVariant, view)) && view.value<QQuickItem *>());
    auto *page = view.value<QQuickItem *>();
    QTRY_VERIFY(!QString(w->activeFocusItem()->metaObject()->className()).startsWith("KeyPress")); // (the list faded out)
    const qreal at = page->property("contentY").toReal();
    QTest::keyClick(w, Qt::Key_Down);
    QTRY_COMPARE(page->property("contentY").toReal(), at + 60);
    winDo(w, "skillsDialog.close()");
    QTRY_VERIFY(shut("skillsDialog"));

    // the menu of an automation; Delete on its row arms the deletion, Delete again does it
    winDo(w, "automations.open()");
    QTRY_VERIFY(isOpen("automations"));
    opener = nullptr;
    for (int i = 0; i < 300 && !opener; ++i) {
        QTest::keyClick(w, Qt::Key_Tab);
        if (w->activeFocusItem() && w->activeFocusItem()->property("icon").toString() == "ellipsis")
            opener = w->activeFocusItem();
    }
    QVERIFY(opener);
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_VERIFY(isOpen("automationMoreMenu"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(shut("automationMoreMenu"));
    QTRY_COMPARE(w->activeFocusItem(), opener);
    QVERIFY(tabTo([](QQuickItem *i) { return textsIn(i).contains("Nightly dependency check"); }));
    QStringList deleted;
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &) { if (r.method == "DELETE") deleted << r.path; return false; };
    QTest::keyClick(w, Qt::Key_Delete);
    QTRY_VERIFY(isOpen("automationMoreMenu"));
    QTest::qWait(600); // (sooner, it would be a double press)
    QCOMPARE(deleted, QStringList());
    QTest::keyClick(w, Qt::Key_Delete);
    QTRY_COMPARE(deleted.size(), 1);
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Up and Down go through a list longer than its view in the order on screen, there and back,
// though it remakes its rows as it scrolls; Tab takes it as one stop. A form that opens has
// the keyboard in its field.
void SwitchboardTests::modalListsAndFormsTakeTheKeyboard() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedModals(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(900, 560);
    const auto seeded = mw.custom;
    mw.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (!r.path.section('?', 0, 0).endsWith("/skills"))
            return seeded && seeded(r, status, body);
        QJsonArray list;
        for (int i = 0; i < 40; ++i)
            list << QJsonObject{{"name", QString("skill-%1").arg(i, 2, 10, QChar('0'))}, {"description", "x"}, {"source", "project"}};
        body = QJsonDocument(list).toJson();
        return true;
    };
    winDo(w, "skillsDialog.open()");
    QObject *skills = w->findChild<QObject *>("skillsDialog");
    QTRY_VERIFY(skills->property("opened").toBool());
    QTRY_VERIFY(textsIn(skills->property("contentItem").value<QQuickItem *>()).contains("/skill-00"));
    auto row = [&] {
        QQuickItem *at = w->activeFocusItem();
        if (!at || !QString(at->metaObject()->className()).startsWith("KeyPress"))
            return QString("elsewhere");
        QQuickItem *list = at->parentItem();
        while (list && !list->inherits("QQuickListView"))
            list = list->parentItem();
        const QRectF r = at->mapRectToItem(list, at->boundingRect());
        if (!list || r.top() < -1 || r.bottom() > list->height() + 1)
            return QString("out of view");
        const QString text = textsIn(at->parentItem());
        return text.mid(text.indexOf("/skill-") + 7, 2);
    };
    for (int i = 0; i < 10 && row() == "elsewhere"; ++i)
        QTest::keyClick(w, Qt::Key_Tab);
    QTRY_COMPARE(row(), QString("00"));
    for (int i = 1; i < 40; ++i) {
        QTest::keyClick(w, Qt::Key_Down);
        QTRY_COMPARE(row(), QString("%1").arg(i, 2, 10, QChar('0')));
    }
    QTest::keyClick(w, Qt::Key_Down); // (the last one stays)
    QTRY_COMPARE(row(), QString("39"));
    for (int i = 38; i >= 0; --i) {
        QTest::keyClick(w, Qt::Key_Up);
        QTRY_COMPARE(row(), QString("%1").arg(i, 2, 10, QChar('0')));
    }
    QTest::keyClick(w, Qt::Key_Tab);
    QCOMPARE(row(), QString("elsewhere"));
    QTest::keyClick(w, Qt::Key_Backtab, Qt::ShiftModifier);
    QTRY_COMPARE(row(), QString("00"));

    for (const char *form : {"skillsEditor.create()", "skillsEditor.startImport()",
                             "skillsEditor.open = { name: 'skill-00', description: 'x', source: 'project', body: '' }; skillsEditor.edit(false)"}) {
        winDo(w, "skillsEditor.mode = 'list'");
        QVERIFY(still(w, skills->property("contentItem").value<QQuickItem *>()));
        winDo(w, form);
        for (int k = 0; k < 5; ++k) { // (while it fades in, and after)
            QTest::keyClick(w, Qt::Key_A);
            QTest::qWait(100);
        }
        QCOMPARE(w->activeFocusItem()->property("text").toString(), QString("aaaaa"));
    }
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// A request opened from the list: each of its tabs by keyboard, a file of its changes among
// them, and back to the row it was opened from. Skills' search has the keyboard as it shows.
void SwitchboardTests::modalPullRequestByKeyboard() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedModals(mw);
    mw.backend.m_server.insert("pull_preview", true);
    mw.backend.m_server.insert("pull_review", true);
    const QString head(40, 'a');
    QString far = "@@ -1,120 +1,120 @@"; // (further than the list keeps rows made)
    for (int i = 1; i <= 120; ++i)
        far += QString("\n line %1").arg(i);
    const auto seeded = mw.custom;
    bool drafts = true;
    mw.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.path.contains("/pulls/") && r.path.endsWith("/preview")) {
            out = QJsonDocument(QJsonObject{{"repo", "shop-web"}, {"number", 212}, {"kind", "pull_request"}, {"title", "Checkout: stop the flaky retry"}, {"state", "open"},
                      {"draft", false}, {"branch", "sb/retry"}, {"base", "main"}, {"head_sha", head}, {"description_html", "<p>Stops it.</p>"}, {"additions", 24}, {"deletions", 0},
                      {"changed_files", 24}, {"files_truncated", false}, {"url", "https://example.invalid/pull/212"}, {"fetched", QDateTime::currentMSecsSinceEpoch()},
                      {"commits", QJsonArray{QJsonObject{{"sha", head}, {"title", "Stop it"}, {"author", "sb-agent"}}}}, {"files", QJsonArray{}},
                      {"checks", QJsonObject{{"state", "passing"}, {"runs", QJsonArray{QJsonObject{{"name", "build"}, {"status", "passing"}, {"seconds", 61}}}}}},
                      {"reviews", QJsonArray{}}, {"threads", QJsonArray{}}, {"unresolved", 0}, {"related", QJsonArray{}}, {"comments", QJsonArray{}}, {"comment_as", "mara"},
                      {"agent", QJsonObject{{"thread_id", "h1"}, {"title", "Fix the login form"}, {"status", "idle"}, {"advisor", "none"}}},
                      {"gates", QJsonArray{QJsonObject{{"key", "open"}, {"ok", true}, {"label", "Open"}}}}, {"mergeable", true}, {"blocked", ""}}).toJson();
            return true;
        }
        if (r.path.contains("/pulls/") && r.path.endsWith("/diff")) {
            QJsonArray files;
            for (int i = 0; i < 24; ++i)
                files << QJsonObject{{"path", QString("src/file-%1.ts").arg(i, 2, 10, QChar('0'))}, {"old_path", ""}, {"status", "modified"}, {"additions", 1}, {"deletions", 0},
                                     {"patch", i == 1 ? far : QString("@@ -1 +1,2 @@\n x\n+y")}, {"omitted", ""}};
            out = QJsonDocument(QJsonObject{{"head_sha", head}, {"files_truncated", false}, {"files", files}}).toJson();
            return true;
        }
        if (r.path == "/threads/h1/changes") { // (at the request's commit: its lines take comments)
            out = QJsonDocument(QJsonArray{QJsonObject{{"repo", "shop-web"}, {"branch", "sb/retry"}, {"base", "main"}, {"head", head}, {"commits", QJsonArray{"a b"}},
                      {"files", QJsonArray{QJsonObject{{"path", "src/file-00.ts"}, {"added", 1}, {"removed", 0}, {"patch", "@@ -1 +1,2 @@\n x\n+y"}},
                                           QJsonObject{{"path", "src/file-01.ts"}, {"added", 0}, {"removed", 0}, {"patch", far}}}}}}).toJson();
            return true;
        }
        if (r.path.contains("/review") && (r.method == "DELETE" || r.method == "POST")) { // (deleted, discarded or sent)
            drafts = false;
            out = "{}";
            return true;
        }
        if (r.method == "GET" && r.path.endsWith("/review")) {
            QJsonArray said;
            for (auto [id, line, state] : std::initializer_list<std::tuple<const char *, int, const char *>>{{"rc_1", 1, "open"}, {"rc_2", 2, "draft"}})
                if (drafts || strcmp(state, "draft"))
                    said << QJsonObject{{"id", id}, {"repo", "shop-web"}, {"path", "src/file-00.ts"}, {"side", "new"}, {"line_start", line}, {"line_end", line},
                                    {"commit", head}, {"state", state}, {"body", "Why twice?"}, {"replies", QJsonArray{}}, {"created", QDateTime::currentMSecsSinceEpoch()}};
            for (int line : {60, 3, 118, 900}) // (the last one is on no line here: it sits at the end)
                said << QJsonObject{{"id", QString("rc_l%1").arg(line)}, {"repo", "shop-web"}, {"path", "src/file-01.ts"}, {"side", "new"}, {"line_start", line}, {"line_end", line},
                                    {"commit", head}, {"state", "open"}, {"outdated", line == 900}, {"body", QString("On %1").arg(line)}, {"replies", QJsonArray{}}, {"created", QDateTime::currentMSecsSinceEpoch()}};
            out = QJsonDocument(QJsonObject{{"comments", said}}).toJson();
            return true;
        }
        if (r.path.contains("/memory-search")) { // ("step": eight others before the ones "gateway" has)
            QJsonArray hits;
            for (int i = r.query.contains("step") ? 0 : 8; i < 18; ++i)
                hits << QJsonObject{{"path", QString("notes/topic-%1.md").arg(i, 2, 10, QChar('0'))}, {"heading", "Steps"}, {"text", "One line of it."}};
            out = QJsonDocument(hits).toJson();
            return true;
        }
        if (r.path.endsWith("/skills")) {
            QJsonArray list;
            for (int i = 0; i < 12; ++i)
                list << QJsonObject{{"name", QString("skill-%1").arg(i)}, {"description", "x"}, {"source", "project"}};
            out = QJsonDocument(list).toJson();
            return true;
        }
        return seeded && seeded(r, status, out);
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(900, 560);
    winDo(w, "pullsDialog.open()");
    QObject *pulls = w->findChild<QObject *>("pullsDialog");
    QTRY_VERIFY(pulls->property("opened").toBool());
    auto *body = pulls->property("contentItem").value<QQuickItem *>();
    auto onRow = [&] { return QString(w->activeFocusItem()->metaObject()->className()).startsWith("KeyPress") && textsIn(w->activeFocusItem()->parentItem()).contains("Checkout: stop the flaky retry"); };
    for (int i = 0; i < 20 && !onRow(); ++i)
        QTest::keyClick(w, Qt::Key_Tab);
    QVERIFY(onRow());
    QQuickItem *opener = w->activeFocusItem();
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_VERIFY(w->findChild<QObject *>("pullDetail"));
    QObject *pd = w->findChild<QObject *>("pullDetail");
    QTRY_VERIFY(!pd->property("pv").isNull());
    QStringList wrong;
    for (const char *tab : {"overview", "changes", "comments"}) {
        pd->setProperty("tab", tab);
        if (!strcmp(tab, "changes"))
            QTRY_COMPARE(pd->property("diffFiles").toList().size(), 24);
        QVERIFY(still(w, body));
        if (const QString miss = tabMisses(w, body); miss != "")
            wrong << QString(tab) + ": " + miss;
    }
    QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join("\n")));
    QVERIFY(pd->property("reviewable").toBool());
    // the diff takes the arrows
    pd->setProperty("tab", "changes");
    QVERIFY(still(w, body));
    QQuickItem *diff = nullptr;
    for (int i = 0; i < 40 && !diff; ++i) {
        QTest::keyClick(w, Qt::Key_Tab);
        for (QQuickItem *p = w->activeFocusItem(); p && !diff; p = p->parentItem())
            if (QString(p->metaObject()->className()).startsWith("DiffView"))
                diff = p;
    }
    QVERIFY(diff);
    QTest::keyClick(w, Qt::Key_Down);
    QCOMPARE(diff->property("cursor").toInt(), 1);
    // the cursor's line has a "+", which answers the pointer
    QTest::keyClick(w, Qt::Key_Down);
    QQuickItem *plus = nullptr;
    const auto shown = [&] {
        for (QQuickItem *p : itemsNamed(diff, "diffPlus")) if (p->property("shown").toBool()) plus = p;
        return plus && plus->scale() == 1;
    };
    QTRY_VERIFY(shown());
    const QColor rest = plus->property("color").value<QColor>();
    QTest::mouseMove(w, plus->mapToScene(QPointF(9, 9)).toPoint());
    QTRY_VERIFY(plus->property("color").value<QColor>() != rest);
    QTest::mouseMove(w, QPoint(1, 1));
    // a box in a thread gives the keyboard back to what opened it, and Tab goes on from there
    for (const char *box : {"reply", "edit"}) {
        QQuickItem *opener = nullptr;
        auto opens = [&](QQuickItem *at) {
            return !strcmp(box, "edit") ? at->property("icon").toString() == "pencil"
                                        : QString(at->metaObject()->className()).startsWith("KeyPress") && textsIn(at->parentItem()).startsWith("Reply");
        };
        for (int i = 0; i < 60 && !opener; ++i) {
            QTest::keyClick(w, Qt::Key_Tab);
            opener = opens(w->activeFocusItem()) ? w->activeFocusItem() : nullptr;
        }
        QVERIFY2(opener, box);
        QTest::keyClick(w, Qt::Key_Return);
        QTRY_VERIFY2(w->activeFocusItem()->property("cursorPosition").isValid(), box);
        QTest::keyClick(w, Qt::Key_X);
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_COMPARE(w->activeFocusItem(), opener);
        QTest::qWait(100);
        QCOMPARE(w->activeFocusItem(), opener);
        if (const QString miss = tabMisses(w, body); miss != "")
            wrong << QString(box) + ": " + miss;
    }
    QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join("\n")));
    // a long diff's comments go by line, also once it has scrolled and made its rows anew
    w->findChild<QObject *>("pullChanges")->setProperty("path", "src/file-01.ts");
    QTRY_COMPARE(diff->property("rows").toList().size(), 121);
    QVERIFY(still(w, diff));
    QQuickItem *lines = nullptr;
    for (QQuickItem *i : diff->childItems())
        lines = i->inherits("QQuickListView") ? i : lines;
    QVERIFY(lines);
    auto walk = [&](Qt::Key key, Qt::KeyboardModifiers with) {
        QStringList went;
        for (int i = 0; i < 80; ++i) {
            QTest::keyClick(w, key, with);
            QCoreApplication::processEvents(); // (what scrolls it into view)
            QQuickItem *at = w->activeFocusItem();
            QString where = at->objectName() == "diffKeys" ? "diff" : "";
            for (QQuickItem *p = at; p && where.isEmpty() && diff->isAncestorOf(p); p = p->parentItem())
                if (p->property("commentId").isValid())
                    where = p->property("commentId").toString();
            if (went.size() > 1 && !diff->isAncestorOf(at))
                break;
            if (!where.isEmpty() && (went.isEmpty() || went.last() != where))
                went << where;
        }
        return went.join(' ');
    };
    winDo(w, "Review.setOutdatedOpen('shop-web|src/file-01.ts', true)");
    QTRY_COMPARE(w->activeFocusItem()->objectName(), QString("diffKeys")); // (kept while its rows are made anew)
    QTest::keyClick(w, Qt::Key_Backtab, Qt::ShiftModifier);
    for (int round = 0; round < 2; ++round) {
        for (qreal y : {1e6, 0.0}) {
            const qreal most = lines->property("originY").toReal() + lines->property("contentHeight").toReal() - lines->height();
            lines->setProperty("contentY", std::min(most, y));
            QVERIFY(still(w, diff));
        }
        QCOMPARE(walk(Qt::Key_Tab, {}), QString("diff rc_l3 rc_l60 rc_l118 rc_l900"));
        QCOMPARE(walk(Qt::Key_Backtab, Qt::ShiftModifier), QString("rc_l900 rc_l118 rc_l60 rc_l3 diff"));
    }
    auto commentHere = [&] {
        QString in;
        for (QQuickItem *p = w->activeFocusItem(); p && in.isEmpty(); p = p->parentItem())
            in = p->property("commentId").toString();
        return in;
    };
    // the review bar's count leads to its draft, from another file too: Tab goes into it
    for (const char *from : {"src/file-01.ts", "src/file-00.ts"}) {
        w->findChild<QObject *>("pullChanges")->setProperty("path", from);
        QVERIFY(still(w, body));
        auto count = [&] { return textsIn(w->activeFocusItem()->parentItem()) == "1 comment"; };
        for (int i = 0; i < 80 && !count(); ++i)
            QTest::keyClick(w, Qt::Key_Tab);
        QVERIFY2(count(), from);
        QTest::keyClick(w, Qt::Key_Return);
        QTRY_COMPARE(w->activeFocusItem()->objectName(), QString("diffKeys"));
        QTRY_COMPARE(diff->property("jumpRow").toInt(), 2);
        QTest::keyClick(w, Qt::Key_Tab);
        QCOMPARE(commentHere(), QString("rc_2"));
    }
    // ... unless a line is clicked, or Esc pressed, in between: then to the first one again
    for (const char *way : {"click", "Esc"}) {
        QMetaObject::invokeMethod(diff, "takeKeys");
        for (int i = 0; i < 2 && diff->property("jumpRow").toInt() != 2; ++i)
            QTest::keyClick(w, Qt::Key_N);
        QCOMPARE(diff->property("jumpRow").toInt(), 2);
        QVERIFY(still(w, diff));
        if (!strcmp(way, "click")) {
            lines->setProperty("contentY", lines->property("originY"));
            QVERIFY(still(w, diff));
            QQuickItem *line = itemsNamed(diff, "diffLine").value(1);
            QVERIFY(line);
            QTest::mouseClick(w, Qt::LeftButton, {}, line->mapToScene({200, line->height() / 2}).toPoint());
            QTRY_COMPARE(diff->property("cursor").toInt(), 1);
        } else {
            QTest::keyClick(w, Qt::Key_Escape);
        }
        QTest::keyClick(w, Qt::Key_Tab);
        QVERIFY2(commentHere() == "rc_1", way);
    }
    // a draft deleted, the review discarded or sent: the keyboard stays with the diff
    QTRY_COMPARE(diff->property("rows").toList().size(), 3);
    for (const char *way : {"trash-2", "Discard", "Send to agent"}) {
        drafts = true;
        winDo(w, "Review.load()");
        QTRY_VERIFY2(textsIn(body).contains("1 comment"), way);
        QVERIFY2(still(w, body), way);
        auto here = [&] { return w->activeFocusItem()->property("icon").toString() == way || w->activeFocusItem()->property("text").toString() == way; };
        for (int i = 0; i < 60 && !here(); ++i)
            QTest::keyClick(w, Qt::Key_Tab);
        QVERIFY2(here(), way);
        QTest::keyClick(w, Qt::Key_Return);
        if (strcmp(way, "Send to agent")) { // (asks once)
            QTest::qWait(650);
            QTest::keyClick(w, Qt::Key_Return);
        }
        QTRY_VERIFY2(!drafts, way);
        QTRY_VERIFY2(w->activeFocusItem() && w->activeFocusItem()->objectName() == "diffKeys", way);
        QTest::qWait(500);
        QVERIFY2(w->activeFocusItem()->objectName() == "diffKeys", way);
        QTest::keyClick(w, Qt::Key_Tab);
        if (!strcmp(way, "trash-2"))
            QVERIFY2(w->activeFocusItem()->objectName() == "mergeButton", qPrintable(w->activeFocusItem()->objectName()));
        else
            QVERIFY2(diff->isAncestorOf(w->activeFocusItem()), way);
    }
    // the third file, opened with the arrows
    pd->setProperty("tab", "changes");
    QVERIFY(still(w, body));
    auto file = [&] { return textsIn(w->activeFocusItem()->parentItem()).section('\n', 0, 0); };
    for (int i = 0; i < 40 && file() != "src/file-00.ts"; ++i)
        QTest::keyClick(w, Qt::Key_Tab);
    QCOMPARE(file(), QString("src/file-00.ts"));
    QTest::keyClick(w, Qt::Key_Down);
    QTest::keyClick(w, Qt::Key_Down);
    QTRY_COMPARE(file(), QString("src/file-02.ts"));
    QTest::keyClick(w, Qt::Key_Return);
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!pulls->property("bare").toBool());
    QTRY_COMPARE(w->activeFocusItem(), opener);
    winDo(w, "pullsDialog.close()");
    QTRY_VERIFY(!pulls->property("visible").toBool());

    winDo(w, "skillsDialog.open()");
    QTRY_VERIFY(w->activeFocusItem() && w->activeFocusItem()->objectName() == "skillsSearch");
    QTest::keyClick(w, Qt::Key_1);
    QCOMPARE(w->activeFocusItem()->property("text").toString(), QString("1"));
    winDo(w, "skillsDialog.close()");
    QTRY_VERIFY(!w->findChild<QObject *>("skillsDialog")->property("visible").toBool());
    winDo(w, "skillsDialog.open()"); // (what was typed is selected: typing starts over)
    QTRY_VERIFY(w->activeFocusItem() && w->activeFocusItem()->objectName() == "skillsSearch");
    QTest::keyClick(w, Qt::Key_2);
    QCOMPARE(w->activeFocusItem()->property("text").toString(), QString("2"));
    winDo(w, "skillsDialog.close()");

    // new results in Memory start at the top; the same ones read again stay where they are
    winDo(w, "memoryDialog.open()");
    auto *mv = w->findChild<QObject *>("memoryDialog");
    QTRY_VERIFY(mv->property("opened").toBool());
    auto look = [&](const char *word) {
        for (const char *c = word; *c; ++c)
            QTest::keyClick(w, *c);
    };
    QQuickItem *hits = nullptr;
    auto first = [&] { return hits ? hits->property("contentY").toReal() - hits->property("originY").toReal() : -1; };
    look("gateway");
    QTRY_VERIFY(textsIn(mv->property("contentItem").value<QQuickItem *>()).contains("topic-08"));
    for (QQuickItem *i : mv->findChildren<QQuickItem *>())
        if (i->inherits("QQuickListView") && i->isVisible() && i->property("count").toInt() == 10)
            hits = i;
    QVERIFY(hits);
    winDo(w, "memoryView.searchField.selectAll()");
    look("step");
    QTRY_COMPARE(hits->property("count").toInt(), 18);
    QTRY_COMPARE(first(), 0.0);
    QCOMPARE(hits->property("currentIndex").toInt(), 0);
    hits->setProperty("contentY", hits->property("originY").toReal() + 120);
    const qreal at = first();
    QVERIFY(at > 0);
    winDo(w, "memoryView.search()");
    QTest::qWait(300);
    QCOMPARE(first(), at);
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// What's typed holds a form open against a click outside; Esc still closes it. Project settings
// show Save only once something changed. The help takes the keys, and gives them back.
void SwitchboardTests::modalsKeepWhatsTyped() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedModals(mw);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    auto item = [&](const char *name) { return itemsNamed(w->contentItem(), name).value(0); };
    auto shows = [&](const char *name) { QQuickItem *i = item(name); return i && i->isVisible(); };
    // (a modal that closed hands the keyboard on a turn later)
    auto hasKeys = [&](QObject *modal) { auto *in = modal->property("contentItem").value<QQuickItem *>(); if (!in) in = qobject_cast<QQuickItem *>(modal); return in && w->activeFocusItem() && (in == w->activeFocusItem() || in->isAncestorOf(w->activeFocusItem())); };

    QObject *pd = openModal(mw, w, "project-general");
    QVERIFY(pd && pd->property("opened").toBool());
    QVERIFY(!pd->property("dirty").toBool() && !shows("projectSave"));
    winDo(w, "projectDlg.section = 'environment'");
    QTest::qWait(200);
    QVERIFY(!shows("projectSave"));
    winDo(w, "projectDlg.section = 'permissions'; projectDlg.permission = 'ask'");
    QTRY_VERIFY(shows("projectSave") && shows("projectCancel"));
    QCOMPARE(pd->property("height").toInt(), 600); // (the footer takes its room from the page)
    mw.shot(w, "project-unsaved");
    QTest::mouseClick(w, Qt::LeftButton, {}, QPoint(8, 8));
    QTest::qWait(250);
    QVERIFY(pd->property("opened").toBool());
    winDo(w, "projectDlg.permission = 'auto'");
    QTRY_VERIFY(!shows("projectSave"));
    // Delete asks in a small one, which starts on Cancel
    winDo(w, "projectDlg.section = 'danger'");
    QTRY_VERIFY(shows("projectDelete"));
    QVERIFY(still(w, pd->property("contentItem").value<QQuickItem *>()));
    QTest::mouseClick(w, Qt::LeftButton, {}, item("projectDelete")->mapToScene(QPointF(20, 10)).toPoint());
    QObject *ask = w->findChild<QObject *>("projectDeleteAsk");
    QVERIFY(ask);
    QTRY_VERIFY(ask->property("opened").toBool());
    QVERIFY(item("projectKeep")->hasActiveFocus());
    mw.shot(w, "project-delete");
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!ask->property("visible").toBool());
    QVERIFY(pd->property("opened").toBool());
    QCOMPARE(mw.host.count("DELETE", "/projects/" + mw.pid), 0);
    QTRY_VERIFY(hasKeys(pd));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!pd->property("visible").toBool());

    QObject *add = openModal(mw, w, "mcp-connect");
    QVERIFY(add && add->property("opened").toBool());
    for (const char c : {'J', 'i', 'r', 'a'})
        QTest::keyClick(w, c);
    QTRY_VERIFY(add->property("touched").toBool());
    QTest::mouseClick(w, Qt::LeftButton, {}, QPoint(8, 8));
    QTest::qWait(250);
    QVERIFY(add->property("opened").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!add->property("visible").toBool());
    QTRY_VERIFY(hasKeys(w->findChild<QObject *>("settings")));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!w->property("popupShown").toBool());

    QTRY_VERIFY(w->findChild<QObject *>("chatPane"));
    auto *composer = qobject_cast<QQuickItem *>(qvariant_cast<QObject *>(w->findChild<QObject *>("chatPane")->property("composer")));
    QVERIFY(composer);
    composer->forceActiveFocus();
    QTest::keyClick(w, 'a');
    QObject *help = openModal(mw, w, "help");
    QVERIFY(help && help->property("opened").toBool());
    QTest::keyClick(w, 'b');
    QCOMPARE(composer->property("text").toString(), QString("a"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!help->property("visible").toBool());
    QTRY_VERIFY(composer->hasActiveFocus());
    QTest::keyClick(w, 'c');
    QTRY_COMPARE(composer->property("text").toString(), QString("ac"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}
