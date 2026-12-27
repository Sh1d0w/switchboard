#include "switchboard_tests.h"

// The header's timers chip: the next one's time and how many, a tip listing each; a click
// opens the list, whose Cancel deletes that timer (no confirm). The chat's timers are read
// when it opens and again on its `timer` events (one read for a burst); another chat's
// events don't. With none, no chip.
void SwitchboardTests::timersChipListsAndCancels() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch(), m = 60 * 1000;
    auto timer = [&](const char *id, const char *note, qint64 due, int every, int fires) {
        return QJsonObject{{"id", id}, {"project_id", "pj"}, {"thread_id", "th"}, {"note", note}, {"due", due}, {"every_s", every},
                           {"fires", fires}, {"max_fires", every > 0 ? 12 : 1}, {"expires", now + 24 * 60 * m}, {"created", now}};
    };
    QJsonArray timers{timer("tm_1", "Check that the staging deploy finished and its smoke tests pass", now + 12 * m + 10 * 1000, 0, 0),
                      timer("tm_2", "See whether the nightly export job wrote today's file", now + 125 * m, 600, 2)};
    MockGitHost host;
    host.custom = [&timers](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.path == "/threads/th/timers" && r.method == "GET") {
            out = QJsonDocument(timers).toJson();
            return true;
        }
        if (r.path.startsWith("/threads/th/timers/") && r.method == "DELETE") {
            for (int i = 0; i < timers.size(); ++i)
                if ("/threads/th/timers/" + timers[i].toObject()["id"].toString() == r.path) {
                    timers.removeAt(i);
                    out = R"({"ok":true})";
                    return true;
                }
            status = 404;
            out = R"({"error":"not found"})";
            return true;
        }
        return false;
    };
    QmlHarness h(640, 360, host.url());
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Deploy watch"}, {"status", "idle"}});
    h.backend.m_threads.insert("other", QVariantMap{{"id", "other"}, {"project_id", "pj"}, {"title", "Other"}, {"status", "idle"}});
    h.backend.m_threadId = "th";
    h.backend.setEngine(h.view.engine()); // (the requests' callbacks run in it)
    QVERIFY(h.load("import QtQuick\nimport Switchboard\nRectangle { width: 640; height: 360; color: Ui.bg;"
                   " TimersChip { anchors.right: parent.right; anchors.rightMargin: 20; y: 20 } }"));
    auto *chip = qobject_cast<QQuickItem *>(h.find("timersChip"));
    QVERIFY(chip);
    QVERIFY(!chip->isVisible()); // none yet
    emit h.backend.threadSelected(); // the chat opens: its timers are read
    QTRY_COMPARE(h.backend.timers().size(), 2);
    QVERIFY(chip->isVisible());
    QCOMPARE(chip->property("text").toString(), QString("in 12m · 2"));
    const QString tip = chip->property("tip").toString();
    QVERIFY2(tip.startsWith("2 timer") && tip.endsWith("next in 12m"), qPrintable(tip));
    h.shot("timers-chip");

    // timer events: the open chat's are read again, once for a burst; another chat's aren't
    const int reads = host.count("GET", "/threads/th/timers");
    h.backend.handleEvent({{"type", "timer"}, {"thread_id", "other"}, {"payload", QVariantMap{{"action", "set"}}}});
    QVERIFY(!h.backend.m_timersTimer.isActive());
    h.backend.handleEvent({{"type", "timer"}, {"thread_id", "th"}, {"payload", QVariantMap{{"action", "fired"}}}});
    h.backend.handleEvent({{"type", "timer"}, {"thread_id", "th"}, {"payload", QVariantMap{{"action", "ended"}}}});
    QTRY_COMPARE(host.count("GET", "/threads/th/timers"), reads + 1);
    QTest::qWait(300);
    QCOMPARE(host.count("GET", "/threads/th/timers"), reads + 1);

    // the list: each note, when next, and Cancel
    h.click(chip);
    auto *list = h.find("timersList");
    QVERIFY(list);
    QTRY_VERIFY(list->property("visible").toBool());
    QCOMPARE(list->property("margins").toReal(), 8.0); // (kept inside the window, whichever side ••• is on)
    QCOMPARE(chip->property("tip").toString(), QString()); // (no tip over the open list)
    QStringList notes, whens;
    for (QQuickItem *t : itemsNamed(h.view.contentItem(), "timerNote"))
        notes << t->property("text").toString();
    for (QQuickItem *t : itemsNamed(h.view.contentItem(), "timerWhen"))
        whens << t->property("text").toString();
    QCOMPARE(notes, (QStringList{"Check that the staging deploy finished and its smoke tests pass", "See whether the nightly export job wrote today's file"}));
    QCOMPARE(whens, (QStringList{"in 12m", "in 2h 5m, then every 10m · fired 2 of 12"}));
    h.shot("timers-list");
    const auto cancels = itemsNamed(h.view.contentItem(), "timerCancel");
    QCOMPARE(cancels.size(), 2);
    h.click(cancels[0]);
    QTRY_COMPARE(host.count("DELETE", "/threads/th/timers/tm_1"), 1);
    QTRY_COMPARE(h.backend.timers().size(), 1);
    QTRY_COMPARE(chip->property("text").toString(), QString("in 2h 5m"));
    h.shot("timers-list-after-cancel");

    // the last one cancelled: no chip, no list
    h.click(itemsNamed(h.view.contentItem(), "timerCancel").value(0));
    QTRY_VERIFY(h.backend.timers().isEmpty());
    QTRY_VERIFY(!chip->isVisible());
    QTRY_VERIFY(!list->property("visible").toBool());

    // another chat opens: the last one's timers go at once
    timers.append(timer("tm_9", "Later", now + 30 * m, 0, 0));
    h.backend.loadTimers();
    QTRY_COMPARE(h.backend.timers().size(), 1);
    h.backend.m_threadId = "other";
    emit h.backend.threadSelected();
    QVERIFY(h.backend.timers().isEmpty());
    QVERIFY2(h.warnings.filter("TimersChip").isEmpty() && h.warnings.filter("Chip.qml").isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The connected tools, the chat dock's Tools pill (after Skills, as Memory and Skills): how
// many servers the project's agents get (on for it: its own, or on everywhere and not switched
// off), an alert glyph when one isn't connected, unplugged and dimmed without network, dimmed
// with none on; a click lists them with their state and leads to project settings.
void SwitchboardTests::connectedToolsChipListsTheProjectsServers() {
    QString network = "open", linear = "needs_auth";
    bool githubOn = false;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method != "GET" || r.path != "/projects/pj/mcp")
            return false;
        auto server = [](const char *id, const char *name, const char *hostName, const QString &status, bool on, const char *project) {
            return QJsonObject{{"id", id}, {"name", name}, {"host", hostName}, {"status", status}, {"auth", "oauth"}, {"enabled", on},
                               {"project_id", project}, {"global_on", QString(project).isEmpty()}, {"allowed", 14}, {"asked", 7}, {"off", 2}};
        };
        out = QJsonDocument(QJsonObject{{"network", network}, {"servers", QJsonArray{
            server("ms_1", "Jira", "mcp.atlassian.com", "connected", true, ""),
            server("ms_2", "Linear", "mcp.linear.app", linear, true, "pj"),
            server("ms_3", "GitHub", "api.githubcopilot.com", "connected", githubOn, "")}}}).toJson();
        return true;
    };
    QmlHarness h(720, 420, host.url());
    h.backend.m_projectId = "pj";
    h.backend.setEngine(h.view.engine()); // (the requests' callbacks run in it)
    QVERIFY(h.load("import QtQuick\nimport Switchboard\nRectangle { width: 720; height: 420; color: Ui.bg;"
                   " ConnectedToolsChip { id: c; x: 20; y: 20; parts: c.look(0).parts; dim: c.look(0).dim } }"));
    auto *chip = qobject_cast<QQuickItem *>(h.find("connectedToolsChip"));
    QVERIFY(chip);
    // the alert glyph's tint (the last part), or none
    auto glyph = [&]() -> QColor {
        const QVariantList ps = chip->property("parts").toList();
        const QVariantMap last = ps.isEmpty() ? QVariantMap{} : ps.last().toMap();
        return last.value("icon").toString() == "triangle-alert" ? last.value("tint").value<QColor>() : QColor();
    };
    QTRY_COMPARE(dockParts(chip), QStringList({"<plug>", "Tools", "2", "<triangle-alert>"})); // (GitHub is off for the project)
    QCOMPARE(glyph(), h.eval(chip, "Ui.warn").value<QColor>()); // Linear needs a sign-in
    QVERIFY(!chip->property("dim").toBool());
    {
        QStringList compact;
        for (const QVariant &v : h.eval(chip, "look(1).parts").toList()) {
            const QVariantMap m = v.toMap();
            compact << (m.contains("icon") ? "<" + m.value("icon").toString() + ">" : m.value("text").toString());
        }
        QCOMPARE(compact, QStringList({"<plug>", "2", "<triangle-alert>"})); // (the compact forms drop the word, as Memory and Skills)
    }
    QVERIFY2(chip->property("tip").toString().contains("1 of 2 connected tools need attention"), qPrintable(chip->property("tip").toString()));
    h.shot("connected-tools-chip");

    h.click(chip);
    auto *list = h.find("connectedToolsList");
    QVERIFY(list);
    QTRY_VERIFY(list->property("visible").toBool());
    QStringList names, states;
    for (QQuickItem *t : itemsNamed(h.view.contentItem(), "connectedToolName"))
        names << t->property("text").toString();
    for (QQuickItem *t : itemsNamed(h.view.contentItem(), "connectedToolState"))
        states << t->property("text").toString();
    QCOMPARE(names, (QStringList{"Jira", "Linear"}));
    QCOMPARE(states, (QStringList{"Connected", "Sign in again"}));
    QVERIFY(h.texts().contains("mcp.atlassian.com  ·  14 allowed · 7 ask · 2 off"));
    h.shot("connected-tools-list");
    QSignalSpy asked(&h.backend, &Backend::projectSettingsRequested);
    h.click(itemsNamed(h.view.contentItem(), "connectedToolsSettings").value(0));
    QCOMPARE(asked.size(), 1);
    QCOMPARE(asked[0][0].toString(), QString("pj"));
    QCOMPARE(asked[0][1].toString(), QString("network"));
    QTRY_VERIFY(!list->property("visible").toBool());

    // the project's choices change (project_mcp): read again
    linear = "connected";
    githubOn = true;
    h.backend.handleEvent({{"type", "project_mcp"}, {"project_id", "pj"}, {"payload", QVariantMap{}}});
    QTRY_COMPARE(dockParts(chip), QStringList({"<plug>", "Tools", "3"}));
    QVERIFY(!glyph().isValid());
    // one that can't be reached: red, and named in the tip and to a screen reader
    linear = "error";
    h.backend.handleEvent({{"type", "project_mcp"}, {"project_id", "pj"}, {"payload", QVariantMap{}}});
    QTRY_COMPARE(glyph(), h.eval(chip, "Ui.bad").value<QColor>());
    QVERIFY2(chip->property("tip").toString().contains("need attention"), qPrintable(chip->property("tip").toString()));
    linear = "connected";
    // a burst of changes (a switch in project settings is heard several ways): one read
    QTest::qWait(80);
    const int reads = host.count("GET", "/projects/pj/mcp");
    h.backend.handleEvent({{"type", "project_mcp"}, {"project_id", "pj"}, {"payload", QVariantMap{}}});
    emit h.backend.mcpServersChanged();
    emit h.backend.projectChanged();
    h.backend.handleEvent({{"type", "project_mcp"}, {"project_id", "pj"}, {"payload", QVariantMap{}}});
    h.backend.handleEvent({{"type", "project_mcp"}, {"project_id", "other"}, {"payload", QVariantMap{}}}); // (not this project's)
    QTRY_VERIFY(!glyph().isValid());
    QTest::qWait(150);
    QCOMPARE(host.count("GET", "/projects/pj/mcp"), reads + 1);
    // an answer that comes after a newer request's is dropped (the newest counts)
    {
        host.getDelayMs = 250; // the first read is answered late, with what was true then
        githubOn = false;
        emit h.backend.mcpServersChanged();
        QTest::qWait(90); // (asked; not answered yet)
        host.getDelayMs = 0;
        githubOn = true; // …and it changed again meanwhile: asked again, answered at once
        emit h.backend.mcpServersChanged();
        QTest::qWait(400);
        QCOMPARE(dockParts(chip), QStringList({"<plug>", "Tools", "3"}));
    }
    // no network: off
    network = "none";
    emit h.backend.projectChanged();
    QTRY_COMPARE(dockParts(chip).value(0), QString("<unplug>"));
    QVERIFY(chip->property("dim").toBool());
    QVERIFY(chip->property("tip").toString().contains("no network access"));
    // the server can't be asked: what this project showed stays
    network = "open";
    host.custom = [](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.method != "GET" || r.path != "/projects/pj/mcp") return false;
        status = 500;
        out = R"({"error":"boom"})";
        return true;
    };
    emit h.backend.mcpServersChanged();
    QTest::qWait(200);
    QVERIFY(chip->isVisible());
    QCOMPARE(dockParts(chip).value(0), QString("<unplug>"));
    // another project opens: the first one's servers go at once, before the answer
    h.backend.m_projectId = "pj2";
    emit h.backend.projectChanged();
    QCOMPARE(chip->property("servers").toList().size(), 0);
    QCOMPARE(dockParts(chip), QStringList({"<plug>", "Tools"}));
    h.backend.m_projectId = "pj";
    emit h.backend.projectChanged();
    // a keyboard and a screen reader reach it: a button, named, its state in words
    {
        QAccessibleInterface *a = QAccessible::queryAccessibleInterface(chip);
        QVERIFY(a);
        QCOMPARE(a->role(), QAccessible::Button);
        QVERIFY(a->text(QAccessible::Name).contains("connected tool"));
    }
    // none on for it: still there, dimmed; its list says so and leads to project settings
    network = "open";
    githubOn = false;
    host.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method != "GET" || r.path != "/projects/pj/mcp") return false;
        out = R"({"network":"open","servers":[{"id":"ms_1","name":"Jira","status":"connected","enabled":false}]})";
        return true;
    };
    emit h.backend.mcpServersChanged();
    QTRY_COMPARE(dockParts(chip), QStringList({"<plug>", "Tools"}));
    QVERIFY(chip->isVisible());
    QVERIFY(chip->property("dim").toBool());
    QVERIFY(chip->property("tip").toString().contains("No connected tools"));
    h.click(chip);
    QTRY_VERIFY(list->property("visible").toBool());
    QVERIFY(chip->property("active").toBool()); // (marked while its list shows)
    QVERIFY(itemsNamed(h.view.contentItem(), "connectedToolName").isEmpty());
    QVERIFY(h.texts().contains("None are on for this project"));
    QVERIFY(!itemsNamed(h.view.contentItem(), "connectedToolsSettings").isEmpty());
    h.shot("connected-tools-none");
    QVERIFY2(h.warnings.filter("ConnectedToolsChip").isEmpty() && h.warnings.filter("Chip.qml").isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The header pill says what the sidebar says: needs you over working over queued, and what
// a working chat is doing.
void SwitchboardTests::statusPillFollowsTheAgentState() {
    Theme theme;
    QQmlEngine engine;
    engine.addImageProvider("icon", new IconProvider);
    engine.rootContext()->setContextProperty("theme", &theme);
    QQmlComponent c(&engine, QUrl("qrc:/StatusPill.qml"));
    std::unique_ptr<QObject> pill(c.create());
    QVERIFY2(pill, qPrintable(c.errorString()));
    auto label = [&] {
        for (QObject *o : pill->findChildren<QObject *>())
            if (o->inherits("QQuickText"))
                return o->property("text").toString();
        return QString();
    };
    pill->setProperty("status", "running");
    QCOMPARE(label(), QString("Working"));
    pill->setProperty("activity", "Running go test");
    QCOMPARE(label(), QString("Running go test"));
    pill->setProperty("agentState", "needs");
    QCOMPARE(label(), QString("Needs you"));
    pill->setProperty("status", "idle");
    pill->setProperty("agentState", "queued");
    QCOMPARE(label(), QString("Queued"));
    pill->setProperty("agentState", "idle");
    QCOMPARE(label(), QString("Idle"));
    pill->setProperty("agentState", "done");
    QCOMPARE(label(), QString("Done"));
    pill->setProperty("agentState", "error");
    QCOMPARE(label(), QString("Error"));
    pill->setProperty("agentState", "waiting"); // (its model couldn't be reached: it carries on by itself)
    QCOMPARE(label(), QString("Waiting for the model"));
    // one width whatever it says, so nothing beside it in the header moves; a long activity
    // elides inside it (and shows whole on hover)
    auto *item = qobject_cast<QQuickItem *>(pill.get());
    // (sized for every activity a working chat may show: the chat header gives it the list)
    const QStringList words = ChatModel::stageWords();
    QVERIFY(words.size() > 20);
    pill->setProperty("activityWords", words);
    const qreal width = item->implicitWidth();
    QVERIFY(width > 60);
    QCOMPARE(asVariant(pill->property("sizedFor")).toList().size(), 8 + 12 + words.size()); // (its states, the start's steps, each activity: one word each)
    // (as wide as its widest word, which is well under the cap: not the cap itself)
    QVERIFY2(pill->property("textRoom").toReal() < 22 * 12 - 20, qPrintable(pill->property("textRoom").toString()));
    pill->setProperty("agentState", "");
    pill->setProperty("status", "running");
    // every word it can say fits whole: each activity ChatModel::stage answers (asked of
    // it tool by tool and kind by kind, so a new one can't be missed), each start step
    QStringList said = words;
    for (const char *tool : {"spawn_agent", "wait_for_messages", "send_message", "read_mail", "team_status", "drop_pending", "report", "ask_user",
                             "attach", "web_search", "mcp_tools", "mcp_call", "push_branch", "open_pull_request", "memory_read", "memory_write",
                             "artifact_delete", "artifact_search", "artifact_list", "artifact_read", "artifact_write", "artifact_edit", "something_new"}) {
        const QString w = ChatModel::stage("other", QString("switchboard_") + tool);
        QVERIFY2(words.contains(w), qPrintable(QString("%1 says “%2”, which the pill isn't sized for").arg(QLatin1String(tool), w)));
    }
    for (const char *kind : {"read", "edit", "delete", "move", "search", "execute", "fetch", "think", "other", ""}) {
        const QString w = ChatModel::stage(kind, "x");
        QVERIFY2(words.contains(w), qPrintable(QString("kind %1 says “%2”, which the pill isn't sized for").arg(QLatin1String(kind), w)));
    }
    QVERIFY(words.contains(ChatModel::stage("other", "TodoWrite")));
    said << "Thinking" << "Downloading image 12/40" << "Downloading image 88/88" << "Waiting for a machine" << "Fetching repositories"
         << "Preparing workspace" << "Starting agent" << "Sending image" << "Checking image" << "Building image" << "Starting";
    for (const QString &a : std::as_const(said)) {
        pill->setProperty("activity", a);
        QCOMPARE(label(), a);
        QCOMPARE(item->implicitWidth(), width);
        QVERIFY2(!pill->property("truncated").toBool(), qPrintable(a + " is cut off"));
    }
    for (const char *st : {"needs", "queued", "idle", "done", "stopped", "error", "waiting"}) {
        pill->setProperty("agentState", st);
        QCOMPARE(item->implicitWidth(), width);
        QVERIFY2(!pill->property("truncated").toBool(), st);
    }
    // a longer one (a server's or a machine's name) is cut off inside the same width
    pill->setProperty("agentState", "");
    pill->setProperty("activity", "Using Atlassian Confluence and a very long server name indeed, longer than any pill");
    QCOMPARE(item->implicitWidth(), width);
    QVERIFY(pill->property("truncated").toBool());
    QVERIFY(width <= 9 + 12 + 6 + 22 * 12 + 2 + 9 + 1); // (never wider than its cap, whatever the words)
}

// A start that takes a while shows its steps (start_phase events): the header pill in a
// few words, the card under the transcript step by step; both go when the start ends.
void SwitchboardTests::startShowsItsSteps() {
    QmlHarness h(820, 440);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Plan context gauge tooltip rework"}, {"status", "starting"}});
    h.backend.m_threadId = "th";
    QVERIFY(h.load("import QtQuick\nimport Switchboard\nRectangle { width: 820; height: 440; color: Ui.bg;"
                   " Column { y: 20; width: parent.width; spacing: 14;"
                   "  StatusPill { objectName: 'pill'; x: 30; status: backend.thread.status || 'idle'; start: backend.thread.start || null }"
                   "  StartProgress { objectName: 'steps'; width: parent.width; animated: false; start: backend.thread.start || null;"
                   "   starting: backend.thread.status === 'starting' } } }"));
    auto *pill = h.find("pill");
    auto *steps = h.find("steps");
    QVERIFY(pill && steps);
    auto label = [&] {
        for (QObject *o : pill->findChildren<QObject *>())
            if (o->inherits("QQuickText"))
                return o->property("text").toString();
        return QString();
    };
    auto phase = [&](const QVariantMap &extra) {
        QVariantMap p{{"remote", true}, {"machine", "harbor-box"}, {"began", now - 250000}};
        for (auto it = extra.begin(); it != extra.end(); ++it)
            p.insert(it.key(), it.value());
        h.backend.handleEvent({{"type", "start_phase"}, {"project_id", "pj"}, {"thread_id", "th"}, {"payload", p}});
    };
    QCOMPARE(label(), QString("Starting")); // no step yet
    QVERIFY(!steps->property("shown").toBool());

    // a quick step of a start just begun: the dots' words only
    h.backend.m_threads["th"] = QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"status", "starting"}};
    phase({{"phase", "image"}, {"since", now}, {"began", now}});
    QCOMPARE(label(), QString("Checking image"));
    QVERIFY(!steps->property("shown").toBool());

    // the image is built: the card shows, and says why
    phase({{"phase", "image"}, {"built", true}, {"since", now - 161000}});
    QCOMPARE(label(), QString("Building image"));
    QVERIFY(steps->property("shown").toBool());
    h.shot("start-building-image");

    // (the server says what each finished step took, and that this start built the image)
    phase({{"phase", "sending"}, {"since", now - 40000}, {"image_built", true}, {"took", QVariantMap{{"image", 121000}}}});
    QCOMPARE(label(), QString("Sending image"));
    QVERIFY(steps->property("imageBuilt").toBool());
    QCOMPARE(steps->property("took").toMap().value("image").toInt(), 121000);
    phase({{"phase", "repos"}, {"since", now - 38000}, {"image_built", true}, {"took", QVariantMap{{"image", 121000}, {"sending", 2000}}}});
    phase({{"phase", "pulling"}, {"since", now - 37000}, {"image_built", true}, {"took", QVariantMap{{"image", 121000}, {"sending", 2000}, {"repos", 1000}}}});
    QCOMPARE(label(), QString("Downloading image"));
    phase({{"phase", "pulling"}, {"since", now - 37000}, {"done", 3}, {"total", 7}, {"image_built", true},
           {"took", QVariantMap{{"image", 121000}, {"sending", 2000}, {"repos", 1000}}}});
    QCOMPARE(label(), QString("Downloading image 3/7"));
    QVERIFY(steps->property("shown").toBool());
    h.shot("start-pulling");

    // the machine copies the project's repositories (its first chat of the project there):
    // the workspace step counts them and the bytes received, and the card says it's once
    auto cardText = [&] {
        QStringList out;
        for (QObject *o : steps->findChildren<QObject *>())
            if (o->inherits("QQuickText") && o->property("visible").toBool())
                out << o->property("text").toString();
        return out.join("\n");
    };
    const QVariantMap tookPulled{{"image", 121000}, {"sending", 2000}, {"repos", 1000}, {"pulling", 36000}};
    phase({{"phase", "workspace"}, {"since", now - 754000}, {"done", 20}, {"total", 21}, {"bytes", qint64(2254857830)}, {"took", tookPulled}});
    QCOMPARE(label(), QString("Copying repositories 20/21"));
    QVERIFY(steps->property("copying").toBool());
    QVERIFY(steps->property("shown").toBool());
    // (the step rows are a Repeater's: their words are asked of the card, as its rows do)
    auto call = [&](const char *fn, const QVariant &a1, const QVariant &a2 = {}) {
        QVariant ret;
        if (a2.isValid())
            QMetaObject::invokeMethod(steps, fn, Q_RETURN_ARG(QVariant, ret), Q_ARG(QVariant, a1), Q_ARG(QVariant, a2));
        else
            QMetaObject::invokeMethod(steps, fn, Q_RETURN_ARG(QVariant, ret), Q_ARG(QVariant, a1));
        return ret.toString();
    };
    QCOMPARE(call("title", "workspace"), QString("Copying the repositories to harbor-box"));
    QVERIFY2(call("detail", "workspace", "now").startsWith("20 of 21 repositories · 2.1 GB · "), qPrintable(call("detail", "workspace", "now")));
    QVERIFY2(cardText().contains("harbor-box gets the project's repositories once; its later starts fetch only what's new."), qPrintable(cardText()));
    h.shot("start-copying-repositories");
    // copied: the rest of the workspace step, in its usual words
    phase({{"phase", "workspace"}, {"since", now - 754000}, {"took", tookPulled}});
    QCOMPARE(label(), QString("Preparing workspace"));
    QVERIFY(!steps->property("copying").toBool());
    QCOMPARE(call("title", "workspace"), QString("Preparing the workspace"));

    phase({{"phase", "agent"}, {"since", now}});
    QCOMPARE(label(), QString("Starting agent"));
    // the runner said hello: the start is over
    h.backend.handleEvent({{"type", "status"}, {"project_id", "pj"}, {"thread_id", "th"}, {"payload", QVariantMap{{"status", "idle"}}}});
    QVERIFY(!h.backend.thread().contains("start"));
    QVERIFY(!steps->property("shown").toBool());
    QCOMPARE(label(), QString("Idle"));
    // a later start begins afresh
    h.backend.handleEvent({{"type", "status"}, {"project_id", "pj"}, {"thread_id", "th"}, {"payload", QVariantMap{{"status", "starting"}}}});
    phase({{"phase", "workspace"}, {"since", now}, {"began", now}, {"remote", false}, {"machine", ""}});
    QVERIFY(steps->property("took").toMap().isEmpty());
    QCOMPARE(label(), QString("Preparing workspace"));

    // the machine builds the project's image on the base it has (nothing sent, nothing
    // downloaded: those steps pass); the times are by the server's clock (here 10 minutes
    // ahead of this one's)
    const qint64 srv = now + 600000;
    phase({{"phase", "building"}, {"since", srv - 37000}, {"began", srv - 90000}, {"now", srv}, {"took", QVariantMap{{"repos", 1000}}}});
    QCOMPARE(label(), QString("Building image"));
    QVERIFY(steps->property("shown").toBool());
    QCOMPARE(steps->property("steps").toStringList(), QStringList({"image", "repos", "pulling", "building", "workspace", "agent"}));
    QVERIFY2(cardText().contains("harbor-box builds the project's image (it changed: a Switchboard update, a new bootstrap script or a build secret)."), qPrintable(cardText()));
    // after a download of the base: both steps, in that order (and the base sent first, once)
    phase({{"phase", "building"}, {"since", srv - 37000}, {"began", srv - 90000}, {"now", srv},
           {"took", QVariantMap{{"sending", 3000}, {"repos", 1000}, {"pulling", 52000}}}});
    QCOMPARE(steps->property("steps").toStringList(), QStringList({"image", "sending", "repos", "pulling", "building", "workspace", "agent"}));
    const qint64 ahead = qint64(steps->property("serverNow").toDouble()) - QDateTime::currentMSecsSinceEpoch();
    QVERIFY2(ahead > 590000 && ahead < 610000, qPrintable(QString::number(ahead)));
    h.shot("start-machine-builds");
    // a new chat waiting for any machine: none is named
    phase({{"phase", "machine"}, {"since", srv - 12000}, {"began", srv - 12000}, {"now", srv}, {"remote", false}, {"machine", ""}, {"took", QVariantMap{}}});
    QCOMPARE(label(), QString("Waiting for a machine"));
    QVERIFY(steps->property("shown").toBool());
    h.shot("start-waiting-for-a-machine");
    // a GET asked before that step came is older: it doesn't take the chat back
    QVariantMap t = h.backend.m_threads.value("th").toMap();
    Backend::applyStart(t, QVariantMap{{"phase", "repos"}, {"now", srv - 5000}});
    QCOMPARE(t.value("start").toMap().value("phase").toString(), QString("machine"));
    Backend::applyStart(t, QVariantMap{}); // none, while it starts: says nothing
    QVERIFY(t.contains("start"));
    Backend::applyStart(t, QVariantMap{{"phase", "workspace"}, {"now", srv + 5000}});
    QCOMPARE(t.value("start").toMap().value("phase").toString(), QString("workspace"));
}

// ===== the chat dock (ChatDock.qml): its views as pills under the header, each opening large =====

// The dock in the window, dark and light: the coordinator's pills (its agents' requests with
// the trouble glyph; the project's artifacts, memory, skills), an agent's, a pill opens its
// view and the shown one closes it. Pictures with SB_SHOTS (dock-*).
void SwitchboardTests::chatDockInTheWindow() {
    for (const QString look : {"dark", "light"}) {
        QTemporaryDir themeDir;
        QDir(themeDir.path()).mkpath("theme");
        QFile colors(themeDir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly));
        colors.write(paletteToml(look));
        colors.close();
        const QByteArray oldTheme = qgetenv("SB_TEST_THEME");
        qputenv("SB_TEST_THEME", themeDir.path().toUtf8());
        MainWindowHarness mw;
        if (oldTheme.isEmpty()) qunsetenv("SB_TEST_THEME"); else qputenv("SB_TEST_THEME", oldTheme);
        QVERIFY(mw.ready);
        seedDock(mw);
        std::unique_ptr<QQmlApplicationEngine> engine;
        QQuickWindow *w = mw.open(engine);
        QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
        QObject *toast = w->findChild<QObject *>("toast");
        auto shot = [&](const QString &name, QQuickItem *hover = nullptr) {
            if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
                toast->setProperty("shown", false);
                // (the pointer on a pill shows its hover and tooltip; else out of the way)
                QTest::mouseMove(w, hover ? hover->mapToScene(QPointF(hover->width() / 2, hover->height() / 2)).toPoint() : QPoint(w->width() / 2, w->height() / 2));
                QTest::qWait(hover ? 900 : 700);
                w->grabWindow().save(dir + "/dock-" + name + "-" + look + ".png");
            }
        };
        auto named = [&](const char *name) { return itemsNamed(w->findChild<QQuickItem *>("chatPane"), name).value(0); };
        auto click = [&](QQuickItem *i) {
            QTest::qWait(30);
            QTest::mouseClick(w, Qt::LeftButton, {}, i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint());
        };
        QQuickItem *dock = named("chatDock"), *pulls = named("dockPulls");
        QQuickItem *arts = named("dockArtifacts");
        QVERIFY(toast && dock && pulls && arts);
        QVERIFY(!named("dockChanges")); // (a request's changes are in its view)
        QVERIFY(!named("dockMemory") && !named("dockSkills")); // (in the ••• menu)
        QVERIFY(dock->parentItem() && dock->mapToItem(named("chatHeader"), QPointF(0, 0)).y() >= 0); // (in the header's row)
        QVERIFY(!w->findChild<QObject *>("inspector")); // (no side panel)
        auto view = [&] { return w->property("openView").toString(); }; // the dock view open over the window
        auto esc = [&] { QTest::keyClick(w, Qt::Key_Escape); QTRY_COMPARE(view(), QString()); QTest::qWait(250); };

        // ---- the coordinator ----
        QTRY_VERIFY(dock->isVisible());
        QCOMPARE(dockParts(pulls), QStringList({"<git-pull-request>", "1", "<triangle-alert>"}));
        const QString pullsTip = pulls->property("tip").toString();
        QCOMPARE(pullsTip, QString("1 open pull request · 1 failing"));
        QCOMPARE(dockParts(arts), QStringList({"<layers>", "12"}));
        QCOMPARE(arts->property("tip").toString(), QString("12 artifacts in this project"));
        shot("coordinator");
        shot("coordinator-hover", pulls);
        QTest::qWait(400);
        QCOMPARE(mw.host.count("GET", "/threads/main/changes"), 0); // (no changes to read)
        // a pill opens its view over the window; the coordinator's lists only open requests
        click(pulls);
        QTRY_COMPARE(view(), QString("pulls"));
        QTRY_VERIFY(pulls->property("active").toBool());
        QObject *pullsDlg = w->findChild<QObject *>("pullsDialog");
        QCOMPARE(pullsDlg->property("title").toString(), QString("Open pull requests"));
        QObject *pp = pullsDlg->findChild<QObject *>("pullsPanel");
        QVERIFY(pp && pp->property("openOnly").toBool());
        const QString summary = pullsDlg->property("note").toString();
        QVERIFY2(summary == "1 open", qPrintable(summary)); // (this chat's tree, open only: no merged or closed)
        shot("coordinator-panel");
        // Esc steps out of a request's confirm step, then back to the list, then closes the view
        QMetaObject::invokeMethod(pp, "openDetail", Q_ARG(QVariant, "portal"), Q_ARG(QVariant, 42));
        QObject *pd = nullptr;
        QTRY_VERIFY((pd = pp->findChild<QObject *>("pullDetail")));
        pd->setProperty("confirming", true);
        QTRY_VERIFY(pd->property("activeFocus").toBool());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(!pd->property("confirming").toBool());
        QVERIFY(pp->property("detail").isValid() && !pp->property("detail").isNull());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_VERIFY(pp->property("detail").isNull());
        QVERIFY(pullsDlg->property("visible").toBool());
        QTest::keyClick(w, Qt::Key_Escape);
        QTRY_COMPARE(view(), QString());
        click(pulls);
        QTRY_COMPARE(view(), QString("pulls"));
        // a click outside it (the header's Artifacts pill) closes it, and reaches nothing under it
        click(arts);
        QTRY_COMPARE(view(), QString());
        QVERIFY(!arts->property("active").toBool());
        QVERIFY(!pulls->property("active").toBool());
        QTest::qWait(250);
        QVERIFY(!w->property("popupOpen").toBool());
        click(arts);
        QTRY_COMPARE(view(), QString("artifacts"));
        QVERIFY(arts->property("active").toBool());
        QVERIFY(!pulls->property("active").toBool());
        QVERIFY(itemsNamed(w->contentItem(), "artifactList").value(0)->isVisible()); // the list, nothing picked yet
        QTRY_COMPARE(itemsNamed(w->contentItem(), "artifactRow").size(), 12);
        shot("coordinator-artifacts");
        // another view's key: that one instead; its own key: closed
        winDo(w, "win.inspect('memory')");
        QTRY_COMPARE(view(), QString("memory"));
        winDo(w, "win.inspect('memory')");
        QTRY_COMPARE(view(), QString());
        QTest::qWait(250);

        // ---- an agent ----
        mw.backend.selectThread("h1");
        QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request-draft>", "#42", "<circle-x>"}));
        QCOMPARE(pulls->property("tip").toString(), QString("1 open pull request · 1 failing"));
        QTest::qWait(300);
        QCOMPARE(mw.host.count("GET", "/threads/h1/changes"), 0); // (read only when the requests show)
        // an agent's pull requests: every state, its title as before
        winDo(w, "win.inspect('pulls')");
        QTRY_COMPARE(view(), QString("pulls"));
        QCOMPARE(w->findChild<QObject *>("pullsDialog")->property("title").toString(), QString("Pull requests"));
        QVERIFY(!w->findChild<QObject *>("pullsDialog")->findChild<QObject *>("pullsPanel")->property("openOnly").toBool());
        // what its branch has that no request shows
        QTRY_COMPARE(itemsNamed(w->contentItem(), "branchRow").size(), 1);
        QCOMPARE(mw.host.count("GET", "/threads/h1/changes"), 1);
        shot("agent-panel");
        winDo(w, "win.inspect('pulls')"); // its own key: closed
        QTRY_COMPARE(view(), QString());
        QTest::qWait(250);
        shot("agent");
        shot("agent-hover", pulls);
        // its Artifacts: the three made in its chat; Show all widens to the project's, until
        // the view closes
        QTRY_VERIFY2(dockParts(arts).contains("3") && !dockParts(arts).contains("12"), qPrintable(dockParts(arts).join(" ")));
        QVERIFY2(arts->property("tip").toString().contains("3 artifacts from this chat"), qPrintable(arts->property("tip").toString()));
        click(arts);
        QTRY_COMPARE(view(), QString("artifacts"));
        QTRY_COMPARE(itemsNamed(w->contentItem(), "artifactRow").size(), 3);
        { // (the server's list for the chat, not the project's list filtered: old1 is only in the former)
            QStringList titles;
            for (QQuickItem *r : itemsNamed(w->contentItem(), "artifactRow"))
                titles << asVariant(r->property("modelData")).toMap().value("id").toString();
            titles.sort();
            QCOMPARE(titles, (QStringList{"ar2", "ar3", "old1"}));
        }
        shot("agent-artifacts");
        // (the view's opening transition is over: a Popup is "opened" once its enter transition ended)
        QTRY_VERIFY(w->findChild<QObject *>("artifactViewer")->property("opened").toBool());
        QCOMPARE(itemsNamed(w->contentItem(), "artifactScopeSwitch").size(), 1);
        QCOMPARE(itemsNamed(w->contentItem(), "artifactScopeSwitch").value(0)->property("text").toString(), QString("Show all (12)"));
        click(itemsNamed(w->contentItem(), "artifactScopeSwitch").value(0));
        QTRY_COMPARE(itemsNamed(w->contentItem(), "artifactRow").size(), 12);
        esc();
        click(arts);
        QTRY_COMPARE(view(), QString("artifacts"));
        QTRY_COMPARE(itemsNamed(w->contentItem(), "artifactRow").size(), 3);
        esc();

        // ---- the smallest window (a 636 px chat beside the sidebar; with no side panel the
        //      chat is never narrower): the numbers stay, and the pills open their views ----
        w->resize(900, 860);
        QTest::qWait(450);
        QVERIFY(dockParts(pulls).contains("#42"));
        QVERIFY(dockParts(pulls).contains("<circle-x>"));
        qDebug() << "window 900: chat" << named("chatPane")->width() << "dock form" << dock->property("level").toInt();
        shot("agent-narrowest");
        winDo(w, "win.inspect('skills')"); // (Skills: by its key, or the ••• menu)
        QTRY_COMPARE(view(), QString("skills"));
        shot("agent-skills-narrow");
        esc();
        click(pulls);
        QTRY_COMPARE(view(), QString("pulls"));
        esc();
        w->resize(1320, 860);

        // ---- the other agent: merged, nothing committed; its sibling's failing ----
        mw.backend.selectThread("h2");
        QTRY_COMPARE(dockParts(pulls), QStringList({"<git-merge>", "#44", "<circle-x>"}));
        QVERIFY(pulls->property("tip").toString().contains("1 elsewhere needs attention"));
        shot("agent-trouble-elsewhere", pulls);
        QVERIFY(!pulls->property("dim").toBool());
        // a turn ends while h1's requests show: what its branch has is read again
        mw.backend.selectThread("h1");
        winDo(w, "win.inspect('pulls')");
        QTRY_COMPARE(itemsNamed(w->contentItem(), "branchRow").size(), 1);
        const int read = mw.host.count("GET", "/threads/h1/changes");
        auto setStatus = [&](const char *s) {
            QVariantMap t = mw.backend.m_threads.value("h1").toMap();
            t.insert("status", s);
            mw.backend.m_threads.insert("h1", t);
            emit mw.backend.threadChanged();
        };
        setStatus("running");
        QTest::qWait(100);
        QCOMPARE(mw.host.count("GET", "/threads/h1/changes"), read); // (nothing read while it works)
        setStatus("idle");
        QTRY_COMPARE(mw.host.count("GET", "/threads/h1/changes"), read + 1);
        esc();
        QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
        engine.reset();
    }
}

// The pull-request pill's states, in an agent's chat and the coordinator's: nothing (dimmed,
// and where the project's are), closed only (dimmed), merged, one open with its status glyph
// (first match: conflict, changes requested, failing, pending, passing), several (the worst).
void SwitchboardTests::chatDockPullRequestStates() {
    QmlHarness h(900, 80);
    stubPulls(h.backend);
    QVERIFY(h.load("import QtQuick\nRectangle { color: Ui.bg\n ChatDock { objectName: \"dock\"; width: parent.width; lean: backend.thread.kind === \"orchestrator\" && !backend.thread.parent_id } }"));
    auto *dock = qobject_cast<QQuickItem *>(h.find("dock"));
    QVERIFY(dock);
    QQuickItem *pulls = itemsNamed(dock, "dockPulls").value(0);
    QVERIFY(pulls);
    const QVariantList all = h.backend.m_pulls;
    auto pick = [&](std::initializer_list<int> numbers, std::function<void(QVariantMap &)> change = nullptr) {
        QVariantList out;
        for (const QVariant &v : all) {
            QVariantMap p = v.toMap();
            if (std::find(numbers.begin(), numbers.end(), p.value("number").toInt()) == numbers.end())
                continue;
            if (change)
                change(p);
            out << p;
        }
        h.backend.m_pulls = out;
        emit h.backend.pullsChanged();
    };
    auto tip = [&] { return pulls->property("tip").toString(); };
    auto dim = [&] { return pulls->property("dim").toBool(); };
    h.backend.m_threadId = "th_a"; // an agent
    emit h.backend.threadSelected();
    emit h.backend.threadChanged();
    pick({});
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request>"}));
    QVERIFY(dim());
    QCOMPARE(tip(), QString("No open pull requests"));
    pick({44}, [](QVariantMap &p) { p["changes_requested"] = false; }); // (another agent's, fine)
    QTRY_COMPARE(tip(), QString("No open pull requests · 1 open elsewhere"));
    QCOMPARE(dockParts(pulls), QStringList({"<git-pull-request>"}));
    QVERIFY(dim());
    // ... with changes requested: its glyph shows here too (not counted), and the tip says so
    pick({44});
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request>", "<message-square-diff>"}));
    QVERIFY(!dim());
    QCOMPARE(tip(), QString("No open pull requests · 1 elsewhere needs attention"));
    pick({38}); // closed only
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request-closed>", "#38"}));
    QVERIFY(dim());
    pick({38, 9}, [](QVariantMap &p) { p["thread_id"] = "th_a"; }); // merged and closed
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-merge>", "#9"}));
    QVERIFY(!dim());
    pick({38, 9}, [](QVariantMap &p) { p["thread_id"] = "th_a"; p["state"] = "merged"; });
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-merge>", "2"}));
    // one open: the state's icon (Draft says so), its number, one glyph
    pick({42}, [](QVariantMap &p) { p["draft"] = false; p["conflict"] = false; p["checks"] = "passing"; });
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request>", "#42", "<circle-check>"}));
    QVERIFY(!dim());
    QCOMPARE(tip(), QString("1 open pull request"));
    QCOMPARE(pulls->property("parts").toList().value(0).toMap().value("tint").value<QColor>(), h.eval(pulls, "Ui.ok").value<QColor>()); // (open)
    // its own fine, a sibling's failing and another's in conflict: the worst of theirs is added
    pick({42, 44, 45}, [](QVariantMap &p) {
        const int n = p["number"].toInt();
        p["draft"] = false; p["changes_requested"] = false;
        p["conflict"] = n == 45; p["checks"] = n == 42 ? "passing" : "failing";
    });
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request>", "#42", "<circle-check>", "<triangle-alert>"}));
    QCOMPARE(tip(), QString("1 open pull request · 2 elsewhere need attention"));
    // its own in trouble: that glyph alone (one trouble signal), in the tip too
    pick({42, 44}, [](QVariantMap &p) { p["draft"] = false; p["changes_requested"] = false; p["conflict"] = false; p["checks"] = "failing"; });
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request>", "#42", "<circle-x>"}));
    QCOMPARE(tip(), QString("1 open pull request · 1 failing"));
    // merged here, trouble elsewhere
    pick({9, 44}, [](QVariantMap &p) { if (p["number"].toInt() == 9) p["thread_id"] = "th_a"; });
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-merge>", "#9", "<message-square-diff>"}));
    QVERIFY(!dim());
    pick({42}, [](QVariantMap &p) { p["checks"] = "pending"; p["conflict"] = false; });
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request-draft>", "#42", "<loader>"}));
    pick({42}, [](QVariantMap &p) { p["checks"] = "failing"; p["conflict"] = false; });
    QTRY_COMPARE(dockParts(pulls).last(), QString("<circle-x>"));
    pick({42}, [](QVariantMap &p) { p["checks"] = "failing"; p["changes_requested"] = true; p["conflict"] = false; });
    QTRY_COMPARE(dockParts(pulls).last(), QString("<message-square-diff>"));
    pick({42}); // a conflict (and failing checks): the conflict
    QTRY_COMPARE(dockParts(pulls).last(), QString("<triangle-alert>"));
    QCOMPARE(tip(), QString("1 open pull request · 1 failing · 1 conflict"));
    pick({42}, [](QVariantMap &p) { p["checks"] = "unknown"; p["conflict"] = false; });
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request-draft>", "#42"})); // (no glyph)
    // several open: how many, and the worst glyph across them
    pick({42, 44}, [](QVariantMap &p) { p["thread_id"] = "th_a"; p["conflict"] = false; p["checks"] = p["number"].toInt() == 42 ? "pending" : "passing"; p["changes_requested"] = p["number"].toInt() == 44; });
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request>", "2", "<message-square-diff>"}));
    // the coordinator: its agents' open requests, and the trouble glyph when one needs a look
    h.backend.m_threadId = "th_main";
    emit h.backend.threadSelected();
    emit h.backend.threadChanged();
    pick({42, 44, 45}, [](QVariantMap &p) { p["conflict"] = false; p["changes_requested"] = false; p["checks"] = "passing"; });
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request>", "2"}));
    QCOMPARE(tip(), QString("2 open pull requests"));
    pick({42, 44, 45});
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request>", "2", "<triangle-alert>"}));
    // its agents' fine, another chat's failing: the glyph, not in the count
    pick({42, 44, 45}, [](QVariantMap &p) { p["conflict"] = false; p["changes_requested"] = false; p["checks"] = p["number"].toInt() == 45 ? "failing" : "passing"; });
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request>", "2", "<triangle-alert>"}));
    QCOMPARE(tip(), QString("2 open pull requests · 1 elsewhere needs attention"));
    pick({9, 45}, [](QVariantMap &p) { p["checks"] = p["number"].toInt() == 45 ? "pending" : "passing"; p["changes_requested"] = p["number"].toInt() == 45; });
    // (its agents' merged request isn't shown: the coordinator counts what's open; the red alert
    //  for trouble elsewhere, whatever the trouble)
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request>", "<triangle-alert>"}));
    QVERIFY(!dim());
    QCOMPARE(tip(), QString("No open pull requests · 1 elsewhere needs attention"));
    pick({});
    QTRY_COMPARE(dockParts(pulls), QStringList({"<git-pull-request>"}));
    QVERIFY(dim());
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Review comments not sent yet: how many, on the Pull requests pill (its requests or not).
void SwitchboardTests::chatDockCountsUnsentComments() {
    QmlHarness h(1000, 80);
    stubPulls(h.backend);
    h.backend.m_threadId = "th_a";
    QVERIFY(h.load("import QtQuick\nRectangle { color: Ui.bg\n ChatDock { objectName: \"dock\"; width: parent.width } }"));
    auto *dock = qobject_cast<QQuickItem *>(h.find("dock"));
    QVERIFY(dock);
    QQuickItem *chip = itemsNamed(dock, "dockPulls").value(0);
    QVERIFY(chip);
    const QStringList before = dockParts(chip);
    h.eval(dock, "Review.comments = [{id: 'c1', state: 'draft'}, {id: 'c2', state: 'draft'}, {id: 'c3', state: 'open'}]");
    QTRY_COMPARE(dockParts(chip), before + QStringList({"<message-square-diff>", "2"}));
    QVERIFY(chip->property("tip").toString().endsWith("2 comments not sent"));
    h.backend.m_pulls.clear();
    emit h.backend.pullsChanged();
    QTRY_COMPARE(dockParts(chip), QStringList({"<git-pull-request>", "<message-square-diff>", "2"}));
    QVERIFY(!chip->property("dim").toBool());
    h.eval(dock, "Review.shownFor = 'th_b'; Review.comments = [{id: 'c9', state: 'draft'}]"); // another chat's
    QTRY_COMPARE(dockParts(chip), QStringList({"<git-pull-request>"}));
    h.eval(dock, "Review.shownFor = ''; Review.comments = []");
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Right to left: the dock mirrors (Pull requests at the right, Artifacts to its left).
void SwitchboardTests::chatDockRightToLeft() {
    QGuiApplication::setLayoutDirection(Qt::RightToLeft);
    auto restore = qScopeGuard([] { QGuiApplication::setLayoutDirection(Qt::LeftToRight); });
    QmlHarness h(900, 60);
    stubPulls(h.backend);
    h.backend.m_threadId = "th_a";
    QVERIFY(h.load("import QtQuick\nRectangle { color: Ui.bg; LayoutMirroring.enabled: true; LayoutMirroring.childrenInherit: true\n"
                   " ChatDock { objectName: \"dock\"; anchors.right: parent.right } }"));
    auto *dock = qobject_cast<QQuickItem *>(h.find("dock"));
    QVERIFY(dock);
    QQuickItem *pulls = itemsNamed(dock, "dockPulls").value(0), *arts = itemsNamed(dock, "dockArtifacts").value(0);
    QVERIFY(pulls && arts);
    auto right = [&](QQuickItem *i) { return i->mapToItem(dock, QPointF(i->width(), 0)).x(); };
    QTRY_VERIFY(right(pulls) > right(arts));
    h.shot("dock-rtl");
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Opt-in check of a chat's timers on a live server, with pictures: SB_SETTINGS_SERVER the
// server (a scratch one: a timer is cancelled), SB_SHOTS the folder, SB_TIMER_CHAT a chat
// with at least two timers, one due within ~3 minutes. The chip and its tip, the live
// `fired` line and the chip following it, the list, and a Cancel with its live line.
void SwitchboardTests::timersLiveShots() {
    const QString server = qEnvironmentVariable("SB_SETTINGS_SERVER"), dir = qEnvironmentVariable("SB_SHOTS"),
                  chat = qEnvironmentVariable("SB_TIMER_CHAT");
    if (server.isEmpty() || dir.isEmpty() || chat.isEmpty())
        QSKIP("set SB_SETTINGS_SERVER, SB_SHOTS and SB_TIMER_CHAT");
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    Theme theme(qEnvironmentVariable("SB_SHOT_THEME"));
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Schedule schedule;
    HostSetup hostSetup;
    Backend backend(server);
    QObject::connect(&backend, &Backend::threadsChanged, &md, [&] { md.setChatTitles(backend.chatTitles()); });
    backend.m_projectId = "-";
    backend.refresh();
    QTest::qWait(2500);
    QQuickView view;
    backend.setEngine(view.engine());
    view.engine()->addImageProvider("icon", new IconProvider);
    QStringList warnings;
    QObject::connect(view.engine(), &QQmlEngine::warnings, [&warnings](const QList<QQmlError> &ws) {
        for (const auto &x : ws)
            warnings << x.toString();
    });
    for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
             {"theme", &theme}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", &md}, {"preview", &preview}, {"clipboard", &clipboard},
             {"schedule", &schedule}, {"hostSetup", &hostSetup}, {"swbctl", Swbctl::shared()}})
        view.rootContext()->setContextProperty(name, obj);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/ChatPane.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(1180, 760);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    int shotNo = 0;
    auto shot = [&](const QString &name) {
        QTest::qWait(500);
        view.grabWindow().save(dir + QString("/timers-live-%1-%2.png").arg(++shotNo).arg(name));
    };
    auto lines = [&] {
        QStringList out;
        for (const auto &it : backend.m_chat.items())
            if (it.kind == "system" && it.meta.value("icon") == "timer")
                out << it.title;
        return out;
    };
    backend.selectThread(chat);
    QTRY_VERIFY_WITH_TIMEOUT(backend.timers().size() >= 2, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!backend.historyLoading(), 10000);
    const int before = backend.timers().size();
    auto *chip = itemsNamed(view.contentItem(), "timersChip").value(0);
    QVERIFY(chip && chip->isVisible());
    qInfo() << "chip:" << chip->property("text").toString() << "| history lines:" << lines();
    shot("chip");
    const QPoint at = chip->mapToScene(QPointF(chip->width() / 2, chip->height() / 2)).toPoint();
    QTest::mouseMove(&view, at);
    QTest::qWait(700);
    shot("tip");
    QTest::mouseMove(&view, QPoint(40, 400));

    // the due one fires (the server looks every 20 s): its line arrives live, the chip follows
    const int fired = lines().count("Timer fired");
    QTRY_VERIFY_WITH_TIMEOUT(lines().count("Timer fired") > fired, 240000);
    QTRY_VERIFY_WITH_TIMEOUT(backend.timers().size() == before - 1, 10000);
    qInfo() << "after the fire, chip:" << chip->property("text").toString();
    shot("fired");

    // the list, and a Cancel: the line arrives live, the chip follows
    QTest::mouseMove(&view, at);
    QTest::mouseClick(&view, Qt::LeftButton, {}, at);
    auto *list = view.rootObject()->findChild<QObject *>("timersList");
    QVERIFY(list);
    QTRY_VERIFY(list->property("visible").toBool());
    shot("list");
    const auto cancels = itemsNamed(view.contentItem(), "timerCancel");
    QVERIFY(!cancels.isEmpty());
    const QPoint c = cancels[0]->mapToScene(QPointF(cancels[0]->width() / 2, cancels[0]->height() / 2)).toPoint();
    QTest::mouseMove(&view, c);
    QTest::mouseClick(&view, Qt::LeftButton, {}, c);
    QTRY_VERIFY_WITH_TIMEOUT(lines().contains("You cancelled a timer"), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(backend.timers().size() == before - 2, 10000);
    qInfo() << "after the cancel, chip:" << chip->property("text").toString() << "| lines:" << lines();
    shot("cancelled");
    QTest::keyClick(&view, Qt::Key_Escape);
    QTRY_VERIFY(!list->property("visible").toBool());
    shot("transcript");
    QStringList own;
    for (const QString &w : warnings)
        if (w.contains("TimersChip") || w.contains("Chip.qml") || w.contains("ChatPane") || w.contains("MessageDelegate"))
            own << w;
    QVERIFY2(own.isEmpty(), qPrintable(own.join("\n")));
}

// The chat header's ••• menu and its two forms (the compact redesign): the menu holds the
// shared views, this chat's routes — project settings, the timers when their chip left the bar, Stop /
// Mark done / End while they apply — and where it runs (branch, machine), at every width.
// The bar itself: roomy (the timers chip in the bar) or tight (it leaves for •••, the
// contextual chips icon-only). The model is the composer's chip alone.
void SwitchboardTests::overflowMenuAndHeaderLevels() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    Backend &b = mw.backend;
    seedWindow(b, mw.pid);
    // a model with effort levels and a name long enough that the bar goes tight at 900, the
    // chat on it with a level of its own; a machine to run on; two open requests of the tree
    // (one in trouble); a plan (its ribbon above the composer)
    b.m_models = {QVariantMap{{"id", "pv/claude-opus-5-5"}, {"provider_id", "pv"}, {"name", "claude-opus-4-6-with-a-really-long-model-name"},
                              {"caps", QVariantMap{{"label", "Claude Opus 5.5"}, {"efforts", QVariantList{"low", "medium", "high"}}}}}};
    QVariantMap main = b.m_threads["main"].toMap();
    main.insert("model_id", "pv/claude-opus-5-5");
    main.insert("effort", "high");
    main.insert("machine_id", "m1");
    b.m_threads["main"] = main;
    b.m_machines = {QVariantMap{{"id", "m1"}, {"name", "box"}}};
    auto pr = [&](const char *thread, int number, const char *checks) {
        return QVariantMap{{"thread_id", thread}, {"repo", "portal"}, {"project_id", mw.pid}, {"kind", "pull_request"}, {"number", number},
                           {"url", QString("https://example.invalid/portal/pull/%1").arg(number)}, {"title", "T"}, {"branch", "sb/x"},
                           {"base", "main"}, {"state", "open"}, {"draft", false}, {"checks", checks}, {"conflict", false}, {"reviews", 0},
                           {"changes_requested", false}, {"created", 1}, {"updated", 1}};
    };
    b.m_pulls = {pr("main", 7, "failing"), pr("h1", 8, "passing")};
    b.m_artifacts = {QVariantMap{{"id", "ar1"}, {"title", "One"}, {"kind", "markdown"}, {"version", 1}, {"updated", 1}, {"thread_id", "main"}},
                     QVariantMap{{"id", "ar2"}, {"title", "Two"}, {"kind", "markdown"}, {"version", 1}, {"updated", 2}, {"thread_id", "main"}}};
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    mw.custom = [&b, now](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method != "GET")
            return false;
        if (r.path == "/threads/main/timers") {
            auto timer = [&](const char *id, const char *note, qint64 due, int every, int fires) {
                return QJsonObject{{"id", id}, {"project_id", b.m_projectId}, {"thread_id", "main"}, {"note", note}, {"due", due}, {"every_s", every},
                                   {"fires", fires}, {"max_fires", every > 0 ? 5 : 1}, {"expires", now + 86400000}, {"created", now}};
            };
            out = QJsonDocument(QJsonArray{timer("tm_1", "Check that the deploy finished", now + 600000, 0, 0),
                                           timer("tm_2", "Watch the logs", now + 3600000, 600, 1)}).toJson();
            return true;
        }
        if (r.path == "/machines") { // (the app reads the list from the server: keep the seeded one)
            out = R"([{"id":"m1","name":"box","state":"active"}])";
            return true;
        }
        if (r.path == "/threads/main" && r.method == "GET") {
            // (the chat's record with its plan: what the server answers when it opens)
            const QJsonDocument todos = QJsonDocument::fromJson(R"([{"content":"Reproduce it","status":"completed"},
                          {"content":"Fix the redirect and add a test for the retry path while the session store is rewritten","status":"in_progress"},
                          {"content":"Add a test","status":"pending"}])");
            out = QJsonDocument(QJsonObject{{"thread", QJsonValue::fromVariant(b.m_threads.value("main").toMap())},
                                            {"todos", todos.array()}}).toJson();
            return true;
        }
        return false;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    // seedWindow opened the main chat without the signal (its timers and plan unread): a real
    // switch away and back loads them, as opening the chat does
    b.selectThread("h1");
    b.selectThread("main");
    QTRY_VERIFY(!b.historyLoading());
    QTRY_COMPARE(b.timers().size(), 2);
    auto *pane = w->findChild<QQuickItem *>("chatPane");
    auto *ov = w->findChild<QQuickItem *>("chatOverflow");
    QVERIFY(pane && ov);
    const auto rows = [&](const char *n) { return itemsNamed(w->contentItem(), n); };
    auto row = [&](const char *n) { // (the QTest macros return from the lambda: it stays macro-free)
        const auto rs = rows(n);
        return rs.isEmpty() ? nullptr : rs.value(0);
    };
    auto shown = [&](const char *n) {
        QQuickItem *i = row(n);
        return i && i->isVisible();
    };
    auto clickRow = [&](QQuickItem *r) {
        const QPoint at = r->mapToScene(QPointF(r->width() / 2, r->height() / 2)).toPoint();
        QTest::mouseMove(w, at);
        QTest::mouseClick(w, Qt::LeftButton, {}, at);
    };
    auto openMenu = [&] { // clicks •••; the caller waits for the menu it finds itself
        QObject *menu = w->findChild<QObject *>("overflowMenu");
        const QPoint at = ov->mapToScene(QPointF(ov->width() / 2, ov->height() / 2)).toPoint();
        QTest::mouseMove(w, at);
        QTest::mouseClick(w, Qt::LeftButton, {}, at);
        return menu;
    };
    auto closePopup = [&](QObject *p) {
        QTest::keyClick(w, Qt::Key_Escape); // (the live run shows Esc closing it; offscreen the focus chain may not deliver the key)
        if (p->property("visible").toBool())
            QMetaObject::invokeMethod(p, "close");
        QTRY_VERIFY(!p->property("visible").toBool());
    };

    // ---- roomy (1440: the sidebar and the overview panel both drawn): the effort in the
    // chip, the timers chip in the bar ----
    w->resize(1440, 860);
    QTRY_COMPARE(w->width(), 1440);
    QTRY_COMPARE(w->contentItem()->width(), 1440.0); // (the content follows the window a frame later)
    QTRY_VERIFY(w->findChild<QQuickItem *>("overviewTabs")->property("withCounts").toBool()); // (room for the tabs' counts)
    QVERIFY(overviewTabsFit(w));
    QTRY_VERIFY(shown("modelEffortText"));
    QVERIFY(shown("timersChip"));
    {
        QObject *menu = openMenu();
        QVERIFY(menu);
        QTRY_VERIFY(menu->property("visible").toBool());
        // VIEWS: the shared views, with the tree's requests (two open, one in trouble)
        QVERIFY(shown("ovPulls"));
        QCOMPARE(row("ovPulls")->property("detail").toString(), QString("2"));
        QVERIFY(row("ovPulls")->property("trouble").toBool()); // (#7's checks fail: the dock's pill says so too)
        QCOMPARE(row("ovPulls")->property("troubleTint").value<QColor>(), w->findChild<QObject *>("chatDock")->property("pullTroubleTint").value<QColor>()); // (the pill's own)
        QVERIFY(shown("ovArtifacts"));
        QVERIFY(shown("ovMemory"));
        QVERIFY(shown("ovSkills"));
        QVERIFY(shown("ovTools")); // (no servers seeded: no count)
        QCOMPARE(row("ovTools")->property("detail").toString(), QString());
        // THIS CHAT: the routes; the timers are in the bar, so no row for them; nothing applies now
        QVERIFY(!row("ovModel")); // (the model: the composer's chip and Ctrl+P only)
        QVERIFY(shown("ovProject"));
        QVERIFY(!shown("ovTimers"));
        QVERIFY(!shown("ovStop"));
        QVERIFY(!shown("ovMarkDone"));
        QVERIFY(!shown("ovEnd"));
        // WHERE IT RUNS: the machine and the branch, at every width
        QVERIFY(shown("ovMachine"));
        QCOMPARE(row("ovMachine")->property("label").toString(), QString("on box"));
        QVERIFY(shown("ovBranch"));
        QCOMPARE(row("ovBranch")->property("label").toString(), QString("plans and delegates · base sb/main"));
        // the groups are labelled
        bool views = false, chat = false, runs = false;
        std::function<void(const QQuickItem *)> walk = [&](const QQuickItem *item) {
            const QString text = item->property("text").toString();
            views |= text == "Views";
            chat |= text == "This chat";
            runs |= text == "Where it runs";
            for (const QQuickItem *c : item->childItems())
                walk(c);
        };
        walk(w->contentItem());
        QVERIFY2(views && chat && runs, "the ••• menu's groups aren't labelled");
        mw.shot(w, "header-1440-menu");
        closePopup(menu);
    }
    // the rows do what the dock's pills and the bar's buttons did
    {
        QObject *menu = openMenu();
        QTRY_VERIFY(menu->property("visible").toBool());
        clickRow(row("ovPulls"));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(w->findChild<QObject *>("pullsDialog")->property("visible").toBool()); // (the tree's requests, large)
        closePopup(w->findChild<QObject *>("pullsDialog"));
    }
    {
        QObject *menu = openMenu();
        QTRY_VERIFY(menu->property("visible").toBool());
        closePopup(menu);
        clickRow(row("modelChip")); // (the composer's chip: the model, and its effort)
        QTRY_VERIFY(w->findChild<QObject *>("picker")->property("opened").toBool());
        closePopup(w->findChild<QObject *>("picker"));
    }
    {
        QObject *menu = openMenu();
        QTRY_VERIFY(menu->property("visible").toBool());
        clickRow(row("ovProject"));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QTRY_VERIFY(w->findChild<QObject *>("projectDlg")->property("visible").toBool());
        closePopup(w->findChild<QObject *>("projectDlg"));
    }

    // ---- 900, the window's minimum: with the model in the composer, the bar keeps its roomy form ----
    w->resize(900, 860);
    QTRY_COMPARE(w->width(), 900);
    QTRY_COMPARE(w->contentItem()->width(), 900.0); // (the content follows the window a frame later)
    QTRY_VERIFY(overviewTabsFit(w)); // (the counts give way)
    mw.shot(w, "overview-tabs-900");
    QTRY_COMPARE(columnOf(w), 636.0); // (the panel's yield has settled)
    QTRY_VERIFY(shown("timersChip"));
    QCOMPARE(w->findChild<QObject *>("chatHeader")->property("level").toInt(), 0);
    // ---- tight (a narrower chat): the timers chip leaves for ••• ----
    w->setMinimumWidth(600);
    w->resize(700, 860);
    QTRY_COMPARE(w->width(), 700);
    QTRY_COMPARE(w->contentItem()->width(), 700.0); // (the content follows the window a frame later)
    QTRY_COMPARE(pane->width(), 436.0);
    QVERIFY(shown("modelEffortText")); // (the composer's chip keeps it at every width)
    QTRY_VERIFY(!shown("timersChip"));
    // the essentials stay reachable: settings and ••• inside the pane, nothing clipped
    auto *gear = w->findChild<QQuickItem *>("chatProjectSettings");
    QVERIFY(gear->isVisible());
    QTRY_VERIFY(gear->mapRectToItem(pane, QRectF(0, 0, gear->width(), gear->height())).right() <= pane->width());
    QTRY_VERIFY(ov->mapRectToItem(pane, QRectF(0, 0, ov->width(), ov->height())).right() <= pane->width()); // (settle after the resize)
    // the header's views stay as icons with counts; the shared ones are in the menu
    QTRY_VERIFY(shown("dockPulls"));
    QVERIFY(shown("dockArtifacts"));
    QVERIFY(!shown("dockMemory"));
    QVERIFY(!shown("dockSkills"));
    QVERIFY(!w->findChild<QQuickItem *>("connectedToolsChip")->isVisible());
    mw.shot(w, "header-700");
    {
        QObject *menu = openMenu();
        QVERIFY(menu);
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(shown("ovTimers")); // (their chip left the bar: the row is their home)
        QCOMPARE(row("ovTimers")->property("detail").toString(), QString("2"));
        // the coordinator's Stop stops it with its agents (backend.stop(true)), as the bar's button
        QCOMPARE(row("ovStop")->property("label").toString(), QString("Stop chat and its agents"));
        mw.shot(w, "header-700-menu");
        closePopup(menu);
        menu = openMenu();
        QTRY_VERIFY(menu->property("visible").toBool());
        clickRow(row("ovTimers"));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QObject *list = nullptr; // (the chip's list and the menu's share the name: the open one)
        for (int i = 0; i < 50 && !list; ++i) {
            for (QObject *l : w->findChildren<QObject *>("timersList"))
                if (l->property("visible").toBool()) {
                    list = l;
                    break;
                }
            if (!list)
                QTest::qWait(100);
        }
        QVERIFY2(list, "the ••• Timers row opens no list");
        closePopup(list);
    }
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The ••• menu's rows do what they name, for the chat that's open: the views reach the
// pane's inspect (Connected tools: the project's network settings); Stop stops a chat with
// its agents and an agent alone, as the bar's button; Mark done and
// End reach the server. WHERE IT RUNS names an agent's own branch, and why it started on its
// machine only when the server chose the place. The keyboard: Down and Up move over the
// rows that do something (one lit at a time), Enter runs one, Esc closes. A screen reader
// hears the composer's model chip as a button with the model and the effort in effect.
void SwitchboardTests::overflowMenuRowsAndKeys() {
    MockGitHost host;
    host.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.path == "/machines")
            out = R"([{"id":"m1","name":"box","state":"active"},{"id":"m2","name":"spare","state":"active"}])";
        else
            out = r.path.endsWith("/events") || r.path.endsWith("/todos") || r.path.endsWith("/timers") ? "[]" : "{}";
        return true;
    };
    AppHarness h(host.url(), "dark", 1100, 760);
    stubMentionModels(h.backend);
    h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Demo"}}};
    h.backend.m_project = {{"id", "p"}, {"name", "Demo"}};
    h.backend.m_projectId = "p";
    h.backend.m_machines = {QVariantMap{{"id", "m1"}, {"name", "box"}}, QVariantMap{{"id", "m2"}, {"name", "spare"}}};
    // a plain chat at work; its agent on its own branch, placed on box by the server (with a
    // warning); a consult agent the agent asked
    h.backend.m_threads.insert("tp", QVariantMap{{"id", "tp"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "running"}, {"title", "Plain chat"},
                                                 {"model_id", "pv_w/claude-opus-5-5"}, {"effort", "high"}});
    QVariantMap agent{{"id", "ta"}, {"project_id", "p"}, {"parent_id", "tp"}, {"kind", "sub"}, {"role", "dev"}, {"status", "running"}, {"title", "Login fix"},
                      {"branch", "sb/fix-login"}, {"machine_id", "m1"}, {"model_id", "pv_w/claude-haiku-5"},
                      {"placement", QVariantMap{{"machine", "m1"}, {"reason", "the most free memory"}, {"warning", "box is low on disk"}}}};
    h.backend.m_threads.insert("ta", agent);
    h.backend.m_threads.insert("tc", QVariantMap{{"id", "tc"}, {"project_id", "p"}, {"parent_id", "ta"}, {"kind", "sub"}, {"role", "consult"}, {"consult", "working"},
                                                 {"status", "running"}, {"title", "Second opinion"}, {"model_id", "pv_w/claude-opus-5-5"}});
    QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
    QObject *pane = h.find("pane");
    QVERIFY(pane);
    QSignalSpy inspected(pane, SIGNAL(inspect(QString)));
    QSignalSpy settings(&h.backend, &Backend::projectSettingsRequested);
    auto row = [&](const char *n) { // (macro-free: the QTest macros return from the lambda)
        const auto rs = itemsNamed(h.view.contentItem(), n);
        return rs.isEmpty() ? nullptr : rs.value(0);
    };
    auto shown = [&](const char *n) {
        QQuickItem *i = row(n);
        return i && i->isVisible();
    };
    auto text = [&](const char *n, const char *property) {
        QQuickItem *i = row(n);
        return i ? i->property(property).toString() : QString("(no %1)").arg(n);
    };
    auto posted = [&](const QString &path, const QString &query) {
        return std::any_of(host.log.begin(), host.log.end(), [&](const MockGitHost::Req &r) { return r.method == "POST" && r.path == path && r.query == query; });
    };
    QQuickItem *ov = nullptr;
    QObject *menu = nullptr;
    auto openMenu = [&] { // clicks •••; the caller waits for the menu
        ov = itemsNamed(h.view.contentItem(), "chatOverflow").value(0);
        if (ov)
            h.click(ov);
        menu = h.find("overflowMenu");
    };

    // ---- a plain chat at work ----
    h.backend.selectThread("tp");
    QTRY_VERIFY(!h.backend.historyLoading());
    { // the model chip: a button, named with the model and the effort (the bar may hide the effort)
        QQuickItem *chip = h.showing("modelChip");
        QVERIFY(chip);
        QAccessibleInterface *a = QAccessible::queryAccessibleInterface(chip);
        QVERIFY(a);
        QCOMPARE(a->role(), QAccessible::Button);
        QCOMPARE(a->text(QAccessible::Name), QString("Model: Opus 5.5 · Work, reasoning effort: High"));
    }
    openMenu();
    QVERIFY(ov && menu);
    QTRY_VERIFY(menu->property("visible").toBool());
    QVERIFY(shown("ovStop"));
    QCOMPARE(text("ovStop", "label"), QString("Stop chat and its agents"));
    QVERIFY(!row("ovModel")); // (the model: the composer's chip)
    QVERIFY(!shown("ovMarkDone"));
    QVERIFY(!shown("ovEnd"));
    QVERIFY(!shown("ovBranch")); // (no branch, not the coordinator)
    QVERIFY(!shown("ovMachine")); // (on the server, no choice made)
    h.click(row("ovStop"));
    QTRY_VERIFY(posted("/threads/tp/stop", "tree=1"));
    QTRY_VERIFY(!menu->property("visible").toBool());

    // the views: each row reaches the pane's inspect; Connected tools the project's network settings
    const std::pair<const char *, const char *> views[] = {{"ovArtifacts", "artifacts"}, {"ovMemory", "memory"}, {"ovSkills", "skills"}};
    for (const auto &[name, tab] : views) {
        openMenu();
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY2(shown(name), name);
        const int before = inspected.size();
        h.click(row(name));
        QTRY_COMPARE(inspected.size(), before + 1);
        QCOMPARE(inspected.last().value(0).toString(), QString(tab));
        QTRY_VERIFY(!menu->property("visible").toBool());
    }
    openMenu();
    QTRY_VERIFY(menu->property("visible").toBool());
    h.click(row("ovTools"));
    QTRY_COMPARE(settings.size(), 1);
    QCOMPARE(settings.last().value(0).toString(), QString("p"));
    QCOMPARE(settings.last().value(1).toString(), QString("network"));
    QTRY_VERIFY(!menu->property("visible").toBool());

    // the keyboard: nothing lit at first; Down lights the first row, Down the next, Up back;
    // Enter runs the lit one; Esc closes
    openMenu();
    QTRY_VERIFY(menu->property("visible").toBool());
    QVERIFY(row("ovPulls") && row("ovArtifacts"));
    QVERIFY(!row("ovPulls")->property("current").toBool());
    h.key(Qt::Key_Down);
    QTRY_VERIFY(row("ovPulls")->property("current").toBool());
    h.key(Qt::Key_Down);
    QTRY_VERIFY(row("ovArtifacts")->property("current").toBool());
    QVERIFY(!row("ovPulls")->property("current").toBool()); // (one row lit)
    h.key(Qt::Key_Up);
    QTRY_VERIFY(row("ovPulls")->property("current").toBool());
    {
        const int before = inspected.size();
        h.key(Qt::Key_Return);
        QTRY_COMPARE(inspected.size(), before + 1);
        QCOMPARE(inspected.last().value(0).toString(), QString("pulls"));
        QTRY_VERIFY(!menu->property("visible").toBool());
    }
    openMenu();
    QTRY_VERIFY(menu->property("visible").toBool());
    QVERIFY(!row("ovPulls")->property("current").toBool()); // (opened afresh: nothing lit)
    h.key(Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("visible").toBool());

    // ---- its agent at work: Stop stops it alone; its own branch; why it started on box ----
    h.backend.selectThread("ta");
    QTRY_VERIFY(!h.backend.historyLoading());
    openMenu();
    QTRY_VERIFY(menu->property("visible").toBool());
    QVERIFY(shown("ovStop"));
    QCOMPARE(text("ovStop", "label"), QString("Stop"));
    QVERIFY(!shown("ovProject"));
    QVERIFY(!shown("ovMarkDone")); // (working)
    QVERIFY(shown("ovBranch"));
    QCOMPARE(text("ovBranch", "label"), QString("sb/fix-login")); // (the branch itself, not "base …")
    QVERIFY(row("ovBranch")->property("mono").toBool());
    QVERIFY(shown("ovMachine"));
    QCOMPARE(text("ovMachine", "label"), QString("on box"));
    QVERIFY(row("ovMachine")->property("trouble").toBool()); // (the warning)
    QCOMPARE(text("ovMachine", "tip"), QString("box is low on disk"));
    h.click(row("ovStop"));
    QTRY_VERIFY(posted("/threads/ta/stop", ""));
    QTRY_VERIFY(!menu->property("visible").toBool());

    // stopped: Mark done, with what it does in its tip
    agent.insert("status", "idle");
    h.backend.m_threads.insert("ta", agent);
    emit h.backend.threadChanged();
    openMenu();
    QTRY_VERIFY(menu->property("visible").toBool());
    QTRY_VERIFY(shown("ovMarkDone"));
    QVERIFY(!shown("ovStop"));
    QVERIFY2(text("ovMarkDone", "tip").startsWith("Frees its container"), qPrintable(text("ovMarkDone", "tip")));
    h.click(row("ovMarkDone"));
    QTRY_VERIFY(posted("/threads/ta/done", ""));
    QTRY_VERIFY(!menu->property("visible").toBool());

    // placed without the server choosing (no placement): the machine, and no "Started here"
    agent.remove("placement");
    h.backend.m_threads.insert("ta", agent);
    emit h.backend.threadChanged();
    openMenu();
    QTRY_VERIFY(menu->property("visible").toBool());
    QVERIFY(shown("ovMachine"));
    QCOMPARE(text("ovMachine", "label"), QString("on box"));
    QTRY_COMPARE(text("ovMachine", "tip"), QString());
    QVERIFY(!row("ovMachine")->property("trouble").toBool());
    h.key(Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("visible").toBool());

    // ---- a consult agent at work: End reaches the server; no model row (it keeps its model) ----
    h.backend.selectThread("tc");
    QTRY_VERIFY(!h.backend.historyLoading());
    openMenu();
    QTRY_VERIFY(menu->property("visible").toBool());
    QVERIFY(shown("ovEnd"));
    QVERIFY(!shown("ovModel"));
    QCOMPARE(text("ovStop", "label"), QString("Stop"));
    h.click(row("ovEnd"));
    QTRY_VERIFY(posted("/threads/tc/end-consult", ""));
    QTRY_VERIFY(!menu->property("visible").toBool());
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// The header's form (roomy or tight) is chosen with the status pill at its narrowest word and
// the speed readout at three figures, never with what they say now: just inside the roomy
// form, the state changing (Idle, Stopped, Error, Done) and the speed changing leave the form
// as it is; just outside it, it stays tight.
void SwitchboardTests::headerFormHoldsAsTheStatusChanges() {
    MockGitHost host;
    host.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) {
        out = r.path.endsWith("/events") || r.path.endsWith("/todos") || r.path.endsWith("/timers") ? "[]" : "{}";
        return true;
    };
    AppHarness h(host.url(), "dark", 1100, 760);
    stubMentionModels(h.backend);
    h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Demo"}}};
    h.backend.m_project = {{"id", "p"}, {"name", "Demo"}};
    h.backend.m_projectId = "p";
    QVariantMap chat{{"id", "tp"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"title", "Plain chat"},
                     {"model_id", "pv_w/claude-opus-5-5"}, {"effort", "high"}};
    h.backend.m_threads.insert("tp", chat);
    QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
    h.backend.selectThread("tp");
    QTRY_VERIFY(!h.backend.historyLoading());
    auto stats = [&](double tps) {
        h.backend.m_stats = QVariantMap{{"context", 12000}, {"limit", 200000}, {"known", true}, {"tps", tps}};
        emit h.backend.statsChanged();
    };
    auto status = [&](const char *s) {
        chat.insert("status", s);
        h.backend.m_threads.insert("tp", chat);
        emit h.backend.threadChanged();
    };
    auto *header = qobject_cast<QQuickItem *>(h.find("chatHeader"));
    auto *speed = qobject_cast<QQuickItem *>(h.find("chatSpeed"));
    QVERIFY(header && speed);
    QVERIFY(!speed->isVisible());
    chat.insert("created", 1.0);
    status("idle");
    QTRY_VERIFY(speed->isVisible()); // (any chat's, with or without figures)
    const double without = header->property("levelRoom").toDouble();
    stats(5);
    QCOMPARE(header->property("levelRoom").toDouble(), without); // (nor do they change the form)
    QTRY_VERIFY(speed->isVisible());
    QTRY_COMPARE(header->property("level").toInt(), 0);
    // a width a few pixels inside the roomy form (the measure grows with the width, pixel for pixel)
    const double room = header->property("levelRoom").toDouble();
    QVERIFY2(room > 60, qPrintable(QString::number(room)));
    const int width = 1100 - int(room - 48) + 4;
    h.view.resize(width, 760);
    QTRY_COMPARE(int(header->width()), width);
    const double at = header->property("levelRoom").toDouble();
    QVERIFY2(at >= 48 && at < 60, qPrintable(QString::number(at)));
    QCOMPARE(header->property("level").toInt(), 0);
    auto holds = [&](const QString &what) {
        QTest::qWait(30);
        const double now = header->property("levelRoom").toDouble();
        return qAbs(now - at) < 0.01 && header->property("level").toInt() == 0 ? QString() : QString("%1: measure %2 (was %3), form %4").arg(what).arg(now).arg(at).arg(header->property("level").toInt());
    };
    for (const char *s : {"stopped", "error", "done", "idle"}) {
        status(s);
        const QString why = holds(QString("status %1").arg(s));
        QVERIFY2(why.isEmpty(), qPrintable(why));
    }
    for (double tps : {512.0, 9.0, 0.0, 120.0}) {
        stats(tps);
        const QString why = holds(QString("%1 tok/s").arg(tps));
        QVERIFY2(why.isEmpty(), qPrintable(why));
    }
    // a few pixels outside it: tight, whatever they say
    h.view.resize(width - 10, 760);
    QTRY_COMPARE(header->property("level").toInt(), 1);
    status("stopped");
    stats(5);
    QTest::qWait(30);
    QCOMPARE(header->property("level").toInt(), 1);
    // no room for the readout: its figures are in the menu
    QObject *menu = h.find("chatOverflow");
    QTRY_VERIFY(!speed->isVisible());
    QTRY_COMPARE(menu->property("contextUse").toString(), QString("12k / 200k  ·  5 tok/s"));
    h.view.resize(1100, 760);
    QTRY_VERIFY(speed->isVisible());
    QCOMPARE(menu->property("contextUse").toString(), QString());
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// The dock in the header's row: the chat's work as icons with counts at every width (the
// request's number and its trouble glyph kept); the shared views live in the ••• menu.
void SwitchboardTests::chatDockIconsInTheHeader() {
    QmlHarness h(1000, 80);
    stubPulls(h.backend);
    h.backend.m_threadId = "th_a";
    h.backend.m_artifactsTotal = 3;
    h.backend.m_artifacts = {QVariantMap{{"id", "ar1"}, {"title", "One"}, {"kind", "markdown"}, {"version", 1}, {"updated", 1}},
                             QVariantMap{{"id", "ar2"}, {"title", "Two"}, {"kind", "markdown"}, {"version", 1}, {"updated", 2}},
                             QVariantMap{{"id", "ar3"}, {"title", "Three"}, {"kind", "plan"}, {"version", 2}, {"updated", 3}}};
    QVERIFY(h.load("import QtQuick\nRectangle { color: Ui.bg\n ChatDock { objectName: \"dock\" } }"));
    auto *dock = qobject_cast<QQuickItem *>(h.find("dock"));
    QVERIFY(dock);
    auto chip = [&](const char *n) {
        const auto cs = itemsNamed(dock, n);
        return cs.isEmpty() ? nullptr : cs.value(0);
    };
    QVERIFY(dock->property("bare").toBool());
    for (const char *n : {"dockMemory", "dockSkills"})
        QVERIFY2(!chip(n), n);
    QTRY_VERIFY(chip("dockPulls") && chip("dockPulls")->isVisible());
    QVERIFY(!chip("dockChanges"));
    QVERIFY(chip("dockPulls")->isVisible() && chip("dockArtifacts")->isVisible());
    const QStringList parts = dockParts(chip("dockPulls"));
    QVERIFY2(parts.contains("#42"), qPrintable(parts.join(" ")));
    QVERIFY2(!dockParts(chip("dockArtifacts")).contains("Artifacts"), "words stay in the tooltip");
    QVERIFY(dock->implicitWidth() < 260); // (compact: it shares the title's row)
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}
