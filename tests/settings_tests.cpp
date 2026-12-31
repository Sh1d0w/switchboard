#include "switchboard_tests.h"

// Settings → Backups before the server has answered (no settings yet): every binding
// still gets a value, so the pane loads without warnings ("Unable to assign [undefined]
// to bool"), in each of its modes.
void SwitchboardTests::backupsPaneLoadsCleanBeforeTheServerAnswers() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    Theme theme;
    Backend backend("http://127.0.0.1:1");
    QQuickView view;
    QList<QQmlError> warnings;
    connect(view.engine(), &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/BackupsPane.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(640, 700);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QVERIFY(backend.backup().isEmpty());
    for (const char *mode : {"setup", "change", "key", "restore", ""}) {
        view.rootObject()->setProperty("mode", QString(mode));
        QTest::qWait(50);
    }
    QStringList seen;
    for (const QQmlError &e : warnings)
        seen << e.toString();
    QVERIFY2(seen.isEmpty(), qPrintable(seen.join("\n")));
}

void SwitchboardTests::settingsPageOpensAndCloses() {
    HostSetup hostSetup;
    Clipboard clipboard;
    QmlHarness h(2400, 1500);
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg; Settings { objectName: \"settings\"; anchors.fill: parent; onShowRequested: visible = true; onLeaveRequested: visible = false } }"), qPrintable(h.warnings.join("\n")));
    QObject *settings = h.find("settings");
    QVERIFY(settings);
    QVERIFY(!settings->property("visible").toBool()); // (a page, not a modal: hidden until shown)
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 0)); // Settings → Models
    QTRY_VERIFY(settings->property("opened").toBool());
    QCOMPARE(settings->property("tab").toInt(), 0);
    QVERIFY(itemsNamed(h.view.contentItem(), "settingsClose").isEmpty()); // (no modal X on a page)
    QMetaObject::invokeMethod(settings, "pressEscape");
    QTRY_VERIFY(!settings->property("opened").toBool());
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A server without /usage/report: the totals and splits of GET /usage, cache reads in them
// (its rows may have no total), and nothing that needs time.
void SwitchboardTests::usagePaneOfAnOlderServer() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path != "/usage") return false;
        body = QJsonDocument(QJsonArray{QJsonObject{{"project_id", "p"}, {"model_id", "a/claude-opus-5-6"}, {"input", 400000}, {"output", 310000},
                                                    {"cached", 1800000}, {"cache_write", 200000}, {"tokens", 2710000}, {"cost", 0}, {"requests", 120}},
                                        QJsonObject{{"project_id", "p"}, {"model_id", "b/gpt"}, {"input", 128000}, {"output", 26000},
                                                    {"cached", 360000}, {"cache_write", 0}, {"cost", 0.49}, {"requests", 40}}}).toJson();
        return true;
    };
    QmlHarness h(1000, 1500, host.url());
    QVERIFY2(h.load("import QtQuick\nRectangle { width: 1000; height: 1500; color: Ui.bg; UsagePane { objectName: \"pane\"; width: 702 } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    QObject *pane = h.find("pane");
    QVERIFY(pane);
    pane->setProperty("days", 365); // (picked on another server; this one has no year)
    QMetaObject::invokeMethod(pane, "load");
    QTRY_VERIFY2(h.texts().contains("3.2M"), qPrintable(h.texts()));
    QVERIFY(std::any_of(host.log.cbegin(), host.log.cend(), [](const auto &r) { return r.path == "/usage" && r.query == "days=30"; }));
    for (const char *t : {"Cached 2.2M", "Input 728k", "Output 336k", "$0.49", "Opus 5.6", "160"})
        QVERIFY2(h.texts().contains(t), qPrintable(t + QStringLiteral(": ") + h.texts()));
    for (const char *t : {"1 year", "Per day", "Today so far", "before", "plan limits"})
        QVERIFY2(!h.texts().contains(t), qPrintable(t + QStringLiteral(": ") + h.texts()));
    h.shot("usage-older-server");
}

// The report, its filters and the plan card, clicked through; then an answer that comes late.
void SwitchboardTests::usagePaneFiltersAndPlans() {
    const qint64 hour = 3600000, now = QDateTime::currentMSecsSinceEpoch();
    const auto row = [](int bucket, const char *project, const char *account, const char *model, double tokens, double cost, int requests) {
        return QJsonObject{{"bucket", bucket}, {"project_id", project}, {"provider_id", account}, {"model_id", QString(account) + "/" + model}, {"input", 0},
                           {"output", 0}, {"cached", tokens}, {"cache_write", 0}, {"tokens", tokens}, {"cost", cost}, {"requests", requests}};
    };
    QJsonObject plan{{"provider_id", "sub"}, {"name", "Claude Personal"}, {"read_at", now - 2 * 60000}, {"tokens_5h", 29900000}, {"tokens_7d", 60000000},
                     {"windows", QJsonArray{QJsonObject{{"key", "5h"}, {"used_percent", 42}, {"resets_at", now + 2 * hour + 30000}, {"length", 5 * hour}},
                                            QJsonObject{{"key", "7d"}, {"used_percent", 88.6}, {"resets_at", now + 42 * hour}, {"length", 168 * hour}}}}};
    bool complete = true;
    double apiTokens = 30e6;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path != "/usage/report") return false;
        const bool week = r.query == "days=7";
        QJsonArray buckets;
        for (int i = 0; i < 7; i++) {
            const QDateTime day = QDate::currentDate().addDays(i - 6).startOfDay();
            buckets << QJsonObject{{"start", day.toMSecsSinceEpoch()}, {"local", day.toString("yyyy-MM-ddTHH:mm")}};
        }
        const QJsonArray rows = !week ? QJsonArray{} : QJsonArray{row(0, "p", "sub", "claude-opus-5-6", 40e6, 0, 100), row(6, "p", "sub", "claude-haiku-5-5", 20e6, 0, 60),
                                                                  row(6, "q", "api", "claude-opus-5-6", apiTokens, 12.5, 40), row(6, "q", "gone", "claude-opus-5-6", 10e6, 1, 5)};
        body = QJsonDocument(QJsonObject{{"days", r.query.mid(5).toInt()}, {"bucket", "day"}, {"now", now}, {"buckets", buckets}, {"rows", rows},
                                         {"today", week ? QJsonArray{rows[1], rows[2], rows[3]} : QJsonArray{}}, {"plans", QJsonArray{plan}},
                                         {"previous", QJsonObject{{"complete", complete}, {"rows", QJsonArray{row(0, "p", "sub", "claude-opus-5-6", 80e6, 0, 1)}}}}}).toJson();
        return true;
    };
    QmlHarness h(1000, 1700, host.url());
    h.backend.m_server = {{"usage_report", true}};
    h.backend.m_providers = {QVariantMap{{"id", "sub"}, {"name", "Claude Personal"}, {"kind", "claude-subscription"}, {"has_key", true}},
                             QVariantMap{{"id", "api"}, {"name", "Work"}, {"kind", "anthropic"}, {"has_key", true}}};
    QVERIFY2(h.load("import QtQuick\nRectangle { width: 1000; height: 1700; color: Ui.bg; UsagePane { objectName: \"pane\"; width: 702 } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    QObject *pane = h.find("pane");
    QMetaObject::invokeMethod(pane, "load");
    QTRY_VERIFY2(h.texts().contains("No usage today"), qPrintable(h.texts())); // (it opens on today)
    itemsNamed(h.view.contentItem(), "usagePeriod").value(0)->forceActiveFocus();
    QTest::keyClick(&h.view, Qt::Key_Right);
    QTRY_VERIFY2(h.texts().contains("100.0M"), qPrintable(h.texts()));
    const auto has = [&](std::initializer_list<const char *> texts) {
        for (const char *t : texts)
            if (!h.texts().contains(t)) return QString("no \"%1\" in: %2").arg(t, h.texts());
        return QString();
    };
    QCOMPARE(has({"25% more than the 7 days before", "$13.50", "80% of tokens", "Subscription", "API key", "Removed account", "Claude Personal is covered by its plan.",
                  "Claude Personal plan limits", "Reported by Anthropic, 2 min ago", "42%", "in 2 h 0 min", "88%", "in 1 d 18 h"}), QString());
    QCOMPARE(itemsNamed(h.view.contentItem(), "usageBar").size(), 7);
    const auto rows = [&](const char *list) { return itemsNamed(h.view.contentItem(), list).value(0) ? itemsNamed(itemsNamed(h.view.contentItem(), list)[0], "usageRow") : QList<QQuickItem *>(); };

    // a row is the filter for itself; its list still offers the others
    h.click(rows("usageByAccount").value(0));
    QTRY_COMPARE(has({"Showing", "60% of all tokens in these 7 days", "60.0M", "None", "covered by the plan", "Models on Claude Personal", "Shown", "Add"}), QString());
    QVERIFY(!h.texts().contains("API key\n$")); // (no price on the plan's use)
    QCOMPARE(rows("usageByAccount").size(), 3);
    QCOMPARE(rows("usageByModel").size(), 2);
    h.click(rows("usageByModel").value(1));
    QTRY_COMPARE(has({"20% of all tokens", "Accounts using Haiku 5.5", "Limits count every model on this plan."}), QString());
    h.shot("usage-filtered");
    h.click(itemsNamed(h.view.contentItem(), "usageClear").value(0));
    QTRY_VERIFY(!h.texts().contains("Showing"));

    // the keyboard stays on its row over a toggle, and when new figures move the row
    QQuickItem *work = rows("usageByAccount").value(1);
    QVERIFY(work);
    work->forceActiveFocus(Qt::TabFocusReason);
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE(has({"30% of all tokens"}), QString());
    QCOMPARE(h.view.activeFocusItem(), work);
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_VERIFY(!h.texts().contains("Showing"));
    apiTokens = 90e6;
    QMetaObject::invokeMethod(pane, "fetch", Q_ARG(QVariant, true));
    QTRY_VERIFY2(h.texts().contains("160.0M"), qPrintable(h.texts()));
    QCOMPARE(h.view.activeFocusItem(), work);
    QCOMPARE(work->property("modelData").toMap().value("id").toString(), QString("api"));
    QTRY_VERIFY(work->y() < rows("usageByAccount").value(0)->y() || rows("usageByAccount").value(0) == work);
    apiTokens = 30e6;

    // API cost gives way to tokens where nothing cost anything, and comes back
    pane->setProperty("metric", "cost");
    QCOMPARE(pane->property("shownMetric").toString(), QString("cost"));
    pane->setProperty("accounts", QStringList{"sub"});
    QCOMPARE(pane->property("shownMetric").toString(), QString("tokens"));
    pane->setProperty("accounts", QStringList{});
    QCOMPARE(pane->property("shownMetric").toString(), QString("cost"));

    // the period before isn't all there, the 5-hour window lifted, then nothing read at all
    complete = false;
    plan["windows"] = QJsonArray{QJsonObject{{"key", "7d"}, {"used_percent", 100}, {"limited", true}, {"resets_at", now + hour}, {"length", 168 * hour}}};
    QMetaObject::invokeMethod(pane, "load");
    QTRY_COMPARE(has({"205 requests", "100%", "move to their project's fallback model"}), QString());
    QVERIFY(!h.texts().contains("before") && !h.texts().contains("5-hour"));
    plan["windows"] = QJsonArray{};
    plan["read_at"] = 0;
    QMetaObject::invokeMethod(pane, "load");
    QTRY_COMPARE(has({"No reading yet", "29.9M", "tokens in the last 5 hours", "Counted by Switchboard."}), QString());
    QVERIFY(!h.texts().contains("% used"));

    // a period picked while another's answer is on its way: the picked one shows
    QMetaObject::invokeMethod(pane, "load");
    pane->setProperty("days", 30);
    QMetaObject::invokeMethod(pane, "fetch", Q_ARG(QVariant, false));
    QTRY_VERIFY2(h.texts().contains("No usage in the last 30 days"), qPrintable(h.texts()));
    QTRY_COMPARE(host.count("GET", "/usage/report"), 7);
    QVERIFY(h.texts().contains("No usage in the last 30 days"));
}

// Preferences live in ~/.config/switchboard/switchboard.conf, beside the server choice files.
void SwitchboardTests::prefsLiveInTheAppsDirectory() {
    QTemporaryDir config;
    QVERIFY(config.isValid());
    const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
    const QString oldOrg = QCoreApplication::organizationName(), oldApp = QCoreApplication::applicationName();
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, config.path()); // (Qt keeps the first path it saw)
    auto restore = qScopeGuard([&] {
        QCoreApplication::setOrganizationName(oldOrg);
        QCoreApplication::setApplicationName(oldApp);
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope,
                           oldXdg.isEmpty() ? QDir::homePath() + "/.config" : QString::fromUtf8(oldXdg));
        if (oldXdg.isEmpty())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", oldXdg);
    });
    Prefs::setNames();
    QCOMPARE(QSettings().fileName(), config.path() + "/switchboard/switchboard.conf");
}

// Settings → Export: the preview asks for the range, projects and models picked (none: all
// of them) and offers the ones active in the range as chips; a custom range is whole local
// days, in either order; the export streams to the file picked, and a refusal leaves no
// file and shows the server's reason. Pictures (SB_SHOTS) in both looks.
void SwitchboardTests::exportPane() {
    MockGitHost host;
    QByteArray zip = "PK\x03\x04";
    zip += QByteArray(300000, 'z'); // (arrives in pieces)
    bool refuse = false;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.path == "/export/preview") {
            out = R"({"chats":3,"events":1284,"projects":[{"id":"p1","chats":2},{"id":"p2","chats":1}],)"
                  R"("models":[{"id":"pv_2/qwen3-coder-30b","chats":2},{"id":"pv_1/claude-opus-5-5","chats":1},{"id":"pv_2/gpt-oss-20b","chats":1}]})";
            return true;
        }
        if (r.path == "/export") {
            if (refuse) {
                status = 400;
                out = R"({"error":"from is after to"})";
            } else
                out = zip;
            return true;
        }
        return false;
    };
    QTemporaryDir out;
    Translator translator(out.path() + "/language"); // (none: English, with its plurals: "3 chats")
    QCoreApplication::installTranslator(&translator);
    auto removeTranslator = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
    HostSetup hostSetup;
    for (const QString look : {"dark", "light"}) {
        AppHarness h(host.url(), look, 1100, 860);
        h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
        h.backend.m_server = {{"export_training", true}}; // (a server with the dataset: the pane says so)
        h.backend.m_projects = {QVariantMap{{"id", "p1"}, {"name", "Switchboard"}}, QVariantMap{{"id", "p2"}, {"name", "Website"}}};
        QVERIFY2(h.load("Rectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised;"
                        " Material.foreground: Ui.strong; Settings { objectName: \"settings\"; anchors.fill: parent; onShowRequested: visible = true; onLeaveRequested: visible = false } }"),
                 qPrintable(h.warnings.join("\n")));
        QObject *settings = h.find("settings");
        QVERIFY(settings);
        QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 8));
        QObject *pane = h.find("exportPane");
        QVERIFY(pane);
        QTRY_COMPARE_WITH_TIMEOUT(pane->property("loaded").toBool(), true, 5000);
        QVERIFY2(h.texts().contains("training/train.jsonl"), qPrintable(h.texts()));
        auto lastQuery = [&] {
            QString q;
            for (const auto &r : host.log)
                if (r.path == "/export/preview")
                    q = r.query;
            return q;
        };
        // the last 7 days, everything
        const QStringList q = lastQuery().split('&');
        QCOMPARE(q.size(), 2);
        const qint64 from = q[0].section('=', 1).toLongLong(), to = q[1].section('=', 1).toLongLong();
        QVERIFY(q[0].startsWith("from=") && q[1].startsWith("to="));
        QVERIFY(qAbs(to - QDateTime::currentMSecsSinceEpoch()) < 10000);
        QCOMPARE(to - from, qint64(7) * 86400000);
        QTRY_VERIFY2(h.texts().contains("3 chats · 1284 events"), qPrintable(h.texts()));
        QVERIFY(h.texts().contains("Switchboard  2") && h.texts().contains("Website  1"));
        QVERIFY(h.texts().contains("qwen3-coder-30b  2"));
        QVERIFY(h.showing("exportButton")->isEnabled());

        // a model picked: only its chats
        pane->setProperty("models", QVariantList{"pv_2/qwen3-coder-30b"});
        QTRY_VERIFY(lastQuery().endsWith("&model=pv_2%2Fqwen3-coder-30b"));
        pane->setProperty("projects", QVariantList{"p1"});
        QTRY_VERIFY(lastQuery().endsWith("&project=p1&model=pv_2%2Fqwen3-coder-30b"));
        h.shot("export-" + look);

        // a custom range: whole local days, given backwards
        pane->setProperty("preset", "custom");
        pane->setProperty("fromDay", QDateTime(QDate(2026, 11, 20), QTime(15, 0)));
        pane->setProperty("toDay", QDateTime(QDate(2026, 11, 3), QTime(9, 0)));
        const QString want = QString("from=%1&to=%2").arg(QDateTime(QDate(2026, 11, 3), QTime(0, 0)).toMSecsSinceEpoch())
                                 .arg(QDateTime(QDate(2026, 11, 21), QTime(0, 0)).toMSecsSinceEpoch() - 1);
        QTRY_VERIFY2(lastQuery().startsWith(want), qPrintable(lastQuery()));
        QVariant name;
        QMetaObject::invokeMethod(pane, "fileName", Q_RETURN_ARG(QVariant, name));
        QCOMPARE(name.toString(), QString("switchboard-export-20261103-20261120.zip"));
        QVERIFY(h.showing("exportFrom") && h.showing("exportTo"));
        // its calendar goes back in time
        QQuickItem *fromBtn = h.showing("exportFrom");
        h.click(fromBtn);
        QObject *cal = nullptr;
        for (QObject *o : fromBtn->findChildren<QObject *>())
            if (o->objectName() == "calendar") cal = o;
        QVERIFY(cal);
        QTRY_VERIFY(cal->property("opened").toBool());
        QVERIFY(cal->property("allowPast").toBool());
        QQuickItem *days = nullptr; // (all six weeks show)
        for (QQuickItem *g : cal->property("contentItem").value<QQuickItem *>()->findChildren<QQuickItem *>())
            if (QByteArray(g->metaObject()->className()).startsWith("MonthGrid"))
                days = g;
        QVERIFY(days);
        QTRY_VERIFY(days->height() >= 180);
        h.shot("export-custom-" + look);
        QMetaObject::invokeMethod(cal, "close");

        // the export: streamed to the file
        const QString file = out.path() + "/export-" + look + ".zip";
        QMetaObject::invokeMethod(pane, "exportTo", Q_ARG(QVariant, QUrl::fromLocalFile(file).toString()));
        QTRY_COMPARE_WITH_TIMEOUT(pane->property("saved").toString(), file, 5000);
        QVERIFY(!pane->property("busy").toBool());
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), zip);
        QVERIFY(pane->property("bytes").toDouble() == zip.size());
        QCOMPARE(host.log.last().path, QString("/export"));
        QVERIFY(host.log.last().query.startsWith(want));
        QVERIFY(h.texts().contains("Saved " + file));
        h.shot("export-saved-" + look);

        // refused: the reason, and no file
        refuse = true;
        const QString bad = out.path() + "/refused-" + look + ".zip";
        QMetaObject::invokeMethod(pane, "exportTo", Q_ARG(QVariant, bad));
        QTRY_COMPARE_WITH_TIMEOUT(pane->property("err").toString(), QString("from is after to"), 5000);
        QVERIFY(!QFile::exists(bad));
        refuse = false;
        // cut off mid-way (the server failed while it wrote): an error, and no file
        host.cutAfter = 1000;
        const QString cut = out.path() + "/cut-" + look + ".zip";
        pane->setProperty("err", "");
        QMetaObject::invokeMethod(pane, "exportTo", Q_ARG(QVariant, cut));
        QTRY_VERIFY_WITH_TIMEOUT(!pane->property("err").toString().isEmpty(), 5000);
        QVERIFY(!pane->property("busy").toBool());
        QVERIFY(!QFile::exists(cut));
        host.cutAfter = -1;
        // a pick the new range no longer offers stays as a chip (it still filters)
        pane->setProperty("models", QVariantList{"pv_9/gone"});
        QTRY_VERIFY(h.texts().contains("gone  0"));
        QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    }
    // an older server (no export_training): nothing promises a training dataset
    for (const QString look : {"dark", "light"}) {
        AppHarness h(host.url(), look, 1100, 860);
        h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
        h.backend.m_projects = {QVariantMap{{"id", "p1"}, {"name", "Switchboard"}}};
        QVERIFY2(h.load("Rectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised;"
                        " Material.foreground: Ui.strong; Settings { objectName: \"settings\"; anchors.fill: parent; onShowRequested: visible = true; onLeaveRequested: visible = false } }"),
                 qPrintable(h.warnings.join("\n")));
        QObject *settings = h.find("settings");
        QVERIFY(settings);
        QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 8));
        QObject *pane = h.find("exportPane");
        QVERIFY(pane);
        QTRY_COMPARE_WITH_TIMEOUT(pane->property("loaded").toBool(), true, 5000);
        QVERIFY(h.texts().contains("events.jsonl per chat"));
        QVERIFY2(!h.texts().contains("training"), qPrintable(h.texts()));
        QVERIFY(h.texts().contains("nothing else is removed."));
        QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    }
}

// Opt-in pictures of Settings in states a live server rarely shows (SB_SHOTS: the folder):
// a machine being edited and one being removed, a model's prices open, no usage, backups
// set up with stored ones, and a running web search with an update. Nothing is sent.
void SwitchboardTests::settingsStateShots() {
    const QString dir = qEnvironmentVariable("SB_SHOTS");
    if (dir.isEmpty() || qEnvironmentVariableIsEmpty("SB_STATE_SHOTS"))
        QSKIP("set SB_SHOTS and SB_STATE_SHOTS");
    HostSetup hostSetup; // (made first: the view goes before them)
    Clipboard clipboard;
    QmlHarness h(qEnvironmentVariableIntValue("SB_SHOT_W") > 0 ? qEnvironmentVariableIntValue("SB_SHOT_W") : 1280,
                 qEnvironmentVariableIntValue("SB_SHOT_H") > 0 ? qEnvironmentVariableIntValue("SB_SHOT_H") : 860);
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    h.backend.m_providers = {QVariantMap{{"id", "pv_1"}, {"name", "Anthropic"}, {"kind", "anthropic"}, {"base_url", ""}, {"has_key", true}},
                             QVariantMap{{"id", "pv_2"}, {"name", "Lab box"}, {"kind", "openai-compatible"}, {"base_url", "http://lab.example.ts.net:8000/v1"}, {"has_key", false}}};
    h.backend.m_models = {
        QVariantMap{{"id", "pv_1/claude-opus-5-5"}, {"provider_id", "pv_1"}, {"name", "claude-opus-5-5"}, {"tested", true},
                    {"caps", QVariantMap{{"tools", true}, {"vision", true}, {"reasoning", true}, {"context", 1000000}, {"price_in", 5}, {"price_out", 25}}}},
        QVariantMap{{"id", "pv_1/claude-haiku-5"}, {"provider_id", "pv_1"}, {"name", "claude-haiku-5"}, {"tested", false},
                    {"caps", QVariantMap{{"tools", false}, {"vision", false}, {"reasoning", true}, {"context", 200000}}}},
    };
    h.backend.m_machines = {
        QVariantMap{{"id", "local"}, {"name", "This machine"}, {"online", true}, {"state", "active"}, {"running", 2}, {"capacity", 4}, {"labels", QVariantList{}}, {"info", QVariantMap{{"cpus", 16}, {"memory_mb", 65536}, {"tailscale_version", "1.82.5"}}}},
        QVariantMap{{"id", "m_2"}, {"name", "gpu-box"}, {"online", true}, {"state", "active"}, {"running", 4}, {"capacity", 4}, {"price", 0.42}, {"labels", QVariantList{"gpu", "linux"}}, {"info", QVariantMap{{"hostname", "gpu-box"}, {"cpus", 32}, {"memory_mb", 131072}, {"tailscale_version", "1.82.5"}}}},
        QVariantMap{{"id", "m_3"}, {"name", "old-laptop"}, {"online", true}, {"state", "draining"}, {"removing", true}, {"running", 1}, {"capacity", 2}, {"labels", QVariantList{}}, {"info", QVariantMap{{"hostname", "old-laptop"}, {"cpus", 4}, {"memory_mb", 8192}, {"tailscale_version", "1.80.2"}}}},
        QVariantMap{{"id", "m_4"}, {"name", "nas"}, {"online", false}, {"state", "active"}, {"running", 0}, {"capacity", 2}, {"labels", QVariantList{"storage"}}, {"info", QVariantMap{{"hostname", "nas"}, {"cpus", 2}, {"memory_mb", 4096}}}},
    };
    h.backend.m_backup = QVariantMap{
        {"settings", QVariantMap{{"configured", true}, {"key_saved", true}, {"enabled", true}, {"daily", true}, {"hour", 3}, {"keep", 14}, {"bucket", "sb-backups"}, {"prefix", "home/"}, {"endpoint", "https://s3.eu-central-1.amazonaws.com"}, {"key_id", "a1b2c3"}}},
        {"status", QVariantMap{{"last_success", QVariantMap{{"at", QDateTime::currentMSecsSinceEpoch() - 3 * 3600 * 1000}, {"size", 48200000}, {"files", 1312}}}}},
        {"next", QDateTime::currentMSecsSinceEpoch() + 20 * 3600 * 1000},
    };
    QVERIFY(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                   " Material.background: Ui.raised; Material.foreground: Ui.strong; Settings { objectName: \"settings\"; anchors.fill: parent; onShowRequested: visible = true; onLeaveRequested: visible = false } }"));
    QObject *settings = h.find("settings");
    QVERIFY(settings);
    auto pane = [&](const char *name) { return h.view.rootObject()->findChild<QObject *>(name); };
    // machines: one open for editing
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 4));
    QTest::qWait(300);
    QObject *machines = nullptr;
    for (QObject *o : h.view.rootObject()->findChildren<QObject *>())
        if (o->property("loadW").isValid()) machines = o;
    QVERIFY(machines);
    machines->setProperty("edit", QVariantMap{{"labels", "gpu, linux"}, {"capacity", "4"}, {"price", "0.42"}});
    machines->setProperty("editing", "m_2");
    h.shot("state-machines");
    // models: prices open
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 0));
    QTest::qWait(300);
    for (QObject *o : h.view.rootObject()->findChildren<QObject *>())
        if (o->property("priceFor").isValid())
            QMetaObject::invokeMethod(o, "editPrices", Q_ARG(QVariant, h.backend.m_models[0]));
    h.shot("state-models");
    // an action that failed, on a page that scrolls: the banner comes into view
    for (QObject *o : h.view.rootObject()->findChildren<QObject *>())
        if (o->property("priceFor").isValid()) { o->setProperty("priceFor", ""); o->setProperty("err", "Connection refused"); }
    QTest::qWait(300);
    h.shot("state-error");
    // usage: nothing in the period
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 2));
    QTest::qWait(300);
    for (QObject *o : h.view.rootObject()->findChildren<QObject *>())
        if (o->property("numW").isValid()) { o->setProperty("err", ""); o->setProperty("days", 7); o->setProperty("loaded", true); }
    h.shot("state-usage-empty");
    // backups set up
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 6));
    QTest::qWait(300);
    if (QObject *b = pane("backupsPane")) {
        b->setProperty("list", QVariantList{QVariantMap{{"name", "b2"}, {"created", "2026-11-29T03:00:00Z"}, {"size", 48200000}},
                                            QVariantMap{{"name", "b1"}, {"created", "2026-11-28T03:00:00Z"}, {"size", 47100000}}});
        b->setProperty("err", "");
    }
    h.shot("state-backups");
    // web search running, behind its pinned version
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 7));
    QTest::qWait(300);
    if (QObject *w = pane("webSearchPane")) {
        w->setProperty("st", QVariantMap{{"mode", "builtin"}, {"state", "running"}, {"healthy", true}, {"version", "2026.10.02"}, {"pinned_version", "2026.11.20"},
                                         {"container", "switchboard-searxng"}, {"up_to_date", false}, {"engines", QVariantList{"duckduckgo", "brave", "wikipedia", "github"}}});
        w->setProperty("err", "");
    }
    h.shot("state-websearch");
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused") && !w.contains("setBackend"))
            bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// Opt-in pictures of every Settings tab, as a server shows them: SB_SETTINGS_SERVER is
// that server's address (only read from), SB_SHOTS the folder for the pictures.
void SwitchboardTests::settingsShots() {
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
    backend.refresh();
    backend.loadMachines();
    backend.loadConnections();
    backend.loadServer();
    backend.loadBackup();
    backend.loadMcpServers();
    QTest::qWait(2500);
    FakeSink sink;
    FakeChime chime;
    Notifier notifier(&backend, &sink, &chime);
    QQuickView view;
    backend.setEngine(view.engine()); // (request() answers reach QML only through it)
    view.engine()->addImageProvider("icon", new IconProvider);
    for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
             {"theme", &theme}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", &md}, {"preview", &preview}, {"clipboard", &clipboard},
             {"schedule", &schedule}, {"hostSetup", &hostSetup}, {"swbctl", Swbctl::shared()}, {"notifier", &notifier}})
        view.rootContext()->setContextProperty(name, obj);
    QQmlComponent c(view.engine());
    const QByteArray w = qEnvironmentVariable("SB_SHOT_W", "1280").toUtf8(), h = qEnvironmentVariable("SB_SHOT_H", "860").toUtf8();
    // (the window's Material settings, as Main.qml sets them)
    c.setData("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { width: " + w + "; height: " + h + "; color: Ui.bg;"
              " Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised;"
              " Material.foreground: Ui.strong; Material.roundedScale: Ui.cardCorner;"
              " Settings { id: s; objectName: \"settings\" } }",
              QUrl("qrc:/settingsharness.qml"));
    QObject *root = c.create(view.rootContext());
    QVERIFY2(root, qPrintable(c.errorString()));
    view.setContent(QUrl("qrc:/settingsharness.qml"), nullptr, root);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QObject *settings = root->findChild<QObject *>("settings");
    QVERIFY(settings);
    const int tabs = qEnvironmentVariableIntValue("SB_SHOT_TABS") > 0 ? qEnvironmentVariableIntValue("SB_SHOT_TABS") : 9;
    const QStringList only = qEnvironmentVariable("SB_SHOT_ONLY").split(',', Qt::SkipEmptyParts); // e.g. "2,7"
    for (int i = 0; i < tabs; ++i) {
        if (!only.isEmpty() && !only.contains(QString::number(i)))
            continue;
        QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, i));
        QTest::qWait(qEnvironmentVariableIntValue("SB_SHOT_WAIT") > 0 ? qEnvironmentVariableIntValue("SB_SHOT_WAIT") : 1500);
        view.grabWindow().save(dir + QString("/settings-%1.png").arg(i));
        if (QObject *parts = i == 1 ? root->findChild<QObject *>("connectionsPane") : nullptr) { // Connections' other parts
            for (const char *part : {"tools", "repos"}) {
                parts->setProperty("part", QString(part));
                QTest::qWait(400);
                view.grabWindow().save(dir + QString("/settings-1-%1.png").arg(part));
            }
            parts->setProperty("part", QString("git"));
        }
    }
}

// The same page on a server without GET /archived: Select all is there, and leaves unsaved files.
void SwitchboardTests::archivedChatsOnAnOlderServer() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    const qint64 now = QDateTime::currentMSecsSinceEpoch(), day = 86400000;
    const QStringList titles{"Rebuild the product page", "Compare payment providers", "Retry failed webhooks", "Rewrite the size guide", "Trace slow queries", "Loyalty points prototype"};
    for (int i = 0; i < 6; ++i) {
        const QString id = QString("old%1").arg(i);
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", mw.pid}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "coder"}, {"title", titles[i]}, {"status", "done"},
                                           {"archived", true}, {"created", 1}, {"updated", now - (i == 4 ? 20 : 100 + i) * day}, {"disk", i == 5 ? "kept" : "freed"}});
    }
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path == "/settings/retention") body = R"({"days":0})";
        else if (r.path.endsWith("/archive/delete")) body = QJsonDocument(QJsonObject{{"deleted", r.body["ids"].toArray()}, {"skipped", QJsonArray()}}).toJson();
        else return false;
        return true;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    auto *pane = qobject_cast<QQuickItem *>(w->findChild<QObject *>("archivedPane"));
    QVERIFY(pane && !b.archivedSupported());
    b.openArchived("");
    QTRY_COMPARE(pane->property("clear").toList().size(), 4); // (one is too new)
    QCOMPARE(pane->property("held").toList().size(), 1);
    QQuickItem *all = nullptr;
    auto shown = [&] { for (QQuickItem *i : itemsNamed(pane, "archiveSelectAll")) if (i->isVisible()) all = i; return all != nullptr; };
    QTRY_VERIFY(shown());
    QVERIFY(settledOn(*w, all));
    QTest::mouseClick(w, Qt::LeftButton, {}, all->mapToScene(QPointF(all->width() / 2, all->height() / 2)).toPoint());
    const QVariantList picked = pane->property("pickedChats").toList();
    QCOMPARE(picked.size(), 4);
    for (const QVariant &c : picked) QVERIFY(c.toMap().value("id") != "old5");
    QCOMPARE(pane->property("pickedHeld").toList().size(), 4); // (it can't vouch for them: said before they go)
    mw.shot(w, "archived-older-server");
    mw.host.log.clear();
    QVERIFY(QMetaObject::invokeMethod(pane, "remove", Q_ARG(QVariant, QVariant(picked))));
    QTRY_COMPARE(mw.host.changes().size(), 1);
    QCOMPARE(mw.host.changes().first().body["ids"].toArray().size(), 4);
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Settings → Archived chats: 200 of them in four projects, found, opened, brought back and
// deleted. Select all leaves those that hold work; an automation's runs are one row.
void SwitchboardTests::archivedChatsPage() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_projects = {QVariantMap{{"id", mw.pid}, {"name", "Storefront"}}, QVariantMap{{"id", "pj_infra"}, {"name", "Infra"}},
                    QVariantMap{{"id", "pj_mobile"}, {"name", "Mobile app"}}, QVariantMap{{"id", "pj_docs"}, {"name", "Docs"}}};
    b.m_server = {{"archived", true}};
    b.m_automations = {QVariantMap{{"id", "au1"}, {"project_id", "pj_infra"}, {"name", "Nightly dependency audit"}}};
    const qint64 now = QDateTime::currentMSecsSinceEpoch(), day = 86400000;
    const QStringList projects{mw.pid, "pj_infra", "pj_mobile", "pj_docs"};
    const QStringList work{"Checkout regression tests", "Compress product photos", "Retry failed webhooks", "Rewrite the size guide", "Trace slow queries", "Dark mode for receipts", "Tidy the release script"};
    QJsonArray chats;
    auto add = [&](const QString &id, const QString &project, const QString &title, int days, const QString &state, QJsonObject more = {}) {
        QJsonObject c{{"id", id}, {"project_id", project}, {"title", title}, {"role", "coder"}, {"kind", "sub"}, {"updated", now - days * day - 1000}, {"agents", 0}, {"artifacts", 0}, {"pulls", QJsonArray()},
                      {"holds", QJsonObject{{"state", state}, {"unsaved", id == "held1"}, {"unmerged", id == "held2" ? QJsonArray{"infra"} : QJsonArray()}}}};
        for (auto it = more.begin(); it != more.end(); ++it) c[it.key()] = it.value();
        chats.append(c);
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", project}, {"parent_id", project == mw.pid ? "main" : ""}, {"kind", "sub"}, {"role", "coder"}, {"title", title},
                                           {"status", "done"}, {"archived", true}, {"created", 1}, {"updated", now - days * day}, {"disk", "freed"}});
    };
    for (int i = 0; i < 31; ++i)
        add(QString("run%1").arg(i), "pj_infra", "Nightly dependency audit", 210 - i * 3, "clear", {{"automation", "au1"}});
    add("held2", "pj_infra", "Move orders to Postgres 17", 122, "holds", {{"agents", 1}});
    add("held1", mw.pid, "Loyalty points prototype", 95, "holds");
    add("c1", mw.pid, "Rebuild the product page", 150, "clear", {{"agents", 4}, {"pulls", QJsonArray{QJsonObject{{"repo", "storefront"}, {"number", 142}, {"state", "merged"}}}}});
    add("c2", mw.pid, "Compare payment providers", 180, "clear", {{"artifacts", 2}});
    add("check1", "pj_docs", "Rename the guides", 100, "checking");
    for (int i = 0; chats.size() < 200; ++i)
        add(QString("n%1").arg(i), projects[i % 4], work[i % 7], i < 60 ? 92 + i : 2 + i % 80, "clear");
    int reads = 0;
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path == "/archived") {
            ++reads;
            body = QJsonDocument(QJsonObject{{"chats", chats}, {"checking", 1}, {"now", now}}).toJson();
        } else if (r.path == "/settings/retention") {
            body = r.method == "GET" ? R"({"days":0})" : R"({"ok":true})";
        } else if (r.path.endsWith("/archive/delete")) {
            QJsonArray gone;
            for (const QJsonValue &id : r.body["ids"].toArray()) gone.append(id);
            body = QJsonDocument(QJsonObject{{"deleted", gone}, {"skipped", QJsonArray()}}).toJson();
        } else if (r.method == "PATCH") {
            body = "{}";
        } else {
            return false;
        }
        return true;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    b.rebuildTree();
    for (const QVariant &v : b.m_threadModel.rows()) // nothing archived in the sidebar
        QVERIFY(!QStringList({"archive", "search", "archived"}).contains(v.toMap().value("rowType").toString()));

    QObject *settings = w->findChild<QObject *>("settings");
    auto *pane = qobject_cast<QQuickItem *>(w->findChild<QObject *>("archivedPane"));
    QVERIFY(settings && pane);
    auto page = [&] { return itemsNamed(pane, "archiveList").value(0); };
    auto item = [&](const char *name) -> QQuickItem * {
        for (QQuickItem *i : itemsNamed(pane, name))
            if (i->isVisible()) return i;
        return nullptr;
    };
    auto row = [&](const QString &title) -> QQuickItem * {
        for (QQuickItem *r : itemsNamed(pane, "archiveRow"))
            if (r->isVisible() && r->property("modelData").toMap().value("title") == title) return r;
        return nullptr;
    };
    auto at = [&](QQuickItem *i, QPointF p) { QTest::mouseClick(w, Qt::LeftButton, {}, i->mapToScene(p).toPoint()); };
    auto middle = [&](QQuickItem *i) { at(i, QPointF(i->width() / 2, i->height() / 2)); };
    auto rowCount = [&] { return pane->property("rows").toList().size(); };
    auto picked = [&] { return pane->property("pickedChats").toList().size(); };

    // a project's ••• opens it for that project
    b.openArchived("pj_infra");
    QTRY_VERIFY(settings->property("opened").toBool() && pane->property("loaded").toBool());
    QCOMPARE(pane->property("project").toString(), QString("pj_infra"));
    QTRY_VERIFY(row("Nightly dependency audit"));
    QCOMPARE(row("Nightly dependency audit")->property("modelData").toMap().value("line").toString(), QString("Infra · 31 runs of an automation"));
    QCOMPARE(row("Nightly dependency audit")->property("modelData").toMap().value("age").toString(), QString("4 to 7 months"));
    QTRY_VERIFY(row("Move orders to Postgres 17"));
    QCOMPARE(row("Move orders to Postgres 17")->property("modelData").toMap().value("warning").toString(), QString("Commits not merged in infra"));
    pane->setProperty("project", "");
    QTRY_VERIFY(row("Loyalty points prototype"));
    mw.shot(w, "archived");

    // its runs, one by one, and closed again
    const int folded = rowCount();
    QTRY_VERIFY(row("Nightly dependency audit"));
    at(row("Nightly dependency audit"), QPointF(200, 20));
    QTRY_COMPARE(rowCount(), folded + 31);
    at(row("Nightly dependency audit"), QPointF(200, 20));
    QTRY_COMPARE(rowCount(), folded);

    // Select all: only those with nothing left to merge or save
    middle(item("archiveSelectAll"));
    const int clear = pane->property("clear").toList().size();
    QTRY_COMPARE(picked(), clear);
    pane->setProperty("project", "pj_infra"); // (what a filter hides isn't deleted unseen)
    QTRY_COMPARE(picked(), pane->property("clear").toList().size());
    QVERIFY(picked() < clear);
    pane->setProperty("project", "");
    QTRY_COMPARE(picked(), clear);
    QVERIFY(clear > 90);
    for (const QVariant &v : pane->property("pickedChats").toList())
        QCOMPARE(v.toMap().value("holds").toMap().value("state").toString(), QString("clear"));
    mw.shot(w, "archived-selected");
    middle(item("archiveDelete"));
    QObject *confirm = w->findChild<QObject *>("archiveConfirm");
    QTRY_VERIFY(confirm->property("opened").toBool());
    QVERIFY(confirm->property("title").toString().contains(QString::number(clear)));
    auto *cc = confirm->property("contentItem").value<QQuickItem *>();
    QVERIFY(itemsNamed(cc, "archiveConfirmText").value(0)->property("text").toString().contains("with 4 agents and 2 artifacts"));
    QVERIFY(!itemsNamed(cc, "archiveConfirmHeld").value(0)->isVisible());
    mw.shot(w, "archived-confirm");
    mw.host.log.clear();
    QQuickItem *go = nullptr;
    for (QQuickItem *i : itemsNamed(w->contentItem(), "archiveDeleteGo")) if (i->isVisible()) go = i;
    QVERIFY(go);
    QVERIFY(settledOn(*w, go));
    middle(go);
    QTRY_COMPARE(mw.host.changes().size(), 4); // one a project
    QSet<QString> gone;
    for (const MockGitHost::Req &r : mw.host.changes()) {
        QVERIFY(r.path.endsWith("/archive/delete") && !r.body.contains("discard_work"));
        for (const QJsonValue &id : r.body["ids"].toArray()) gone.insert(id.toString());
    }
    QCOMPARE(gone.size(), clear);
    QVERIFY(!gone.contains("held1") && !gone.contains("held2") && !gone.contains("check1"));
    QJsonArray left;
    for (const QJsonValue &c : std::as_const(chats)) if (!gone.contains(c["id"].toString())) left.append(c);
    chats = left;
    for (const QString &id : std::as_const(gone))
        b.handleEvent({{"type", "thread_deleted"}, {"payload", QVariantMap{{"id", id}}}});
    QTRY_COMPARE(pane->property("chats").toList().size(), 200 - clear);
    QTRY_VERIFY(row("Loyalty points prototype") && row("Move orders to Postgres 17") && row("Rename the guides"));

    // one still being checked goes only if it turns out clear
    mw.host.log.clear();
    QVariant checked;
    for (const QVariant &c : pane->property("chats").toList()) if (c.toMap().value("id") == "check1") checked = QVariant(QVariantList{c});
    QVERIFY(QMetaObject::invokeMethod(pane, "remove", Q_ARG(QVariant, checked)));
    QTRY_COMPARE(mw.host.changes().size(), 1);
    QCOMPARE(mw.host.changes().first().body, (QJsonObject{{"ids", QJsonArray{"check1"}}}));

    // what the check finds arrives by itself
    b.handleEvent({{"type", "archived_holds"}, {"payload", QVariantMap{{"checking", 0}, {"items", QVariantList{QVariantMap{{"id", "check1"}, {"holds", QVariantMap{{"state", "clear"}}}}}}}}});
    QTRY_COMPARE(pane->property("clear").toList().size(), 1);
    // and stays when it's told while an older answer is on its way
    QTRY_VERIFY(!pane->property("loading").toBool());
    const int before = reads;
    QVERIFY(QMetaObject::invokeMethod(pane, "read"));
    b.handleEvent({{"type", "archived_holds"}, {"payload", QVariantMap{{"checking", 0}, {"items", QVariantList{QVariantMap{{"id", "check1"}, {"holds", QVariantMap{{"state", "clear"}}}}}}}}});
    QTRY_VERIFY(reads > before && !pane->property("loading").toBool());
    QCOMPARE(pane->property("clear").toList().size(), 1);

    // one that holds work: says what would be lost, and only then goes with it
    middle(itemsNamed(row("Move orders to Postgres 17"), "archiveMenu").value(0));
    QTRY_VERIFY(itemsNamed(w->contentItem(), "rowMenu_delete").value(0) && itemsNamed(w->contentItem(), "rowMenu_delete").value(0)->isVisible());
    QVERIFY(settledOn(*w, itemsNamed(w->contentItem(), "rowMenu_delete").value(0)));
    middle(itemsNamed(w->contentItem(), "rowMenu_delete").value(0));
    QTRY_VERIFY(confirm->property("opened").toBool());
    QVERIFY(itemsNamed(cc, "archiveConfirmHeld").value(0)->isVisible());
    mw.shot(w, "archived-confirm-held");
    pressEscapeOnPopup(w, confirm);
    QTRY_VERIFY(!confirm->property("visible").toBool());

    // words look through every one, however new; restore brings it back
    auto *find = item("archiveFind");
    find->forceActiveFocus();
    mw.type(w, "webhooks");
    QTRY_VERIFY(pane->property("shown").toList().size() > 3 && row("Retry failed webhooks"));
    mw.host.log.clear();
    middle(itemsNamed(row("Retry failed webhooks"), "archiveMenu").value(0));
    QTRY_VERIFY(itemsNamed(w->contentItem(), "rowMenu_restore").value(0) && itemsNamed(w->contentItem(), "rowMenu_restore").value(0)->isVisible());
    QVERIFY(settledOn(*w, itemsNamed(w->contentItem(), "rowMenu_restore").value(0)));
    middle(itemsNamed(w->contentItem(), "rowMenu_restore").value(0));
    QTRY_COMPARE(mw.host.changes().size(), 1);
    QCOMPARE(mw.host.changes().first().method, QString("PATCH"));
    QCOMPARE(mw.host.changes().first().body, (QJsonObject{{"archived", false}}));

    // and a click opens one to read
    find->setProperty("text", "loyalty");
    QTRY_VERIFY(row("Loyalty points prototype"));
    QVERIFY(page());
    at(row("Loyalty points prototype"), QPointF(200, 20));
    QTRY_VERIFY(!settings->property("visible").toBool());
    QCOMPARE(b.m_threadId, QString("held1"));
    QVERIFY(reads > 1);
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}
