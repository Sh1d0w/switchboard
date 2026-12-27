#include "switchboard_tests.h"

// ---- chat resources (switchboard-core: docs/site/reference/client-contract.md, "Chat resources") ----

// The store: GET /resources once a machine shows a capability (never before: an older server
// has none and shows nothing of this); the events replace and drop by id; a GET asked before an
// event doesn't undo it; the chats' summaries are their thread events' (never patched here); a start
// seen preparing keeps its clock to the run, and when it ran.
void SwitchboardTests::resourcesStoreFollowsTheEvents() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QJsonArray machines{QJsonObject{{"id", "m1"}, {"name", "gmktec"}}};
    QJsonArray listed{resource("th", "running", now)};
    MockGitHost host;
    host.getDelayMs = 0;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/machines") { out = QJsonDocument(machines).toJson(); return true; }
        if (r.method == "GET" && r.path == "/resources") { out = QJsonDocument(QJsonObject{{"resources", listed}, {"shared", QJsonArray{}}}).toJson(); return true; }
        return false;
    };
    Backend b(host.url());
    b.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Fix checkout"}, {"status", "idle"}});
    b.loadMachines();
    QTRY_COMPARE(b.machines().size(), 1);
    QTest::qWait(100);
    QVERIFY(!b.resourcesSupported());
    QCOMPARE(host.count("GET", "/resources"), 0); // (an older server: not asked)

    machines = {QJsonObject{{"id", "m1"}, {"name", "gmktec"}, {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}}}}}}};
    b.loadMachines();
    QTRY_VERIFY(b.resourcesSupported());
    QTRY_COMPARE(b.resources().size(), 1);
    QCOMPARE(host.count("GET", "/resources"), 1);
    QCOMPARE(b.chatResources("th", false).size(), 1);
    QCOMPARE(b.projectResources("pj").size(), 1);
    QCOMPARE(b.machineResources("m1").size(), 1);
    QVERIFY(b.machineResources("m2").isEmpty());

    // an event replaces it; the chat's summary is the server's, on its thread event
    b.handleEvent(resourceEv(resource("th", "stopped", now)));
    QCOMPARE(b.chatResources("th", false).value(0).toMap().value("state").toString(), QString("stopped"));
    b.handleEvent(resourceEv(resource("th", "preparing", now)));
    QVERIFY(!b.m_threads.value("th").toMap().contains("resources")); // (not patched here)
    b.handleEvent(threadEv(b.m_threads.value("th").toMap(), sum1("preparing")));
    QCOMPARE(b.m_threads.value("th").toMap().value("resources").toList(), sum1("preparing"));
    QCOMPARE(b.m_threads.value("th").toMap().value("title").toString(), QString("Fix checkout"));
    const double since = b.resourcePreparingSince("th/docker");
    QVERIFY(since > 0);
    QCOMPARE(b.resourceReadyAt("th/docker"), 0.0);
    // its start: the clock goes on; it runs: when it did is kept a moment for the card
    b.handleEvent(resourceEv(firstUse("th", "starting", now)));
    QCOMPARE(b.resourcePreparingSince("th/docker"), since);
    b.handleEvent(resourceEv(firstUse("th", "running", now)));
    QCOMPARE(b.resourcePreparingSince("th/docker"), since);
    QVERIFY(b.resourceReadyAt("th/docker") > 0);
    b.handleEvent(resourceEv(resource("th", "stopping", now)));
    QCOMPARE(b.resourcePreparingSince("th/docker"), 0.0);
    QCOMPARE(b.resourceReadyAt("th/docker"), 0.0);
    // a summary that went: the thread event without it
    b.handleEvent(threadEv(b.m_threads.value("th").toMap(), {}));
    QVERIFY(!b.m_threads.value("th").toMap().contains("resources"));

    // a GET asked before an event: the event's word stays
    const int asked = b.resourceSeq();
    b.handleEvent(resourceEv(resource("th", "running", now)));
    b.mergeResources({resource("th", "stopped", now).toVariantMap()}, {}, "project", "pj", asked);
    QCOMPARE(b.chatResources("th", false).value(0).toMap().value("state").toString(), QString("running"));
    // one asked after it: its word, and what it doesn't list in its scope goes
    b.mergeResources({}, {}, "project", "other", b.resourceSeq()); // (another project's list: nothing of this one goes)
    QCOMPARE(b.resources().size(), 1);
    b.mergeResources({}, {}, "project", "pj", b.resourceSeq());
    QVERIFY(b.resources().isEmpty());
    // two GETs answering out of order: the one asked later keeps its word, what it set and what it dropped
    {
        const int first = b.resourceSeq(), second = b.resourceSeq();
        b.mergeResources({resource("th", "stopped", now).toVariantMap()}, {}, "machine", "m1", second);
        b.mergeResources({resource("th", "running", now).toVariantMap()}, {}, "project", "pj", first);
        QCOMPARE(b.chatResources("th", false).value(0).toMap().value("state").toString(), QString("stopped"));
        const QVariantMap img{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m1"}, {"state", "ready"}};
        QVariantMap old = img;
        old["state"] = "preparing";
        const int third = b.resourceSeq(), fourth = b.resourceSeq();
        b.mergeResources({}, {img}, "machine", "m1", fourth);
        b.mergeResources({resource("th", "running", now).toVariantMap()}, {old}, "project", "pj", third);
        QVERIFY(b.resources().isEmpty());
        QCOMPARE(b.resourceShared().value(0).toMap().value("state").toString(), QString("ready"));
        // (also when the later one said what the store already had)
        const int fifth = b.resourceSeq(), sixth = b.resourceSeq();
        b.mergeResources({}, {img}, "machine", "m1", sixth);
        b.mergeResources({}, {old}, "project", "pj", fifth);
        QCOMPARE(b.resourceShared().value(0).toMap().value("state").toString(), QString("ready"));
        b.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m1"}, {"state", "removed"}}}});
        QVERIFY(b.resourceShared().isEmpty());
    }

    // gone: dropped; shared items by id, removed ones dropped
    b.handleEvent(resourceEv(resource("th", "running", now)));
    QCOMPARE(b.resources().size(), 1);
    b.handleEvent({{"type", "resource_gone"}, {"thread_id", "th"}, {"payload", QVariantMap{{"id", "th/docker"}, {"kind", "docker"}, {"thread_id", "th"}, {"machine_id", "m1"}}}});
    QVERIFY(b.resources().isEmpty());
    b.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m1"}, {"state", "ready"}, {"disk", 429496729}}}});
    QCOMPARE(b.resourceShared().size(), 1);
    // (the server's item ids are a machine's own: another machine's VM image is another item)
    b.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m2"}, {"state", "preparing"}}}});
    QCOMPARE(b.resourceShared().size(), 2);
    b.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m2"}, {"state", "removed"}}}});
    QCOMPARE(b.resourceShared().size(), 1);
    b.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m1"}, {"state", "removed"}}}});
    QVERIFY(b.resourceShared().isEmpty());
    // the server's clock: the last event's
    QVERIFY(qAbs(b.resourceOffset()) < 5000);
    // the resource events never reach the transcript's model
    QCOMPARE(b.m_chat.rowCount(), 0);

    // the stream came back: the events are ephemeral, so everything is read again
    QVERIFY(b.resources().isEmpty());
    listed = {resource("th", "stopped", now)};
    b.resync();
    QTRY_COMPARE(host.count("GET", "/resources"), 2);
    QTRY_COMPARE(b.resources().size(), 1);
}

// The header's Resources chip: shown while one gets ready, starts, runs, stops or failed (only
// stopped ones: none); its kind and word, turning and accent while getting ready, yellow with
// the alert when one failed; icons alone at the tight form; a tip naming what runs. A click
// opens the list: each row's lines, Stop asking once more ("Stop? Its containers stop") and
// stopping; Free disk once stopped. The coordinator's counts its tree and groups by agent.
// A chat's Docker getting ready the first time on its machine: the card in the start card's
// place, once it has taken a while (at once for a download), with the server's steps and each
// finished one's time, through the start; a moment once it runs, every time shown, then gone.
// A later start (its `start` step alone) shows none. Agents' cards show the kinds their
// chats' summaries (thread events) run.
void SwitchboardTests::resourcesFirstUseCardAndKinds() {
    QmlHarness h(820, 560);
    h.backend.m_machines = {QVariantMap{{"id", "m1"}, {"name", "gmktec"}, {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}}}}};
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Fix checkout flow"}, {"status", "running"}});
    h.backend.m_threadId = "th";
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport Switchboard\nRectangle { width: 820; height: 560; color: Ui.bg;"
                    " Column { y: 20; width: parent.width; spacing: 16;"
                    "  ResourceCard { width: parent.width; threadId: \"th\"; after: 400; animated: false }"
                    "  ResourceKinds { objectName: \"kinds\"; x: 40; summary: (backend.threads, backend.threadRow(\"th\").resources) || [] } } }"),
             qPrintable(h.warnings.join("\n")));
    auto *card = qobject_cast<QQuickItem *>(h.find("resourceCard"));
    auto *kinds = qobject_cast<QQuickItem *>(h.find("kinds"));
    QVERIFY(card && kinds);
    QVERIFY(!card->property("shown").toBool());
    QVERIFY(!kinds->isVisible());
    auto lines = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(h.view.contentItem(), name))
            if (t->isVisible())
                out << t->property("text").toString();
        return out;
    };
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QVariantMap chat = h.backend.m_threads.value("th").toMap();
    h.backend.handleEvent(resourceEv(resource("th", "preparing", now)));
    h.backend.handleEvent(threadEv(chat, sum1("preparing")));
    QVERIFY(!card->property("shown").toBool()); // (a quick preparation never shows it)
    QTRY_VERIFY(kinds->isVisible());           // (the chat's summary, from its thread event)
    QTRY_VERIFY_WITH_TIMEOUT(card->property("shown").toBool(), 3000);
    QCOMPARE(lines("resourceCardTitle"), QStringList{"Getting Docker ready on gmktec"});
    QCOMPARE(lines("resourceCardStep"), (QStringList{"VM image", "Starting Docker"}));
    QCOMPARE(lines("resourceCardText"), QStringList{"Building the VM image on gmktec"});
    QTRY_VERIFY(card->height() > 100);
    h.shot("resources-first-use-card");

    // starting: the image is done with its time, the start is the step now
    h.backend.handleEvent(resourceEv(firstUse("th", "starting", now)));
    QTRY_COMPARE(card->property("current").toString(), QString("start"));
    QVERIFY(card->property("shown").toBool());
    QCOMPARE(lines("resourceCardStep"), (QStringList{"VM image", "Starting Docker"}));
    QCOMPARE(lines("resourceCardTime").value(0), QString("2:14"));
    QCOMPARE(lines("resourceCardText"), QStringList{"Starting the VM on gmktec"});

    // running: every step's time and the whole start's, a moment; then it goes, and the agent's
    // card shows Docker
    card->setProperty("linger", 1500);
    h.backend.handleEvent(resourceEv(firstUse("th", "running", now)));
    h.backend.handleEvent(threadEv(chat, sum1("running")));
    QTRY_COMPARE(lines("resourceCardTitle"), QStringList{"Docker ready on gmktec"});
    QCOMPARE(lines("resourceCardTime"), (QStringList{"2:14", "0:08"}));
    QCOMPARE(qobject_cast<QQuickItem *>(h.find("resourceCardClock"))->property("text").toString(), QString("2:22"));
    QVERIFY(lines("resourceCardText").isEmpty());
    h.shot("resources-first-use-ready");
    QTRY_VERIFY_WITH_TIMEOUT(!card->property("shown").toBool(), 4000);
    QCOMPARE(kinds->property("ks").toStringList(), QStringList{"docker"});
    QCOMPARE(kinds->property("tip").toString().isEmpty(), false);

    // a start on a prepared machine (its steps: the start alone) shows no card
    h.backend.handleEvent({{"type", "resource_gone"}, {"thread_id", "th"}, {"payload", QVariantMap{{"id", "th/docker"}, {"thread_id", "th"}}}});
    h.backend.handleEvent(threadEv(chat, {}));
    QTRY_VERIFY(!kinds->isVisible());
    h.backend.handleEvent(resourceEv(resource("th", "starting", now)));
    QTest::qWait(600);
    QVERIFY(!card->property("shown").toBool());

    // a download shows at once
    h.backend.handleEvent({{"type", "resource_gone"}, {"thread_id", "th"}, {"payload", QVariantMap{{"id", "th/docker"}, {"thread_id", "th"}}}});
    QJsonObject dl = resource("th", "preparing", now);
    dl["progress"] = QJsonObject{{"step", "image"}, {"text", "Downloading the VM image"}, {"done", 104857600.0}, {"total", 419430400.0}, {"unit", "bytes"},
                                 {"steps", QJsonArray{"image", "start"}}, {"took", QJsonObject{}}};
    h.backend.handleEvent(resourceEv(dl));
    QTRY_VERIFY(card->property("shown").toBool());
}

// Project settings → Docker & devices: the switch (PATCH docker), each machine's readiness
// with Prepare now and a machine that can't run it (its fix and Check again), what runs and
// is kept with the totals and Stop all.
void SwitchboardTests::resourcesProjectSection() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QJsonArray rows{resource("th", "running", now), resource("t2", "stopped", now)};
    QJsonArray machines{QJsonObject{{"machine_id", "m1"}, {"machine", "gmktec"}, {"online", true}, {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}}}}},
                                    {"prepared", QJsonObject{{"docker", "missing"}}}},
                        QJsonObject{{"machine_id", "m2"}, {"machine", "pi"}, {"online", true},
                                    {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "none"}, {"reason", "qemu isn't installed"}, {"fix", "packages"},
                                                                                   {"docs", "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/docker-for-agents.md#machines-that-cant-run-it"}, {"command", "sudo /usr/local/bin/swbctl machine setup --kvm --user sb-chat"}}}}},
                                    {"prepared", QJsonObject{}}}};
    QJsonObject patched;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/projects/pj/resources") {
            out = QJsonDocument(QJsonObject{{"resources", rows}, {"shared", QJsonArray{}}, {"machines", machines}}).toJson();
            return true;
        }
        if (r.method == "PATCH" && r.path == "/projects/pj") { patched = r.body; out = "{}"; return true; }
        if (r.method == "POST" && r.path == "/projects/pj/resources/docker/prepare") { out = R"({"machines":["m1"]})"; return true; }
        if (r.method == "POST") { out = R"({"ok":true})"; return true; }
        return false;
    };
    QmlHarness h(860, 900, host.url());
    h.backend.m_machines = {QVariantMap{{"id", "m1"}, {"name", "gmktec"}, {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}}}}};
    h.backend.m_project = {{"id", "pj"}, {"name", "Portal"}, {"docker", "on"}, {"docker_default", true}};
    h.backend.m_projectId = "pj";
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Fix checkout flow"}, {"status", "running"}});
    h.backend.m_threads.insert("t2", QVariantMap{{"id", "t2"}, {"project_id", "pj"}, {"title", "Migrate CI"}, {"status", "idle"}});
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nimport Switchboard\nRectangle { width: 860; height: 900; color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                    " ProjectResources { x: 32; y: 14; width: parent.width - 64; active: true } }"),
             qPrintable(h.warnings.join("\n")));
    auto lines = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(h.view.contentItem(), name))
            if (t->isVisible())
                out << t->property("text").toString();
        return out;
    };
    QTRY_COMPARE(lines("readinessLine"), (QStringList{"Docker: not prepared (the first agent to use it prepares it)", "Docker can't run here: qemu isn't installed"}));
    QTRY_COMPARE(h.backend.resources().size(), 2);
    QVERIFY2(h.texts().contains("1 Docker · 2.1 GB memory · 2.8 GB disk"), qPrintable(h.texts()));
    QVERIFY2(h.texts().contains("On (default)"), qPrintable(h.texts()));
    // the machine that can't: the server's command to copy, and How to fix
    openFixes();
    QCOMPARE(lines("fixCommand"), QStringList{"sudo /usr/local/bin/swbctl machine setup --kvm --user sb-chat"});
    QVERIFY2(h.texts().contains("Run this on that machine, then Check again:"), qPrintable(h.texts()));
    QQuickItem *docs = nullptr;
    for (QQuickItem *d : itemsNamed(h.view.contentItem(), "fixDocs")) if (d->isVisible()) docs = d;
    QVERIFY(docs);
    m_opened.clear();
    h.click(docs);
    QTRY_COMPARE(m_opened, QList<QUrl>{QUrl("https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/docker-for-agents.md#machines-that-cant-run-it")});
    h.shot("resources-project-section");

    // Prepare now
    auto *prep = itemsNamed(h.view.contentItem(), "prepareNow").value(0);
    QVERIFY(prep && prep->isEnabled());
    h.click(prep);
    QTRY_COMPARE(host.count("POST", "/projects/pj/resources/docker/prepare"), 1);
    QTest::qWait(500); // (its own read again, done)
    const QList<QQuickItem *> readinessRows = itemsNamed(h.view.contentItem(), "readinessRow");
    QCOMPARE(readinessRows.size(), 2);
    const int reads = host.count("GET", "/projects/pj/resources");
    { // (the server's next reading says it too)
        QJsonObject m = machines[0].toObject();
        m["prepared"] = QJsonObject{{"docker", "preparing"}};
        machines[0] = m;
    }
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m1"}, {"machine", "gmktec"}, {"state", "preparing"},
                                                                                 {"progress", QVariantMap{{"step", "image"}, {"text", "Building the VM image on gmktec (4 steps done)"}, {"done", 4}, {"unit", "steps"}}}}}});
    QTRY_COMPARE(lines("readinessLine").value(0), QString("Docker: Building the VM image on gmktec (4 steps done)"));
    QTRY_VERIFY(!prep->isEnabled()); // (one preparation at a time)
    // (the list read again as the build's steps come, changed: the rows stay, updated in place)
    QTRY_VERIFY(host.count("GET", "/projects/pj/resources") >= reads + 1);
    QTest::qWait(100);
    QVERIFY(itemsNamed(h.view.contentItem(), "readinessRow") == readinessRows);
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m1"}, {"state", "ready"}, {"disk", 429496729}}}});
    QTRY_COMPARE(lines("readinessLine").value(0), QString("Docker ready · VM image 410 MB"));
    QTest::qWait(100);
    QVERIFY(!prep->isEnabled()); // (nothing left to prepare: ready, and one that can't)

    // Check again on the one that can't
    auto acts = itemsNamed(h.view.contentItem(), "readinessAct");
    QList<QQuickItem *> shown;
    for (auto *a : acts) if (a->isVisible()) shown << a;
    QCOMPARE(shown.size(), 1);
    QCOMPARE(shown[0]->property("text").toString(), QString("Check again"));
    h.click(shown[0]);
    QTRY_COMPARE(host.count("POST", "/machines/m2/resources/setup"), 1);

    // a failed build: its reason, and Try again builds it again at once
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m1"}, {"state", "failed"},
                                                                                 {"reason", "no space left on device"}, {"disk", 0}}}});
    QTRY_COMPARE(lines("readinessLine").value(0), QString("Docker couldn't be prepared here: no space left on device"));
    shown.clear();
    for (auto *a : itemsNamed(h.view.contentItem(), "readinessAct")) if (a->isVisible()) shown << a;
    QCOMPARE(shown.size(), 2);
    QCOMPARE(shown[0]->property("text").toString(), QString("Try again"));
    h.click(shown[0]);
    QTRY_COMPARE(host.count("POST", "/machines/m1/resources/setup"), 1);

    // a tier this app doesn't know reads as none: it can't run here, nothing to prepare, Check again
    {
        QJsonObject m = machines[0].toObject();
        m["capability"] = QJsonObject{{"docker", QJsonObject{{"tier", "microvm"}}}};
        machines[0] = m;
        emit h.backend.machinesChanged(); // (the section reads its machines again)
        QTRY_COMPARE(lines("readinessLine").value(0), QString("Docker can't run here: not supported"));
        shown.clear();
        for (auto *a : itemsNamed(h.view.contentItem(), "readinessAct")) if (a->isVisible()) shown << a;
        QCOMPARE(shown.size(), 2);
        QCOMPARE(shown[0]->property("text").toString(), QString("Check again"));
        QVERIFY(!prep->isEnabled());
    }

    // Stop all asks once more
    auto *all = itemsNamed(h.view.contentItem(), "projectStopAll").value(0);
    QVERIFY(all && all->isVisible());
    h.click(all);
    QTRY_COMPARE(all->property("text").toString(), QString("Stop all 1?"));
    QTest::qWait(550);
    host.delayMs = 400;
    h.click(all);
    QTRY_COMPARE(host.count("POST", "/projects/pj/resources/stop"), 1);
    QVERIFY(!all->isEnabled()); // (on its way: not asked again until it answers)
    QTRY_VERIFY(all->isEnabled());
    host.delayMs = 0;

    // the switch: off, at once
    auto *sw = itemsNamed(h.view.contentItem(), "projectDockerSwitch").value(0);
    QVERIFY(sw && sw->property("checked").toBool());
    h.click(sw);
    QTRY_COMPARE(patched.value("docker").toString(), QString("off"));
    QTRY_VERIFY(sw->isEnabled()); // (its answer in, and the project read again: before it's changed below)
    QTest::qWait(100);
    QVERIFY(!itemsNamed(h.view.contentItem(), "projectDockerDefault").value(0)->isVisible()); // (the default: nothing to go back to)
    h.backend.m_project = {{"id", "pj"}, {"name", "Portal"}, {"docker", "off"}, {"docker_default", false}};
    emit h.backend.projectChanged();
    QTRY_VERIFY(!h.texts().contains("On (default)"));
    // set here: back to the default
    auto *def = itemsNamed(h.view.contentItem(), "projectDockerDefault").value(0);
    QTRY_VERIFY(def && def->isVisible());
    h.shot("resources-project-set-off");
    h.click(def);
    QTRY_VERIFY(patched.contains("docker") && patched.value("docker").toString().isEmpty());
}

// Settings → Docker & devices: each machine's state (ready with its size, not set up, can't
// with its fix), the keep switch (PUT), Set up all and one, and Remove asking once more.
void SwitchboardTests::resourcesSettingsPane() {
    bool keep = false;
    int only = 0; // (1: the ready and the can't; 2: the can't alone)
    QJsonObject put;
    QJsonArray setups;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/resources/setup") {
            const QJsonObject img{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "local"}, {"machine", "atlas"}, {"state", "ready"}, {"disk", 429496729.0}, {"used_by", 0}};
            const QJsonObject cache{{"id", "docker-cache"}, {"kind", "docker-cache"}, {"machine_id", "local"}, {"machine", "atlas"}, {"state", "ready"}, {"disk", 2147483648.0}, {"used_by", 1}};
            const QJsonObject vm{{"docker", QJsonObject{{"tier", "vm"}}}};
            const QJsonObject failed{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m3"}, {"machine", "nuc"}, {"state", "failed"},
                                     {"reason", "no space left on device"}, {"disk", 0}, {"used_by", 0}};
            QJsonArray ms{QJsonObject{{"machine_id", "local"}, {"machine", "atlas"}, {"online", true}, {"capability", vm}, {"state", "ready"},
                                      {"bytes", 2576980377.0}, {"items", QJsonArray{img, cache}}},
                          QJsonObject{{"machine_id", "m1"}, {"machine", "gmktec"}, {"online", true}, {"capability", vm}, {"state", "missing"},
                                      {"bytes", 0}, {"items", QJsonArray{}}},
                          QJsonObject{{"machine_id", "m2"}, {"machine", "pi"}, {"online", true},
                                      {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "none"}, {"reason", "no /dev/kvm"}, {"fix", "kvm"}, {"docs", "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/docker-for-agents.md#machines-that-cant-run-it"}, {"command", "sudo /usr/local/bin/swbctl machine setup --kvm --user sb-chat"}}}}},
                                      {"state", "cant"}, {"bytes", 0}, {"items", QJsonArray{}}},
                          QJsonObject{{"machine_id", "m3"}, {"machine", "nuc"}, {"online", true}, {"capability", vm}, {"state", "failed"},
                                      {"bytes", 0}, {"items", QJsonArray{failed}}}};
            if (only) ms = only == 1 ? QJsonArray{ms[0], ms[2]} : QJsonArray{ms[2]};
            out = QJsonDocument(QJsonObject{{"docker", QJsonObject{{"keep", keep}, {"machines", ms}}}}).toJson();
            return true;
        }
        if (r.method == "PUT" && r.path == "/settings/resources") { put = r.body; keep = put.value("docker_keep").toBool(); out = QJsonDocument(r.body).toJson(); return true; }
        if (r.method == "POST" && r.path == "/resources/setup") { setups.append(r.body); out = R"({"machines":["m1"]})"; return true; }
        if (r.method == "DELETE" || r.method == "POST") { out = R"({"ok":true})"; return true; }
        return false;
    };
    QmlHarness h(860, 760, host.url());
    h.backend.m_machines = {QVariantMap{{"id", "local"}, {"name", "atlas"}, {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}}}}};
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nimport Switchboard\nRectangle { width: 860; height: 760; color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                    " ResourcesPane { x: 32; y: 14; width: parent.width - 64; active: true } }"),
             qPrintable(h.warnings.join("\n")));
    auto lines = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(h.view.contentItem(), name))
            if (t->isVisible())
                out << t->property("text").toString();
        return out;
    };
    QTRY_COMPARE(lines("setupState"), (QStringList{"Ready · 2.4 GB", "Not set up", "Can't run Docker for agents: no /dev/kvm",
                                                   "The VM image couldn't be built: no space left on device"}));
    QVERIFY2(h.texts().contains("2.4 GB on 1 machine"), qPrintable(h.texts()));
    openFixes();
    QCOMPARE(lines("fixCommand"), QStringList{"sudo /usr/local/bin/swbctl machine setup --kvm --user sb-chat"});
    QVERIFY2(h.texts().contains("Run this on that machine, then Check again:") && h.texts().contains("How to fix"), qPrintable(h.texts()));
    h.shot("resources-settings-pane");

    auto *sw = itemsNamed(h.view.contentItem(), "dockerKeep").value(0);
    QVERIFY(sw && !sw->property("checked").toBool());
    h.click(sw);
    QTRY_VERIFY(put.value("docker_keep").toBool());
    QTRY_VERIFY(sw->property("checked").toBool());

    h.click(itemsNamed(h.view.contentItem(), "setupAll").value(0));
    QTRY_COMPARE(setups.size(), 1);
    QCOMPARE(setups[0].toObject(), (QJsonObject{{"kind", "docker"}}));
    QList<QQuickItem *> acts;
    for (auto *a : itemsNamed(h.view.contentItem(), "setupMachineAct")) if (a->isVisible()) acts << a;
    QCOMPARE(acts.size(), 3); // (gmktec: Set up; pi: Check again; nuc: Try again)
    QCOMPARE(acts[0]->property("text").toString(), QString("Set up"));
    QCOMPARE(acts[1]->property("text").toString(), QString("Check again"));
    QCOMPARE(acts[2]->property("text").toString(), QString("Try again"));
    h.click(acts[0]);
    QTRY_COMPARE(setups.size(), 2);
    QCOMPARE(setups[1].toObject().value("machines").toArray(), QJsonArray{"m1"});
    // a failed build is tried again at once
    h.click(acts[2]);
    QTRY_COMPARE(host.count("POST", "/machines/m3/resources/setup"), 1);

    // what it holds, and Remove
    h.click(itemsNamed(h.view.contentItem(), "setupExpand").value(0));
    QList<QQuickItem *> rm;
    QTRY_VERIFY([&] { rm.clear(); for (auto *a : itemsNamed(h.view.contentItem(), "setupRemove")) if (a->isVisible()) rm << a; return rm.size() == 2; }());
    QVERIFY2(h.texts().contains("Image cache · used by 1 running"), qPrintable(h.texts()));
    h.shot("resources-settings-items");
    // the image cache empties while a VM runs (its images are on its own disk)
    QCOMPARE(rm[1]->property("text").toString(), QString("Empty"));
    QVERIFY(rm[1]->isEnabled());
    h.click(rm[1]);
    QTRY_COMPARE(rm[1]->property("text").toString(), QString("Empty? Images download again"));
    QTest::qWait(550);
    host.delayMs = 400;
    h.click(rm[1]);
    QTRY_COMPARE(host.count("DELETE", "/machines/local/resources/shared/docker-cache"), 1);
    QVERIFY(!rm[1]->isEnabled()); // (on its way: it can't be asked again until it answers)
    QVERIFY(rm[0]->isEnabled());  // (the other item's is its own)
    QTRY_VERIFY(rm[1]->isEnabled());
    host.delayMs = 0;
    h.click(rm[0]);
    QTRY_COMPARE(rm[0]->property("text").toString(), QString("Remove? Rebuilt on next use (minutes)"));
    QTest::qWait(550);
    h.click(rm[0]);
    QTRY_COMPARE(host.count("DELETE", "/machines/local/resources/shared/docker-image"), 1);

    // every machine ready (or one that can't): nothing to set up, and the button says so by
    // waiting
    only = 1;
    QMetaObject::invokeMethod(h.find("resourcesPane"), "load");
    auto *all = itemsNamed(h.view.contentItem(), "setupAll").value(0);
    QTRY_COMPARE(lines("setupState"), (QStringList{"Ready · 2.4 GB", "Can't run Docker for agents: no /dev/kvm"}));
    QTRY_VERIFY(!all->isEnabled());
    // nothing held: no description, and the section's actions stay on its right
    only = 2;
    QMetaObject::invokeMethod(h.find("resourcesPane"), "load");
    QTRY_COMPARE(lines("setupState"), (QStringList{"Can't run Docker for agents: no /dev/kvm"}));
    QVERIFY(!h.texts().contains(" on 1 machine"));
    auto *card = itemsNamed(h.view.contentItem(), "setupMachine").value(0);
    QVERIFY(card);
    QTRY_VERIFY2(qAbs(all->mapToScene({all->width(), 0}).x() - card->mapToScene({card->width(), 0}).x()) < 20,
             qPrintable(QString("Set up at %1, the card ends at %2").arg(all->mapToScene({all->width(), 0}).x()).arg(card->mapToScene({card->width(), 0}).x())));
}

// Docker without a VM (the compose tier; switchboard-core: client-contract.md "Docker without
// a VM"): a machine without KVM whose capability offers it shows the switch with its trade-off
// and Learn more, in Settings → Docker & devices, the project's machine lines and the
// machine's Resources tab; a VM machine and an older server's (no field) don't. On, the
// capability reads compose ("Docker (no VM)"), a chat's row says so, and the switch turns it off.
void SwitchboardTests::resourcesDockerWithoutVm() {
    const QString docs = "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/docker-for-agents.md#docker-without-a-vm";
    bool noVm = false;
    bool lagging = false; // (the machine's record follows a PATCH at once; its capability with its next report)
    QJsonObject lagCap;
    QList<QJsonObject> patches;
    auto capOf = [&](bool on) {
        return on ? QJsonObject{{"docker", QJsonObject{{"tier", "compose"}, {"docs", docs}}}}
                  : QJsonObject{{"docker", QJsonObject{{"tier", "none"}, {"reason", "no KVM: /dev/kvm is missing"}, {"fix", "kvm"}, {"offer", "compose"}, {"docs", docs},
                                                       {"command", "sudo /usr/local/bin/swbctl machine setup --kvm --user sb-chat"}}}};
    };
    const QJsonObject vm{{"docker", QJsonObject{{"tier", "vm"}}}};
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/machines") {
            out = QJsonDocument(QJsonArray{QJsonObject{{"id", "m1"}, {"name", "pi"}, {"online", true}, {"docker_no_vm", noVm}, {"capability", lagging ? lagCap : capOf(noVm)}},
                                           QJsonObject{{"id", "m2"}, {"name", "gmktec"}, {"online", true}, {"docker_no_vm", false}, {"capability", vm}},
                                           QJsonObject{{"id", "m3"}, {"name", "old"}, {"online", true}, {"capability", capOf(false)}}}).toJson(); // (an older server's: no field)
            return true;
        }
        if (r.method == "PATCH" && r.path == "/machines/m1") { patches << r.body; noVm = r.body.value("docker_no_vm").toBool(); out = QJsonDocument(r.body).toJson(); return true; }
        if (r.method == "GET" && r.path == "/resources/setup") {
            QJsonArray ms;
            for (const auto &[id, name, cap] : {std::tuple{"m1", "pi", capOf(noVm)}, {"m2", "gmktec", vm}, {"m3", "old", capOf(false)}})
                ms.append(QJsonObject{{"machine_id", id}, {"machine", name}, {"online", true}, {"capability", cap}, {"state", QString(id) == "m2" ? "missing" : "cant"}, {"bytes", 0}, {"items", QJsonArray{}}});
            out = QJsonDocument(QJsonObject{{"docker", QJsonObject{{"keep", false}, {"machines", ms}}}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path == "/projects/pj/resources") {
            QJsonArray ms{QJsonObject{{"machine_id", "m1"}, {"machine", "pi"}, {"online", true}, {"capability", capOf(noVm)}, {"prepared", QJsonObject{}}},
                          QJsonObject{{"machine_id", "m2"}, {"machine", "gmktec"}, {"online", true}, {"capability", vm}, {"prepared", QJsonObject{{"docker", "ready"}}}}};
            out = QJsonDocument(QJsonObject{{"resources", QJsonArray{}}, {"shared", QJsonArray{}}, {"machines", ms}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path.startsWith("/machines/m1/")) { out = R"({"resources":[],"shared":[]})"; return true; }
        return false;
    };
    auto shownIn = [](QQuickItem *root, const char *name) { QList<QQuickItem *> out; for (QQuickItem *i : itemsNamed(root, name)) if (i->isVisible()) out << i; return out; };
    // (the switch, found again each time: a reading rebuilds the machines' lines)
    auto checked = [&](QQuickItem *root) { QQuickItem *s = shownIn(root, "noVmSwitch").value(0); return s && s->property("checked").toBool(); };
    const QString sentence = "Each chat's Docker runs as a rootless engine on this machine's own kernel, without a VM: a container can't get root here, but a kernel bug would reach the machine, and containers' own memory limits aren't applied.";

    // Settings → Docker & devices: one switch (pi's), off, with the cause's fix above it
    {
        QmlHarness h(860, 900, host.url());
        h.backend.setEngine(h.view.engine());
        h.backend.loadMachines();
        QTRY_COMPARE(h.backend.machines().size(), 3);
        QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nimport Switchboard\nRectangle { width: 860; height: 900; color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                        " ResourcesPane { x: 32; y: 14; width: parent.width - 64; active: true } }"),
                 qPrintable(h.warnings.join("\n")));
        QTRY_COMPARE(shownIn(h.view.contentItem(), "noVmSwitch").size(), 1);
        QVERIFY(!checked(h.view.contentItem()));
        QVERIFY2(h.texts().contains("Docker without a VM (weaker isolation)") && h.texts().contains(sentence), qPrintable(h.texts()));
        QVERIFY2(h.texts().contains("Can't run Docker for agents: no KVM: /dev/kvm is missing"), qPrintable(h.texts()));
        h.shot("resources-novm-settings-off");
        h.click(shownIn(h.view.contentItem(), "noVmLearn").value(0));
        QTRY_COMPARE(m_opened.value(m_opened.size() - 1), QUrl(docs));
        // on: the PATCH, then the capability's compose (by the machines' reading)
        h.click(shownIn(h.view.contentItem(), "noVmSwitch").value(0));
        QTRY_COMPARE(patches.size(), 1);
        QCOMPARE(patches[0], (QJsonObject{{"docker_no_vm", true}}));
        QTRY_VERIFY(checked(h.view.contentItem()));
        QTRY_VERIFY2(h.texts().contains("Docker (no VM): no KVM on this machine, nothing to set up"), qPrintable(h.texts()));
        QCOMPARE(shownIn(h.view.contentItem(), "noVmSwitch").size(), 1); // (still there: to turn it off)
        h.shot("resources-novm-settings-on");
    }
    // the project's machine lines: pi's line reads compose, with the switch to turn it off
    {
        QmlHarness h(860, 900, host.url());
        h.backend.m_project = {{"id", "pj"}, {"name", "Portal"}, {"docker", "on"}, {"docker_default", true}};
        h.backend.m_projectId = "pj";
        h.backend.setEngine(h.view.engine());
        h.backend.loadMachines();
        QTRY_COMPARE(h.backend.machines().size(), 3);
        QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nimport Switchboard\nRectangle { width: 860; height: 900; color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                        " ProjectResources { x: 32; y: 14; width: parent.width - 64; active: true } }"),
                 qPrintable(h.warnings.join("\n")));
        QTRY_COMPARE(shownIn(h.view.contentItem(), "noVmSwitch").size(), 1);
        QTRY_VERIFY(checked(h.view.contentItem()));
        QTRY_VERIFY2(h.texts().contains("Docker (no VM): no KVM on this machine"), qPrintable(h.texts()));
        h.shot("resources-novm-project-on");
        h.click(shownIn(h.view.contentItem(), "noVmSwitch").value(0)); // off again
        QTRY_COMPARE(patches.size(), 2);
        QCOMPARE(patches[1], (QJsonObject{{"docker_no_vm", false}}));
        QTRY_VERIFY2(h.texts().contains("Docker can't run here: no KVM: /dev/kvm is missing"), qPrintable(h.texts()));
        QTRY_VERIFY(!checked(h.view.contentItem()));
    }
    // the machine's Resources tab: the cause, its fix and the switch; a chat's row on the compose tier
    {
        QmlHarness h(700, 880, host.url());
        h.backend.setEngine(h.view.engine());
        h.backend.loadMachines();
        QTRY_COMPARE(h.backend.machines().size(), 3);
        QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nimport Switchboard\nRectangle { width: 700; height: 880; color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                        " MachineResources { x: 24; y: 14; width: parent.width - 48; active: true; machine: backend.machines[0] } }"),
                 qPrintable(h.warnings.join("\n")));
        QTRY_COMPARE(shownIn(h.view.contentItem(), "noVmSwitch").size(), 1);
        QVERIFY2(h.texts().contains("Docker can't run here: no KVM: /dev/kvm is missing") && h.texts().contains("Docker without a VM (weaker isolation)"), qPrintable(h.texts()));
        h.shot("resources-novm-machine-off");
        QJsonObject r = resource("th", "running", QDateTime::currentMSecsSinceEpoch());
        r["detail"] = QJsonObject{{"tier", "compose"}, {"containers", 2}, {"ports", QJsonArray{8080}}};
        QCOMPARE(h.eval(h.view.rootObject(), "Res.holdLine(" + QString::fromUtf8(QJsonDocument(r).toJson(QJsonDocument::Compact)) + ")").toString(),
                 QString("Docker (no VM) · 2 containers · Ports 8080"));
    }
    // turned off where the compose tier ran: the record says off at once, the capability (compose,
    // no offer) follows later; the switch stays, off, until the capability shows it again
    {
        noVm = true;
        lagging = true;
        lagCap = capOf(true);
        QmlHarness h(400, 300, host.url());
        h.backend.setEngine(h.view.engine());
        h.backend.loadMachines();
        QTRY_COMPARE(h.backend.machines().size(), 3);
        QVERIFY2(h.load("import QtQuick\nimport Switchboard\nColumn { width: 400; NoVmSwitch { objectName: \"m1\"; width: 400; machineId: \"m1\" } }"), qPrintable(h.warnings.join("\n")));
        auto *sw = qobject_cast<QQuickItem *>(h.find("m1"));
        QTRY_VERIFY(sw->isVisible() && checked(h.view.contentItem()));
        const int reads = host.count("GET", "/machines");
        h.click(shownIn(h.view.contentItem(), "noVmSwitch").value(0));
        QTRY_COMPARE(patches.size(), 3);
        QCOMPARE(patches[2], (QJsonObject{{"docker_no_vm", false}}));
        QTRY_COMPARE(host.count("GET", "/machines"), reads + 1);
        QTRY_VERIFY(!h.backend.machines().value(0).toMap().value("docker_no_vm").toBool());
        QTest::qWait(100);
        QVERIFY(sw->isVisible()); // (the reads disagree: the value just set holds)
        QVERIFY(!checked(h.view.contentItem()));
        lagging = false;
        // (the capability's report: offers compose again; a read in flight serves an asker, so ask until one lands)
        for (int i = 0; i < 50 && !h.eval(sw, "pending === undefined").toBool(); ++i) {
            h.backend.loadMachines();
            QTest::qWait(100);
        }
        QVERIFY(h.eval(sw, "pending === undefined").toBool());
        QVERIFY(sw->isVisible() && !checked(h.view.contentItem()));
    }
    // a server without the field: none (m3 offers it but can't be set); a VM machine: none
    QmlHarness h(400, 300, host.url());
    h.backend.setEngine(h.view.engine());
    h.backend.loadMachines();
    QTRY_COMPARE(h.backend.machines().size(), 3);
    QVERIFY2(h.load("import QtQuick\nimport Switchboard\nColumn { NoVmSwitch { objectName: \"m2\"; machineId: \"m2\" } NoVmSwitch { objectName: \"m3\"; machineId: \"m3\" } }"), qPrintable(h.warnings.join("\n")));
    QVERIFY(!qobject_cast<QQuickItem *>(h.find("m2"))->isVisible());
    QVERIFY(!qobject_cast<QQuickItem *>(h.find("m3"))->isVisible());
}

// A machine's Resources tab: what runs there with its memory against the machine's, what it
// can run, what stopped ones keep (with the way to Storage), Stop all; Usage's tile opens it.
// Its Storage lists Docker for agents' disks with Free and Remove.
void SwitchboardTests::resourcesMachineView() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QJsonObject withPorts = resource("th", "running", now);
    withPorts["detail"] = QJsonObject{{"tier", "vm"}, {"containers", 3}, {"ports", QJsonArray{8080, 5432, 3000, 6379, 9200}}};
    QJsonArray rows{withPorts, resource("t2", "stopped", now)};
    QVariantList pool; // the machines the server has (a read again answers them, not "{}")
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/machines") { out = QJsonDocument(QJsonArray::fromVariantList(pool)).toJson(); return true; }
        if (r.method == "GET" && r.path == "/resources") { out = QJsonDocument(QJsonObject{{"resources", rows}, {"shared", QJsonArray{}}}).toJson(); return true; } // (read once the pool shows the capability)
        if (r.method == "GET" && r.path == "/machines/m1/resources") { out = QJsonDocument(QJsonObject{{"resources", rows}, {"shared", QJsonArray{}}}).toJson(); return true; }
        if (r.method == "GET" && r.path == "/machines/m2/resources") { out = R"({"resources":[],"shared":[]})"; return true; }
        if (r.method == "GET" && r.path == "/machines/m1/usage") {
            out = QJsonDocument(QJsonObject{{"hostname", "gmktec"}, {"os", "Arch Linux"}, {"kernel", "6.12"}, {"uptime_s", 3600}, {"cpu", QJsonObject{{"percent", 12}, {"load", QJsonArray{0.4, 0.3, 0.2}}}},
                                            {"memory", QJsonObject{{"total", 34144990003.0}, {"used", 9000000000.0}, {"available", 25000000000.0}}},
                                            {"disks", QJsonArray{}}, {"docker", QJsonObject{{"chats", 1}, {"containers", 2}, {"images", 3}}},
                                            {"docker_host", QJsonObject{{"version", "29.10.2"}, {"source", "ce"}, {"package", "docker-ce"}, {"live_restore", true}}}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path == "/machines/m1/storage") {
            out = QJsonDocument(QJsonObject{{"taken", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"disk", QJsonObject{{"total", 500e9}, {"free", 300e9}, {"used", 200e9}, {"path", "/"}}},
                {"totals", QJsonObject{{"images", 0}, {"build_cache", 0}, {"projects", 0}, {"chats", 0}, {"other", 0}, {"reclaimable", 0}, {"resources", 1932735283.0}}},
                {"images", QJsonArray{}}, {"build_cache", QJsonObject{}}, {"projects", QJsonArray{}}, {"chats", QJsonArray{}}, {"other", QJsonArray{}}, {"foreign_images", QJsonArray{}},
                {"resources", QJsonArray{QJsonObject{{"id", "t2/docker"}, {"clean", "resource_disk"}, {"kind", "docker"}, {"thread_id", "t2"}, {"title", "Migrate CI"}, {"project", "pj"},
                                                     {"state", "stopped"}, {"size", 1503238553.0}, {"clean_option", QJsonObject{{"ok", true}, {"note", "Free its disk"}}}},
                                         QJsonObject{{"id", "docker-image"}, {"clean", "resource_shared"}, {"kind", "docker-image"}, {"title", "Docker for agents' VM image"},
                                                     {"state", "ready"}, {"size", 429496730.0}, {"clean_option", QJsonObject{{"why_not", "a chat's Docker runs from it"}}}},
                                         QJsonObject{{"id", "docker-cache"}, {"clean", "resource_shared"}, {"kind", "docker-cache"}, {"title", "Docker for agents' registry cache"},
                                                     {"state", "ready"}, {"size", 2147483648.0}, {"clean_option", QJsonObject{{"ok", true}, {"note", "Empty it?"}}}}}}}).toJson();
            return true;
        }
        if (r.method == "POST") { out = R"({"ok":true,"freed":0,"done":"freed"})"; return true; }
        return false;
    };
    QmlHarness h(700, 880, host.url());
    const QVariantMap m1{{"id", "m1"}, {"name", "gmktec"}, {"online", true}, {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}}}};
    pool = {m1};
    h.backend.m_machines = pool;
    h.backend.m_projects = {QVariantMap{{"id", "pj"}, {"name", "Portal"}}};
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Fix checkout flow"}, {"status", "running"}});
    h.backend.m_threads.insert("t2", QVariantMap{{"id", "t2"}, {"project_id", "pj"}, {"title", "Migrate CI"}, {"status", "idle"}});
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                    " Material.background: Ui.raised; Material.foreground: Ui.strong; MachineUsage { objectName: \"usage\" } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *sheet = h.find("usage");
    QVERIFY(sheet);
    auto lines = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(h.view.contentItem(), name))
            if (t->isVisible())
                out << t->property("text").toString();
        return out;
    };
    QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, m1), Q_ARG(QVariant, "resources"));
    QTRY_COMPARE(lines("machineResourcesHead"), QStringList{"1 Docker"});
    QTRY_COMPARE(lines("machineResourcesMemory"), QStringList{"2.1 of 32 GB memory"});
    QCOMPARE(lines("machineCanRun"), QStringList{"Can run: Docker (VM)"});
    QCOMPARE(lines("machineResourcesKept"), QStringList{"Kept on disk (stopped): 1 · 1.4 GB"});
    QCOMPARE(lines("resourceTitle"), QStringList{"Fix checkout flow · Portal"});
    QCOMPARE(lines("resourceHolds"), QStringList{"3 containers · Ports 8080, 5432, 3000, 6379 +1 · 2.1 of 12 GB · 6 CPUs"});
    QVERIFY(lines("machineImageFailed").isEmpty()); // (no failed VM image: no Set up again)
    h.shot("resources-machine-tab");
    // its VM image's build failed: why, and Set up again (asks the machine's setup at once)
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m1"}, {"machine", "gmktec"},
                                                                                {"state", "failed"}, {"reason", "no space left on device"}, {"disk", 0}}}});
    QTRY_COMPARE(lines("machineImageFailed"), QStringList{"The VM image couldn't be built: no space left on device"});
    h.shot("resources-machine-image-failed");
    h.click(itemsNamed(h.view.contentItem(), "machineImageSetupAgain").value(0));
    QTRY_COMPARE(host.count("POST", "/machines/m1/resources/setup"), 1);
    // (then the machines are read again; its answer may land at any time after this, so it is
    // the server's pool: an empty answer here once took the capability away mid-test)
    QTRY_COMPARE(host.count("GET", "/machines"), 1);
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m1"}, {"machine", "gmktec"},
                                                                                {"state", "preparing"}, {"disk", 0}}}});
    QTRY_VERIFY(lines("machineImageFailed").isEmpty());
    auto *all = itemsNamed(h.view.contentItem(), "machineStopAll").value(0);
    QVERIFY(all && all->isVisible());
    h.click(all);
    QTest::qWait(550);
    h.click(all);
    QTRY_COMPARE(host.count("POST", "/machines/m1/resources/stop"), 1);

    // to Storage: the section with Free (asks once more) and the image's Remove held back
    h.click(itemsNamed(h.view.contentItem(), "machineResourcesStorage").value(0));
    QTRY_COMPARE(sheet->property("tab").toString(), QString("storage"));
    QTRY_VERIFY(itemsNamed(h.view.contentItem(), "storageResources").value(0) && itemsNamed(h.view.contentItem(), "storageResources").value(0)->isVisible());
    QVERIFY2(h.texts().contains("Migrate CI") && h.texts().contains("VM image") && h.texts().contains("Docker for agents") && h.texts().contains("Image cache"), qPrintable(h.texts()));
    auto *emptyBtn = itemsNamed(h.view.contentItem(), "clean:resource_shared:docker-cache").value(0);
    QVERIFY(emptyBtn && emptyBtn->childItems().value(0)->isEnabled());
    auto *freeBtn = itemsNamed(h.view.contentItem(), "clean:resource_disk:t2/docker").value(0);
    auto *rmBtn = itemsNamed(h.view.contentItem(), "clean:resource_shared:docker-image").value(0);
    QVERIFY(freeBtn && rmBtn);
    QVERIFY(!rmBtn->childItems().value(0)->isEnabled()); // (in use: why not, on hover)
    // (a failed VM image, or a chat's starting, in their own words: not a chat's "unknown")
    QObject *sec = itemsNamed(h.view.contentItem(), "storageResources").value(0);
    QCOMPARE(h.eval(sec, "view.resState('failed')").toString(), QString("failed"));
    QCOMPARE(h.eval(sec, "view.resTint('failed')").value<QColor>(), h.eval(sec, "Ui.bad").value<QColor>());
    QCOMPARE(h.eval(sec, "view.resState('starting')").toString(), QString("starting"));
    h.shot("resources-machine-storage");
    h.click(freeBtn);
    QTest::qWait(550);
    h.click(freeBtn);
    QTRY_COMPARE(host.count("POST", "/machines/m1/storage/clean"), 1);

    // Usage: the tile, which opens Resources; the machine's Docker (its usage's reading)
    QMetaObject::invokeMethod(sheet, "pick", Q_ARG(QVariant, "usage"));
    QTRY_VERIFY2(h.texts().contains("VMs and devices"), qPrintable(h.texts()));
    QTRY_VERIFY2(h.texts().contains("Docker 29.10.2 · Docker CE · live-restore on"), qPrintable(h.texts()));
    QVERIFY(lines("machineDockerNotice").isEmpty());
    h.shot("resources-machine-usage-docker");

    // a machine that can't: why, the server's command to copy, How to fix, Check again
    const QVariantMap m2{{"id", "m2"}, {"name", "pi"}, {"online", true},
                         {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "none"}, {"reason", "no /dev/kvm"}, {"fix", "kvm"}, {"docs", "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/docker-for-agents.md#machines-that-cant-run-it"}, {"command", "sudo /usr/local/bin/swbctl machine setup --kvm --user sb-chat"}}}}}};
    pool = {m1, m2};
    h.backend.m_machines = pool;
    QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, m2), Q_ARG(QVariant, "resources"));
    QTRY_COMPARE(lines("machineCanRun"), QStringList{"Docker can't run here: no /dev/kvm"});
    openFixes();
    QCOMPARE(lines("fixCommand"), QStringList{"sudo /usr/local/bin/swbctl machine setup --kvm --user sb-chat"});
    auto anyShown = [&](const char *name) { for (QQuickItem *d : itemsNamed(h.view.contentItem(), name)) if (d->isVisible()) return true; return false; };
    QVERIFY(anyShown("fixDocs"));
    QVERIFY(anyShown("machineCheckAgain"));
    h.shot("resources-machine-cant-run");

    // a machine whose service user has no systemd of its own: the same cause, its command
    const QVariantMap m3{{"id", "m3"}, {"name", "nuc"}, {"online", true},
                         {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "none"}, {"reason", "sh1d0w's own systemd isn't running (it runs the VMs): loginctl enable-linger sh1d0w"},
                                                                        {"fix", "kvm"}, {"docs", "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/docker-for-agents.md#machines-that-cant-run-it"}, {"command", "sudo /home/sh1d0w/.local/bin/swbctl machine setup --kvm --user sh1d0w"}}}}}};
    pool = {m1, m2, m3};
    h.backend.m_machines = pool;
    QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, m3), Q_ARG(QVariant, "resources"));
    QTRY_COMPARE(lines("machineCanRun"), QStringList{"Docker can't run here: sh1d0w's own systemd isn't running (it runs the VMs): loginctl enable-linger sh1d0w"});
    openFixes();
    QCOMPARE(lines("fixCommand"), QStringList{"sudo /home/sh1d0w/.local/bin/swbctl machine setup --kvm --user sh1d0w"});
    QVERIFY(anyShown("fixDocs"));
    h.shot("resources-machine-no-systemd");
}

// In the window: the coordinator's Overview lists its tree's resources, the worst first, 3 at
// most (the badge counts all); a row opens its chat with the list open; agents' rows show the
// kinds; a machine's notice in Needs you opens that machine's Resources.
void SwitchboardTests::resourcesInTheWindow() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    OverviewSeed s;
    seedOverview(mw, s);
    Backend &b = mw.backend;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    auto mk = [&](const char *t, const char *state, double mem) {
        QJsonObject r = resource(t, state, now, mw.pid);
        if (r.contains("memory")) r["memory"] = QJsonObject{{"used", mem}, {"limit", 12884901888.0}};
        return r;
    };
    QJsonArray listed{mk("h1", "running", 1e9), mk("h2", "failed", 0), mk("h4", "preparing", 0), mk("h5", "stopped", 0), mk("h7", "running", 3e9)};
    const QJsonObject m1{{"id", "m1"}, {"name", "gmktec"}, {"online", true}, {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}}}}}};
    const QJsonObject notice{{"id", "ib_res"}, {"kind", "resource"}, {"project_id", ""}, {"thread_id", ""}, {"created", now},
                             {"body", R"({"action":"resource_notice","machine_id":"m1","kind":"docker","cause":"capability","title":"Docker for agents can't run on gmktec","text":"qemu isn't installed"})"}};
    s.inbox.append(notice);
    b.m_inbox = s.inbox.toVariantList();
    auto overview = mw.custom;
    mw.custom = [&, overview](const MockGitHost::Req &r, int &st, QByteArray &out) {
        if (r.method == "GET" && r.path == "/machines") { out = QJsonDocument(QJsonArray{m1}).toJson(); return true; }
        if (r.method == "GET" && r.path == "/resources") { out = QJsonDocument(QJsonObject{{"resources", listed}, {"shared", QJsonArray{}}}).toJson(); return true; }
        if (r.method == "GET" && (r.path.endsWith("/resources"))) { out = QJsonDocument(QJsonObject{{"resources", listed}, {"shared", QJsonArray{}}}).toJson(); return true; }
        return overview(r, st, out);
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    b.loadMachines();
    QTRY_VERIFY(b.resourcesSupported());
    QTRY_COMPARE(b.resources().size(), 5);
    // (their chats' summaries: the thread events the server sends with them)
    for (const auto &[t, st] : {std::pair{"h1", "running"}, {"h2", "failed"}, {"h4", "preparing"}, {"h7", "running"}})
        b.handleEvent(threadEv(b.m_threads.value(t).toMap(), sum1(st)));
    auto *panel = w->findChild<QQuickItem *>("overviewPanel");
    QVERIFY(panel);
    QQuickItem *sec = nullptr;
    QTRY_VERIFY((sec = named(panel, "overviewResources")) && sec->isVisible());
    QQuickItem *pulls = named(panel, "overviewPulls"), *arts = named(panel, "overviewArtifacts");
    QVERIFY(pulls->y() < sec->y() && sec->y() < arts->y());
    QList<QQuickItem *> rows;
    QTRY_COMPARE((rows = rowsNamed(sec, "overviewResourceRow")).size(), 3);
    QVERIFY2(textsIn(rows[0]).contains("Write the release notes") && textsIn(rows[0]).contains("Couldn't start"), qPrintable(textsIn(rows[0])));
    QVERIFY2(textsIn(rows[1]).contains("Review the gateway change") && textsIn(rows[1]).contains("Getting ready"), qPrintable(textsIn(rows[1])));
    QVERIFY2(textsIn(rows[2]).contains("Archived but working") && textsIn(rows[2]).contains("2.8 GB"), qPrintable(textsIn(rows[2]))); // (the most memory first)
    QVERIFY2(textsIn(sec).contains("4"), qPrintable(textsIn(sec))); // (the badge: all four not stopped)
    QCOMPARE(rows[2]->property("accessibleName").toString(), QString("Docker, Archived but working, Running")); // (no uptime: it would be the panel's first second's)
    // the agents' rows: the kinds their chats run
    QTRY_VERIFY(rowsNamed(panel, "resourceKinds").size() >= 3);
    mw.shot(w, "resources-overview");

    // a row: its chat, with the list open
    QQuickItem *row = rows[0];
    QTest::mouseClick(w, Qt::LeftButton, {}, row->mapToScene({row->width() / 2, row->height() / 2}).toPoint());
    QTRY_COMPARE(b.threadId(), QString("h2"));
    auto listOpen = [&] {
        for (QObject *l : w->findChildren<QObject *>("resourcesList"))
            if (l->property("visible").toBool()) return true;
        return false;
    };
    QTRY_VERIFY(listOpen());
    QTRY_VERIFY(!itemsNamed(w->contentItem(), "resourceStops").isEmpty());
    mw.shot(w, "resources-chat-list");

    // Needs you: the machine's notice opens its Resources
    QObject *inbox = w->findChild<QObject *>("inbox");
    QVERIFY(inbox);
    QMetaObject::invokeMethod(inbox, "openAt", Q_ARG(QVariant, "ib_res")); // (as the Overview's row: scrolled to it)
    QQuickItem *open = nullptr;
    QTRY_VERIFY([&] { for (QQuickItem *o : itemsNamed(w->contentItem(), "inboxResourceOpen")) if (o->isVisible()) { open = o; return true; } return false; }());
    QTRY_VERIFY(open->mapToScene({0, 0}).y() > 0 && open->mapToScene({0, open->height()}).y() < 800);
    QTRY_VERIFY2(textsIn(w->contentItem()).contains("Docker for agents can't run on gmktec"), qPrintable(textsIn(w->contentItem())));
    // (Dismiss beside it: answered with anything, nothing goes to a chat)
    QQuickItem *dismiss = nullptr;
    for (QQuickItem *d : itemsNamed(w->contentItem(), "inboxResourceDismiss")) if (d->isVisible()) dismiss = d;
    QVERIFY(dismiss);
    QCOMPARE(dismiss->parentItem(), open->parentItem());
    mw.shot(w, "resources-inbox-notice");
    QTest::mouseClick(w, Qt::LeftButton, {}, open->mapToScene({open->width() / 2, open->height() / 2}).toPoint());
    QQuickItem *tab = nullptr;
    QTRY_VERIFY((tab = itemsNamed(w->contentItem(), "machineResources").value(0)) && tab->isVisible());
    mw.shot(w, "resources-machine-from-notice");
    QMetaObject::invokeMethod(dismiss, "clicked");
    QTRY_COMPARE(mw.host.count("POST", "/inbox/ib_res/answer"), 1);
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// End to end, against a real server that can't run Docker for agents (skipped unless
// SB_E2E_SERVER and SB_E2E_PROJECT are set; run one with no Docker and no qemu): the app
// detects the feature from the machines' capability; Settings → Docker & devices and the
// project's section say why it can't run with the server's command to copy and How to fix;
// the keep switch and the project's switch reach the server (On (default) until it's set);
// the machine's notice opens its Resources; Check again asks; Dismiss takes the notice away.
void SwitchboardTests::resourcesReachAServer() {
    const QString server = qEnvironmentVariable("SB_E2E_SERVER"), pid = qEnvironmentVariable("SB_E2E_PROJECT");
    if (server.isEmpty() || pid.isEmpty())
        QSKIP("set SB_E2E_SERVER and SB_E2E_PROJECT to run it against a server");
    MainWindowHarness mw(server);
    QVERIFY(mw.ready);
    Backend &b = mw.backend;
    b.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(b.connected(), 15000);
    b.selectProject(pid);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    b.loadMachines();
    QTRY_VERIFY_WITH_TIMEOUT(b.resourcesSupported(), 10000);
    auto visibleTexts = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(w->contentItem(), name))
            if (t->isVisible()) out << t->property("text").toString();
        return out;
    };
    // the server's own answer, from outside the app
    QNetworkAccessManager nam;
    auto send = [&](const QByteArray &method, const QString &path, const QByteArray &body = {}) {
        QNetworkRequest rq(QUrl(server + "/api/v1" + path));
        rq.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        QNetworkReply *reply = nam.sendCustomRequest(rq, method, body);
        QTest::qWaitFor([&] { return reply->isFinished(); }, 10000);
        const QVariantMap out = QJsonDocument::fromJson(reply->readAll()).object().toVariantMap();
        reply->deleteLater();
        return out;
    };
    auto get = [&](const QString &path) { return send("GET", path); };
    for (const QVariant &m : b.machines())
        if (m.toMap().value("capability").toMap().value("docker").toMap().value("tier", "none").toString() != "none")
            QSKIP("a machine of this server can run Docker for agents (resourcesOnARealDocker covers that)");
    send("PATCH", "/projects/" + pid, R"({"docker":""})"); // (the default again: as a run before may have left it)

    // Settings → Docker & devices
    QObject *settings = w->findChild<QObject *>("settings");
    QVERIFY(settings);
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 10));
    QTRY_VERIFY_WITH_TIMEOUT(!visibleTexts("setupState").isEmpty(), 10000);
    QVERIFY2(visibleTexts("setupState").value(0).startsWith("Can't run Docker for agents: "), qPrintable(visibleTexts("setupState").join("|")));
    QTRY_VERIFY2((openFixes(), visibleTexts("fixCommand").value(0).startsWith("sudo ")) && visibleTexts("fixCommand").value(0).contains("machine setup --kvm"),
                 qPrintable(visibleTexts("fixCommand").join("|")));
    mw.shot(w, "e2e-settings-docker");
    const bool keepWas = get("/resources/setup").value("docker").toMap().value("keep").toBool();
    QQuickItem *keep = nullptr;
    for (QQuickItem *k : itemsNamed(w->contentItem(), "dockerKeep")) if (k->isVisible()) keep = k;
    QVERIFY(keep);
    QTest::mouseClick(w, Qt::LeftButton, {}, keep->mapToScene({keep->width() / 2, keep->height() / 2}).toPoint());
    QTRY_VERIFY_WITH_TIMEOUT(keep->property("checked").toBool() != keepWas, 10000);
    QCOMPARE(get("/resources/setup").value("docker").toMap().value("keep").toBool(), !keepWas);
    QTest::mouseClick(w, Qt::LeftButton, {}, keep->mapToScene({keep->width() / 2, keep->height() / 2}).toPoint());
    QTRY_VERIFY_WITH_TIMEOUT(keep->property("checked").toBool() == keepWas, 10000);
    QMetaObject::invokeMethod(settings, "close");

    // the project's section: why it can't run, and the switch
    b.openProjectSettings(pid, "resources");
    QTRY_VERIFY_WITH_TIMEOUT(!visibleTexts("readinessLine").isEmpty(), 10000);
    QVERIFY2(visibleTexts("readinessLine").value(0).startsWith("Docker can't run here: "), qPrintable(visibleTexts("readinessLine").join("|")));
    QVERIFY2(visibleTexts("projectResourcesEmpty").value(0) == "Nothing extra is running, and no disk is kept.", "empty");
    QVERIFY(get("/projects/" + pid).value("project").toMap().value("docker_default").toBool());
    QTRY_VERIFY2(textsIn(w->contentItem()).contains("On (default)"), "On (default)");
    mw.shot(w, "e2e-project-docker");
    QQuickItem *sw = nullptr;
    for (QQuickItem *k : itemsNamed(w->contentItem(), "projectDockerSwitch")) if (k->isVisible()) sw = k;
    QVERIFY(sw && sw->property("checked").toBool());
    QTest::qWait(500); // (the dialog's entrance)
    QTest::mouseClick(w, Qt::LeftButton, {}, sw->mapToScene({sw->width() / 2, sw->height() / 2}).toPoint());
    QTRY_COMPARE_WITH_TIMEOUT(get("/projects/" + pid).value("project").toMap().value("docker").toString(), QString("off"), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!sw->property("checked").toBool(), 10000);
    QTest::mouseClick(w, Qt::LeftButton, {}, sw->mapToScene({sw->width() / 2, sw->height() / 2}).toPoint());
    QTRY_COMPARE_WITH_TIMEOUT(get("/projects/" + pid).value("project").toMap().value("docker").toString(), QString("on"), 10000);
    // set here: not the default any more; Use the default goes back to it
    QVERIFY(!get("/projects/" + pid).value("project").toMap().value("docker_default").toBool());
    QTRY_VERIFY2(!textsIn(w->contentItem()).contains("On (default)"), "set: not the default");
    QQuickItem *def = nullptr;
    QTRY_VERIFY([&] { for (QQuickItem *k : itemsNamed(w->contentItem(), "projectDockerDefault")) if (k->isVisible()) { def = k; return true; } return false; }());
    QTest::mouseClick(w, Qt::LeftButton, {}, def->mapToScene({def->width() / 2, def->height() / 2}).toPoint());
    QTRY_VERIFY_WITH_TIMEOUT(get("/projects/" + pid).value("project").toMap().value("docker_default").toBool(), 10000);
    QTRY_VERIFY2(textsIn(w->contentItem()).contains("On (default)"), "the default again");
    QMetaObject::invokeMethod(w->findChild<QObject *>("projectDlg"), "close");

    // the machine's notice: Open → its Resources; Check again
    QTRY_VERIFY_WITH_TIMEOUT(std::any_of(b.inbox().cbegin(), b.inbox().cend(), [](const QVariant &v) { return v.toMap().value("kind") == "resource"; }), 10000);
    QString nid;
    for (const QVariant &v : b.inbox()) if (v.toMap().value("kind") == "resource") nid = v.toMap().value("id").toString();
    QObject *inbox = w->findChild<QObject *>("inbox");
    QMetaObject::invokeMethod(inbox, "openAt", Q_ARG(QVariant, nid));
    QQuickItem *open = nullptr;
    QTRY_VERIFY([&] { for (QQuickItem *o : itemsNamed(w->contentItem(), "inboxResourceOpen")) if (o->isVisible()) { open = o; return true; } return false; }());
    QTRY_VERIFY(open->mapToScene({0, 0}).y() > 0 && open->mapToScene({0, open->height()}).y() < 860);
    mw.shot(w, "e2e-notice");
    QTest::mouseClick(w, Qt::LeftButton, {}, open->mapToScene({open->width() / 2, open->height() / 2}).toPoint());
    QTRY_VERIFY_WITH_TIMEOUT(!visibleTexts("machineCanRun").isEmpty(), 10000);
    QVERIFY2(visibleTexts("machineCanRun").value(0).startsWith("Docker can't run here: "), qPrintable(visibleTexts("machineCanRun").join("|")));
    QCOMPARE(visibleTexts("machineResourcesHead"), QStringList{"Nothing running"});
    mw.shot(w, "e2e-machine-resources");
    QQuickItem *again = nullptr;
    for (QQuickItem *k : itemsNamed(w->contentItem(), "machineCheckAgain")) if (k->isVisible()) again = k;
    QVERIFY(again);
    QTest::mouseClick(w, Qt::LeftButton, {}, again->mapToScene({again->width() / 2, again->height() / 2}).toPoint());
    QTRY_VERIFY_WITH_TIMEOUT(!again->property("busy").toBool(), 10000);

    // Dismiss: the notice goes, and nothing is sent to a chat
    QMetaObject::invokeMethod(inbox, "openAt", Q_ARG(QVariant, nid));
    QQuickItem *dismiss = nullptr;
    QTRY_VERIFY([&] { for (QQuickItem *o : itemsNamed(w->contentItem(), "inboxResourceDismiss")) if (o->isVisible()) { dismiss = o; return true; } return false; }());
    QMetaObject::invokeMethod(dismiss, "clicked");
    QTRY_VERIFY_WITH_TIMEOUT(std::none_of(b.inbox().cbegin(), b.inbox().cend(), [&](const QVariant &v) { return v.toMap().value("id") == nid; }), 10000);
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// End to end against a real server whose machine runs Docker for agents (skipped unless
// SB_E2E_SERVER and SB_E2E_PROJECT are set and one of its machines can run it; the project's
// repo `app` has svc/compose.yaml publishing 8080, and its model runs a message
// "RUN: <command>" as its bash command). Everything after the start arrives by the server's
// events: the test never reloads the app's resources. With SB_SHOTS, a screenshot of each step.
// It takes minutes (two VM image builds): run it with QTEST_FUNCTION_TIMEOUT=3600000.
void SwitchboardTests::resourcesOnARealDocker() {
    const QString server = qEnvironmentVariable("SB_E2E_SERVER"), pid = qEnvironmentVariable("SB_E2E_PROJECT");
    if (server.isEmpty() || pid.isEmpty())
        QSKIP("set SB_E2E_SERVER and SB_E2E_PROJECT to run it against a server that runs Docker for agents");
    QNetworkAccessManager nam;
    auto send = [&](const QByteArray &method, const QString &path, const QByteArray &body = {}) {
        QNetworkRequest rq(QUrl(server + "/api/v1" + path));
        rq.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        QNetworkReply *reply = nam.sendCustomRequest(rq, method, body);
        QTest::qWaitFor([&] { return reply->isFinished(); }, 30000);
        const QVariant out = QJsonDocument::fromJson(reply->readAll()).toVariant();
        reply->deleteLater();
        return out;
    };
    QString mid; // (the machine that runs it)
    for (const QVariant &m : send("GET", "/machines").toList()) {
        const QString tier = m.toMap().value("capability").toMap().value("docker").toMap().value("tier").toString();
        if (tier == "vm" && m.toMap().value("online", true).toBool()) { mid = m.toMap().value("id").toString(); break; }
    }
    if (mid.isEmpty())
        QSKIP("no machine of this server runs Docker for agents in a VM (resourcesReachAServer covers one that can't)");
    auto image = [&] { // the VM image on that machine, as the server says
        for (const QVariant &s : send("GET", "/resources").toMap().value("shared").toList())
            if (s.toMap().value("kind") == "docker-image" && s.toMap().value("machine_id") == mid) return s.toMap();
        return QVariantMap{};
    };
    auto mine = [&](const QString &tid) {
        for (const QVariant &r : send("GET", "/resources").toMap().value("resources").toList())
            if (r.toMap().value("thread_id") == tid) return r.toMap();
        return QVariantMap{};
    };
    send("PATCH", "/projects/" + pid, R"({"docker":""})");

    MainWindowHarness mw(server);
    QVERIFY(mw.ready);
    Backend &b = mw.backend;
    b.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(b.connected(), 15000);
    b.selectProject(pid);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    b.loadMachines();
    QTRY_VERIFY_WITH_TIMEOUT(b.resourcesSupported(), 10000);
    auto shown = [&](const char *name, const QString &with = {}) -> QQuickItem * {
        for (QQuickItem *i : itemsNamed(w->contentItem(), name))
            if (i->isVisible() && (with.isEmpty() || textsIn(i).contains(with) || i->property("text").toString().contains(with))) return i;
        return nullptr;
    };
    auto texts = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(w->contentItem(), name))
            if (t->isVisible()) out << t->property("text").toString();
        return out.join(" | ");
    };
    auto click = [&](QQuickItem *i) { QTest::mouseClick(w, Qt::LeftButton, {}, i->mapToScene({i->width() / 2, i->height() / 2}).toPoint()); };
    auto clickAgain = [&](QQuickItem *i) { // (asks once more; a double click is ignored)
        QPointer<QQuickItem> p(i);
        const QByteArray name = i->objectName().toUtf8();
        click(i);
        QTest::qWait(700);
        if (!p) p = shown(name.constData()); // (rebuilt meanwhile: it would ask again)
        if (p) click(p);
    };
    auto openPane = [&] {
        QObject *settings = w->findChild<QObject *>("settings");
        QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 10));
        QTRY_VERIFY_WITH_TIMEOUT(shown("setupState"), 10000);
        QQuickItem *more = shown("setupExpand");
        if (more && more->property("icon").toString() == "chevron-down") click(more);
        QTRY_VERIFY_WITH_TIMEOUT(shown("setupItem"), 10000);
    };
    auto closePane = [&] {
        QMetaObject::invokeMethod(w->findChild<QObject *>("settings"), "close");
        QTRY_VERIFY(!shown("setupState"));
    };

    // 0. the machine as it reads now: its Docker in Usage's Host, its notices with their command
    // and How to fix, its Storage
    b.openMachine(mid, "usage");
    QObject *sheet = w->findChild<QObject *>("machineSheet");
    QVERIFY(sheet);
    QTRY_VERIFY2_WITH_TIMEOUT(textsIn(w->contentItem()).contains("Docker "), qPrintable(textsIn(w->contentItem())), 30000);
    const QVariantList notices = [&] { for (const QVariant &m : send("GET", "/machines").toList()) if (m.toMap().value("id") == mid) return m.toMap().value("docker").toMap().value("notices").toList(); return QVariantList{}; }();
    if (!notices.isEmpty()) {
        QTRY_VERIFY2_WITH_TIMEOUT(texts("machineDockerNotice").contains(notices[0].toMap().value("text").toString()), qPrintable(texts("machineDockerNotice")), 15000);
        if (!notices[0].toMap().value("command").toString().isEmpty())
            QTRY_VERIFY2_WITH_TIMEOUT((openFixes(), texts("fixCommand")).contains(notices[0].toMap().value("command").toString()), qPrintable(texts("fixCommand")), 15000);
    }
    mw.shot(w, "real-00-machine-usage");
    QMetaObject::invokeMethod(sheet, "pick", Q_ARG(QVariant, "storage"));
    QTRY_VERIFY_WITH_TIMEOUT(shown("storageResources"), 180000);
    mw.shot(w, "real-00-machine-storage");
    QMetaObject::invokeMethod(sheet, "close");
    QTest::qWait(400);

    // 1. Settings → Docker & devices: the machine's VM image with its real size; Remove it
    // (so the chat below starts Docker for the first time there)
    if (image().value("state") == "preparing")
        QTRY_VERIFY_WITH_TIMEOUT(image().value("state") != "preparing", 900000); // (a build under way: let it end)
    openPane();
    mw.shot(w, "real-01-settings-items");
    if (image().value("state") == "ready") {
        QVERIFY2(texts("setupState").startsWith("Ready · "), qPrintable(texts("setupState")));
        QQuickItem *remove = shown("setupRemove", "Remove");
        QVERIFY2(remove, qPrintable(texts("setupItem")));
        clickAgain(remove);
        QTRY_VERIFY_WITH_TIMEOUT(image().value("state") != "ready", 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!shown("setupRemove", "Remove"), 15000); // (by the server's event)
        mw.shot(w, "real-02-settings-image-removed");
    }
    closePane();

    // 2. the project's section: Prepare now builds it, with the server's progress
    b.openProjectSettings(pid, "resources");
    QQuickItem *prep = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((prep = shown("prepareNow")) && prep->isEnabled(), 10000);
    QTest::qWait(500); // (the dialog's entrance)
    click(prep);
    QTRY_VERIFY_WITH_TIMEOUT(texts("readinessLine").startsWith("Docker: Building") || texts("readinessLine").startsWith("Docker couldn't"), 60000);
    QTRY_VERIFY_WITH_TIMEOUT(texts("readinessLine").contains("steps done") || texts("readinessLine").startsWith("Docker couldn't"), 300000);
    mw.shot(w, "real-03-project-prepare-progress");
    QTRY_VERIFY_WITH_TIMEOUT(texts("readinessLine").startsWith("Docker ready · VM image ") || texts("readinessLine").startsWith("Docker couldn't"), 900000);
    if (texts("readinessLine").startsWith("Docker couldn't")) { // (the server's build failed: what the app says, then stop here)
        mw.shot(w, "real-03-project-prepare-failed");
        openPane();
        mw.shot(w, "real-03-settings-failed");
        QFAIL(qPrintable("the server couldn't build the VM image: " + texts("setupState")));
    }
    QCOMPARE(image().value("state").toString(), QString("ready"));
    mw.shot(w, "real-04-project-prepared");
    QMetaObject::invokeMethod(w->findChild<QObject *>("projectDlg"), "close");
    QTest::qWait(400);

    // ...removed again, for the chat's first use
    openPane();
    clickAgain(shown("setupRemove", "Remove"));
    QTRY_VERIFY_WITH_TIMEOUT(image().value("state") != "ready", 60000);
    closePane();

    // 3. a chat runs compose: the first-use card with the real steps and their times
    const QString title = "desktop-e2e " + QDateTime::currentDateTime().toString("HH:mm:ss");
    const QVariantMap made = send("POST", "/projects/" + pid + "/threads",
                                  QJsonDocument(QJsonObject{{"kind", "chat"}, {"title", title},
                                                            {"text", "RUN: cd /work/app/svc && docker compose up -d && curl -s localhost:8080 | head -c 200"}}).toJson()).toMap();
    const QString tid = made.value("id").toString().isEmpty() ? made.value("thread").toMap().value("id").toString() : made.value("id").toString();
    QVERIFY2(!tid.isEmpty(), qPrintable(QJsonDocument::fromVariant(made).toJson()));
    auto gone = qScopeGuard([&] { send("DELETE", "/threads/" + tid); }); // (its Docker too, whatever happens below)
    QTRY_VERIFY_WITH_TIMEOUT(b.m_threads.contains(tid), 15000);
    b.selectThread(tid);
    QTRY_COMPARE_WITH_TIMEOUT(b.threadId(), tid, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(shown("resourceCard"), 180000);
    QTRY_VERIFY_WITH_TIMEOUT(itemsNamed(w->contentItem(), "resourceCardStep").size() == 2, 30000); // (the image, then the start)
    mw.shot(w, "real-05-card-first-use"); // (a cached rebuild takes seconds: the image may be done already)
    QTRY_VERIFY_WITH_TIMEOUT(texts("resourceCardTitle").startsWith("Docker ready on "), 900000);
    QVERIFY2(texts("resourceCardTime").contains(":") || texts("resourceCardTime").contains("s"), qPrintable(texts("resourceCardTime")));
    mw.shot(w, "real-06-card-ready");

    // 4. running: the chip, and its list's row (state, memory, disk, the port)
    QTRY_VERIFY_WITH_TIMEOUT(mine(tid).value("state") == "running", 60000);
    QTRY_VERIFY_WITH_TIMEOUT(mine(tid).value("detail").toMap().value("ports").toList().size() > 0, 300000);
    QQuickItem *chip = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((chip = shown("resourcesChip")), 30000);
    QTRY_VERIFY_WITH_TIMEOUT(!shown("resourceCard"), 30000); // (gone a little after it's ready)
    mw.shot(w, "real-07-chip");
    click(chip);
    QTRY_VERIFY_WITH_TIMEOUT(shown("resourceRow"), 10000);
    QTRY_VERIFY2_WITH_TIMEOUT(texts("resourceHolds").contains("8080"), qPrintable(texts("resourceHolds") + " / " + texts("resourceState")), 120000);
    QTRY_VERIFY2_WITH_TIMEOUT(texts("resourceHolds").contains("GB") || texts("resourceHolds").contains("MB"), qPrintable(texts("resourceHolds")), 120000);
    QVERIFY2(texts("resourceState").startsWith("Running"), qPrintable(texts("resourceState")));
    QVERIFY2(texts("resourceDisk").startsWith("Disk "), qPrintable(texts("resourceDisk")));
    mw.shot(w, "real-08-list-running");
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!shown("resourceRow"));

    // 5. the dashboard's machine line (the coordinator's Overview lists its own tree's Docker, which
    // a plain chat isn't part of: resourcesInTheWindow covers it)
    w->setProperty("view", "dashboard");
    QTRY_VERIFY2_WITH_TIMEOUT(textsIn(w->contentItem()).contains("Docker · "), qPrintable(textsIn(w->contentItem())), 15000);
    mw.shot(w, "real-10-dashboard");
    w->setProperty("view", "chat");

    // 6. the machine: its Resources tab, its Storage's section, its Usage (notices and Host)
    b.openMachine(mid, "resources");
    QTRY_VERIFY_WITH_TIMEOUT(shown("machineResources"), 10000);
    QTRY_VERIFY2_WITH_TIMEOUT(textsIn(shown("machineResources")).contains(title), qPrintable(textsIn(shown("machineResources"))), 15000);
    mw.shot(w, "real-11-machine-resources");
    QMetaObject::invokeMethod(sheet, "pick", Q_ARG(QVariant, "storage"));
    QTRY_VERIFY_WITH_TIMEOUT(shown("storageResources"), 180000);
    mw.shot(w, "real-12-machine-storage");
    QMetaObject::invokeMethod(sheet, "pick", Q_ARG(QVariant, "usage"));
    QTRY_VERIFY_WITH_TIMEOUT(textsIn(w->contentItem()).contains("Docker 29") || textsIn(w->contentItem()).contains("Docker CE"), 30000);
    mw.shot(w, "real-13-machine-usage");
    QMetaObject::invokeMethod(sheet, "close");
    QMetaObject::invokeMethod(w->findChild<QObject *>("settings"), "close"); // (the machine opens over Settings → Machines)
    QTest::qWait(400);

    // 7. Stop (asks once more): stopped with its disk kept; Free disk: gone
    b.selectThread(tid);
    QTRY_VERIFY_WITH_TIMEOUT((chip = shown("resourcesChip")), 10000);
    QTest::qWait(300);
    click(chip);
    QQuickItem *stop = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((stop = shown("resourceStop")), 10000);
    clickAgain(stop);
    QTRY_VERIFY_WITH_TIMEOUT(mine(tid).value("state") == "stopped", 60000);
    QTRY_VERIFY2_WITH_TIMEOUT(texts("resourceState").startsWith("Stopped"), qPrintable(texts("resourceState")), 15000);
    QTRY_VERIFY2_WITH_TIMEOUT(texts("resourceStops").contains("you stopped it") && texts("resourceStops").contains("Disk kept: "),
                              qPrintable(texts("resourceStops")), 15000);
    QQuickItem *fr = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((fr = shown("resourceFree")), 10000);
    mw.shot(w, "real-14-list-stopped");
    clickAgain(fr);
    QTRY_VERIFY_WITH_TIMEOUT(mine(tid).isEmpty(), 60000);
    QTRY_VERIFY_WITH_TIMEOUT(!shown("resourceRow"), 15000);
    mw.shot(w, "real-15-list-freed");
    QTest::keyClick(w, Qt::Key_Escape);

    // 8. Settings again: the VM image (and the image cache) with their real sizes
    openPane();
    QTRY_VERIFY2_WITH_TIMEOUT(texts("setupState").startsWith("Ready · "), qPrintable(texts("setupState")), 15000);
    mw.shot(w, "real-16-settings-after");
    closePane();

    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Machine rows say what agents run there ("1 Docker · 2.1 GB"); the line opens that
// machine's Resources. A machine's notice is notified in its own words.
void SwitchboardTests::resourcesMachineRowsAndNotice() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    HostSetup hostSetup;
    QVariantList machines;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && (r.path == "/machines/m1/resources" || r.path == "/resources" || r.path.endsWith("/resources"))) {
            out = QJsonDocument(QJsonObject{{"resources", QJsonArray{resource("th", "running", now)}}, {"shared", QJsonArray{}}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path == "/machines") { out = QJsonDocument::fromVariant(machines).toJson(); return true; }
        out = "{}";
        return true;
    };
    QmlHarness h(900, 600, host.url());
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    const QStringList notices{"Docker 26.1.5 is the distribution's (docker.io), older than Docker CE: Set up again installs Docker CE",
                              "Docker's live-restore is off: chats stop whenever Docker restarts or updates. Set up again turns it on"};
    machines = {QVariantMap{{"id", "m1"}, {"name", "gmktec"}, {"online", true}, {"state", "active"}, {"running", 1}, {"capacity", 4},
                                        {"info", QVariantMap{{"cpus", 16}, {"memory_mb", 32768}}}, {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}}},
                                        {"docker", QVariantMap{{"version", "26.1.5"}, {"source", "distro"}, {"package", "docker.io"}, {"live_restore", false},
                                                               {"notices", QVariantList{QVariantMap{{"text", notices[0]}, {"command", "sudo /usr/local/bin/swbctl docker-config update"}, {"docs", "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/add-machines.md#docker-docker-ce-kept-up-to-date-with-live-restore"}},
                                                                                        QVariantMap{{"text", notices[1]}}}}}}},
                            QVariantMap{{"id", "m2"}, {"name", "pi"}, {"online", true}, {"state", "active"}, {"running", 0}, {"capacity", 2},
                                        {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "none"}}}}}}};
    h.backend.m_machines = machines;
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Fix checkout flow"}, {"status", "running"}});
    h.backend.setEngine(h.view.engine());
    h.backend.handleEvent(resourceEv(resource("th", "running", now)));
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                    " Material.background: Ui.raised; Material.foreground: Ui.strong; MachinesPane { objectName: \"pane\"; x: 32; width: parent.width - 64 } }"),
             qPrintable(h.warnings.join("\n")));
    QList<QQuickItem *> lines;
    QTRY_VERIFY([&] { lines.clear(); for (QQuickItem *l : itemsNamed(h.view.contentItem(), "machineResLine")) if (l->isVisible()) lines << l; return lines.size() == 1; }());
    QVERIFY2(h.texts().contains("1 Docker · 2.1 GB"), qPrintable(h.texts()));
    // its Docker's notices, each a line under it (the server's words: Set up again fixes them)
    QStringList shownNotices;
    QTRY_VERIFY([&] { shownNotices.clear(); for (QQuickItem *t : itemsNamed(h.view.contentItem(), "machineDockerNotice")) if (t->isVisible()) shownNotices << t->property("text").toString(); return shownNotices == notices; }());
    // (the first with its command to copy and How to fix, the second with neither)
    auto shownTexts = [&](const char *name) { QStringList out; for (QQuickItem *t : itemsNamed(h.view.contentItem(), name)) if (t->isVisible()) out << t->property("text").toString(); return out; };
    openFixes();
    QCOMPARE(shownTexts("fixCommand"), QStringList{"sudo /usr/local/bin/swbctl docker-config update"});
    // the line follows the store once it knows the machine's resources: stopped, the machine's
    // totals (as of its last reading) don't bring "1 running" back; a machine the store knows
    // nothing of reads its totals
    QCOMPARE(h.eval(h.view.rootObject(), "Res.machineLine({id: 'm9', resources: {running: 1, memory_used: 1073741824}})").toString(), QString("1 running · 1.0 GB"));
    h.backend.handleEvent(resourceEv(resource("th", "stopped", now)));
    QTRY_COMPARE(h.eval(h.view.rootObject(), "Res.machineLine({id: 'm1', resources: {running: 1, memory_used: 1073741824}})").toString(), QString());
    h.backend.handleEvent(resourceEv(resource("th", "running", now)));
    QTRY_VERIFY(h.texts().contains("1 Docker · 2.1 GB"));
    QCOMPARE(shownTexts("fixDocs").size(), 1);
    QVERIFY2(h.texts().contains("Run this on that machine:"), qPrintable(h.texts()));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.dockerNotices({notices: ['an older server said it plainly']})[0].text").toString(), QString("an older server said it plainly"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.dockerHostLine(backend.machines[0].docker)").toString(),
             QString("Docker 26.1.5 · the distribution's (docker.io) · live-restore off"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.dockerHostLine({version: '29.10.2', source: 'other', rootless: true})").toString(), QString("Docker 29.10.2 · its own install · rootless"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.dockerHostLine(undefined)").toString(), QString());
    h.shot("resources-machine-rows");
    QTest::qWait(300); // (the pane's own read of the machines has landed: the rows are made again)
    QQuickItem *text = nullptr;
    QTRY_VERIFY([&] { for (QQuickItem *t : itemsNamed(h.view.contentItem(), "machineResText")) if (t->isVisible()) { text = t; return true; } return false; }());
    h.click(text);
    QTRY_VERIFY([&] { for (QQuickItem *t : itemsNamed(h.view.contentItem(), "machineResourcesHead")) if (t->isVisible() && t->property("text").toString() == "1 Docker") return true; return false; }());
    // its Usage: the same notices (the machines list's reading: its usage has none)
    QObject *sheet = nullptr;
    for (QObject *o : h.view.rootObject()->findChildren<QObject *>("machineSheet")) sheet = o;
    QVERIFY(sheet);
    QMetaObject::invokeMethod(sheet, "pick", Q_ARG(QVariant, "usage"));
    QTRY_VERIFY([&] { QStringList got; for (QQuickItem *t : itemsNamed(h.view.contentItem(), "machineDockerNotice")) if (t->isVisible()) got << t->property("text").toString(); return got.size() == 4; }()); // (the row's two, and the sheet's)
    QVERIFY2(!h.texts().contains("undefined") && !h.texts().contains("nan min"), qPrintable(h.texts())); // (a reading without its kernel or uptime: those rows left out)
    h.shot("resources-machine-docker-notices");

    const QVariantMap item{{"id", "ib1"}, {"kind", "resource"}, {"project_id", ""}, {"thread_id", ""},
                           {"body", R"({"action":"resource_notice","machine_id":"m2","kind":"docker","cause":"capability","title":"Docker for agents can't run on pi","text":"qemu isn't installed"})"}};
    const Note n = Notifier::describe(item, QString(), QString());
    QCOMPARE(n.summary, QString("Docker for agents can't run on pi"));
    QCOMPARE(n.body, QString("qemu isn't installed"));
}

void SwitchboardTests::resourcesChipAndList() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QJsonArray listed{resource("th", "stopped", now)};
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/machines") {
            out = QJsonDocument(QJsonArray{QJsonObject{{"id", "m1"}, {"name", "gmktec"}, {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}}}}}}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path == "/resources") { out = QJsonDocument(QJsonObject{{"resources", listed}, {"shared", QJsonArray{}}}).toJson(); return true; }
        if (r.method == "GET" && r.path.startsWith("/threads/") && r.path.endsWith("/resources")) {
            QJsonArray mine;
            for (const auto &v : listed)
                if (r.path == "/threads/" + v.toObject()["thread_id"].toString() + "/resources" || r.query == "tree=1")
                    mine.append(v);
            out = QJsonDocument(QJsonObject{{"resources", mine}}).toJson();
            return true;
        }
        if (r.method == "POST" || r.method == "DELETE") { out = R"({"ok":true})"; return true; }
        return false;
    };
    QmlHarness h(720, 640, host.url());
    h.backend.m_threads.insert("co", QVariantMap{{"id", "co"}, {"project_id", "pj"}, {"title", "Portal"}, {"kind", "orchestrator"}, {"status", "idle"}});
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"parent_id", "co"}, {"title", "Fix checkout flow"}, {"status", "idle"}});
    h.backend.m_threads.insert("t2", QVariantMap{{"id", "t2"}, {"project_id", "pj"}, {"parent_id", "co"}, {"title", "Migrate CI"}, {"status", "idle"}});
    h.backend.m_threadId = "th";
    h.backend.setEngine(h.view.engine());
    QVERIFY(h.load("import QtQuick\nimport Switchboard\nRectangle { width: 720; height: 640; color: Ui.bg;"
                   " property bool tight: false; property bool tree: false;"
                   " ResourceChip { anchors.right: parent.right; anchors.rightMargin: 20; y: 20; tight: parent.tight; tree: parent.tree } }"));
    auto *chip = qobject_cast<QQuickItem *>(h.find("resourcesChip"));
    QVERIFY(chip);
    QVERIFY(!chip->isVisible()); // (no capability seen yet: nothing)
    h.backend.loadMachines();
    QTRY_COMPARE(h.backend.resources().size(), 1);
    QVERIFY(!chip->isVisible()); // only a stopped one: no chip

    auto set = [&](const QJsonObject &r) {
        for (int i = 0; i < listed.size(); ++i)
            if (listed[i].toObject()["id"] == r["id"]) { listed[i] = r; h.backend.handleEvent(resourceEv(r)); return; }
        listed.append(r);
        h.backend.handleEvent(resourceEv(r));
    };
    set(resource("th", "preparing", now));
    QTRY_VERIFY(chip->isVisible());
    QCOMPARE(chip->property("text").toString(), QString("Getting ready"));
    QCOMPARE(chip->property("icon").toString(), QString("loader"));
    QCOMPARE(chip->property("icon2").toString(), QString("container"));
    QVERIFY(chip->property("turning").toBool());
    QCOMPARE(chip->property("tint").value<QColor>(), h.eval(chip, "Ui.accent").value<QColor>());
    h.shot("resources-chip-preparing");
    const qreal widest = chip->property("widestWidth").toReal();

    set(resource("th", "running", now));
    QTRY_COMPARE(chip->property("text").toString(), QString("Docker"));
    QCOMPARE(chip->property("icon").toString(), QString("container"));
    QCOMPARE(chip->property("icon2").toString(), QString());
    QVERIFY(!chip->property("turning").toBool());
    QCOMPARE(chip->property("widestWidth").toReal(), widest); // (the header's measure doesn't follow the state)
    QVERIFY(widest >= chip->implicitWidth());
    QCOMPARE(chip->property("tip").toString(), QString("1 running · 2.1 GB memory"));
    h.view.rootObject()->setProperty("tight", true);
    QTRY_COMPARE(chip->property("text").toString(), QString());
    QVERIFY(chip->isVisible()); // (it never leaves the bar while something runs)
    h.view.rootObject()->setProperty("tight", false);
    h.shot("resources-chip-running");

    // the list: its rows' lines
    h.click(chip);
    auto *list = h.find("resourcesList");
    QVERIFY(list);
    QTRY_VERIFY(list->property("visible").toBool());
    auto lines = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(h.view.contentItem(), name))
            if (t->isVisible())
                out << t->property("text").toString();
        return out;
    };
    QCOMPARE(lines("resourceTitle"), QStringList{"Docker"});
    QVERIFY2(lines("resourceState").value(0).startsWith("Running · 12:4"), qPrintable(lines("resourceState").join("|")));
    QCOMPARE(lines("resourceHolds"), QStringList{"3 containers · 2.1 of 12 GB · 6 CPUs"});
    QCOMPARE(lines("resourceDisk"), QStringList{"Disk 1.4 GB"});
    QCOMPARE(lines("resourceStops"), QStringList{"Stops after 10 min without Docker use, or with its chat"});
    QCOMPARE(lines("resourcesTotals"), QStringList{"2.1 GB · 1.4 GB disk"});
    h.shot("resources-list-running");

    // the countdown under 10 minutes
    QJsonObject soon = resource("th", "running", now);
    QJsonObject stops = soon["stops"].toObject();
    stops["at"] = now + (6 * 60 + 12) * 1000;
    soon["stops"] = stops;
    set(soon);
    QTRY_VERIFY2(lines("resourceStops").value(0).startsWith("Stops in 6:1"), qPrintable(lines("resourceStops").join("|")));
    QVERIFY(lines("resourceStops").value(0).endsWith(" without Docker use, or with its chat"));

    // Stop asks once more, then stops
    auto *stop = itemsNamed(h.view.contentItem(), "resourceStop").value(0);
    QVERIFY(stop && stop->isVisible());
    QVERIFY(!itemsNamed(h.view.contentItem(), "resourceFree").value(0)->isVisible()); // (running: no Free disk)
    h.click(stop);
    QTRY_COMPARE(stop->property("text").toString(), QString("Stop? Its containers stop"));
    QCOMPARE(host.count("POST", "/threads/th/resources/docker/stop"), 0);
    // (its reading every 10 s, as a running one gets: the row is updated in place, still asking)
    QJsonObject later = soon;
    later["memory"] = QJsonObject{{"used", 2.5e9}, {"limit", 12884901888.0}};
    set(later);
    QTRY_VERIFY2(lines("resourceHolds").value(0).contains("2.3 of 12 GB"), qPrintable(lines("resourceHolds").join("|")));
    QCOMPARE(itemsNamed(h.view.contentItem(), "resourceStop").value(0), stop);
    QCOMPARE(stop->property("text").toString(), QString("Stop? Its containers stop"));
    QTest::qWait(550);
    h.click(stop);
    QTRY_COMPARE(host.count("POST", "/threads/th/resources/docker/stop"), 1);
    // (the server took it: the button waits for the row's next state, so it isn't asked again in between)
    QTest::qWait(300);
    QVERIFY(!stop->isEnabled());

    // stopped: the reason, the kept disk, and Free disk asking once more
    QJsonObject stopped = resource("th", "stopped", now);
    stopped["by"] = "user";
    stopped["reason"] = "you stopped it";
    set(stopped);
    QTRY_VERIFY(!chip->isVisible()); // (stopped only: the chip goes, the list stays open)
    QTRY_COMPARE(lines("resourceStops"), QStringList{"Stopped 14 min ago: you stopped it. Disk kept: 1.4 GB"});
    auto *free = itemsNamed(h.view.contentItem(), "resourceFree").value(0);
    QVERIFY(free && free->isVisible());
    h.click(free);
    QTRY_COMPARE(free->property("text").toString(), QString("Free 1.4 GB? Images download again"));
    QTest::qWait(550);
    h.click(free);
    QTRY_COMPARE(host.count("DELETE", "/threads/th/resources/docker/disk"), 1);
    h.backend.handleEvent({{"type", "resource_gone"}, {"thread_id", "th"}, {"payload", QVariantMap{{"id", "th/docker"}, {"kind", "docker"}, {"thread_id", "th"}, {"machine_id", "m1"}}}});
    listed = {};
    QTRY_VERIFY(!list->property("visible").toBool()); // (nothing left: the list closes)

    // failed: the alert, yellow; Set up again only when the machine is the cause
    set(resource("th", "failed", now));
    QTRY_VERIFY(chip->isVisible());
    QCOMPARE(chip->property("icon").toString(), QString("triangle-alert"));
    QCOMPARE(chip->property("tint").value<QColor>(), h.eval(chip, "Ui.warn").value<QColor>());
    QCOMPARE(chip->property("tip").toString(), QString("1 couldn't start"));
    h.click(chip);
    QTRY_VERIFY(list->property("visible").toBool());
    QTRY_COMPARE(lines("resourceStops"), QStringList{"The VM image couldn't be built: no space left on device"});
    QCOMPARE(lines("resourceState"), QStringList{"Couldn't start"});
    QVERIFY(!itemsNamed(h.view.contentItem(), "resourceSetup").value(0)->isVisible());
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "docker-image"}, {"kind", "docker-image"}, {"machine_id", "m1"}, {"state", "failed"}, {"reason", "no space left"}, {"disk", 0}}}});
    QTRY_VERIFY(itemsNamed(h.view.contentItem(), "resourceSetup").value(0)->isVisible());
    h.shot("resources-list-failed");
    h.click(itemsNamed(h.view.contentItem(), "resourceSetup").value(0));
    QTRY_COMPARE(host.count("POST", "/machines/m1/resources/setup"), 1);
    list->setProperty("visible", false);
    QTRY_VERIFY(!list->property("visible").toBool()); // (its exit done: the chip opens it again)
    QTest::qWait(300);

    // preparing: Stop too (a start still preparing ends at once)
    set(resource("th", "preparing", now));
    h.click(chip);
    QTRY_VERIFY(list->property("visible").toBool());
    QQuickItem *prepStop = nullptr;
    QTRY_VERIFY([&] { for (QQuickItem *b : itemsNamed(h.view.contentItem(), "resourceStop")) if (b->isVisible()) { prepStop = b; return true; } return false; }());
    h.click(prepStop);
    QTRY_COMPARE(prepStop->property("text").toString(), QString("Stop? It won't start"));
    QTest::qWait(550);
    h.click(prepStop);
    QTRY_COMPARE(host.count("POST", "/threads/th/resources/docker/stop"), 2);
    // Watch opens the screen beside the chat: the list goes, not left over it
    h.backend.watchScreen("th", "browser");
    QTRY_VERIFY(!list->property("visible").toBool());

    // the coordinator's: its tree's count, grouped by agent, Stop all
    listed = {};
    h.backend.handleEvent({{"type", "resource_gone"}, {"thread_id", "th"}, {"payload", QVariantMap{{"id", "th/docker"}}}});
    set(resource("th", "running", now));
    set(resource("t2", "running", now));
    h.backend.m_threadId = "co";
    emit h.backend.threadSelected();
    h.view.rootObject()->setProperty("tree", true);
    QTRY_COMPARE(chip->property("text").toString(), QString("2"));
    QTRY_VERIFY2(chip->property("tip").toString().startsWith("2 running · "), qPrintable(chip->property("tip").toString()));
    h.click(chip);
    QTRY_VERIFY(list->property("visible").toBool());
    QCOMPARE(lines("resourcesGroup"), (QStringList{"Fix checkout flow", "Migrate CI"}));
    h.shot("resources-list-coordinator");
    auto *all = itemsNamed(h.view.contentItem(), "resourcesStopAll").value(0);
    QVERIFY(all && all->isVisible());
    h.click(all);
    QTRY_COMPARE(all->property("text").toString(), QString("Stop all 2?"));
    QTest::qWait(550);
    h.click(all);
    QTRY_COMPARE(host.count("POST", "/threads/th/resources/docker/stop"), 3);
    QTRY_COMPARE(host.count("POST", "/threads/t2/resources/docker/stop"), 1);
    // a group's title opens that agent's chat
    h.click(itemsNamed(h.view.contentItem(), "resourcesGroup").value(1));
    QTRY_COMPARE(h.backend.threadId(), QString("t2"));
    QVERIFY2(h.warnings.filter("Resource").isEmpty() && h.warnings.filter("Res.qml").isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The list's edges. A row that goes before its request answers (Free disk: the server's
// resource_gone comes first) leaves no error behind. Stop all's question follows what runs:
// asked for 1, another starts, it asks (and stops) 2; it leaves a machine's rows that stopped
// reporting (they have no actions).
void SwitchboardTests::resourcesListEdges() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/machines") {
            out = QJsonDocument(QJsonArray{QJsonObject{{"id", "m1"}, {"name", "gmktec"}, {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}}}}}}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path.endsWith("/resources")) { out = R"({"resources":[],"shared":[]})"; return true; }
        if (r.method == "POST" || r.method == "DELETE") { out = R"({"ok":true})"; return true; }
        return false;
    };
    QmlHarness h(720, 640, host.url());
    h.backend.m_threads.insert("co", QVariantMap{{"id", "co"}, {"project_id", "pj"}, {"title", "Portal"}, {"kind", "orchestrator"}, {"status", "idle"}});
    for (const char *id : {"th", "t2", "t3"})
        h.backend.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "pj"}, {"parent_id", "co"}, {"title", QString("Agent ") + id}, {"status", "idle"}});
    h.backend.m_threadId = "co";
    h.backend.setEngine(h.view.engine());
    QVERIFY(h.load("import QtQuick\nimport Switchboard\nRectangle { width: 720; height: 640; color: Ui.bg;"
                   " ResourceChip { anchors.right: parent.right; anchors.rightMargin: 20; y: 20; tree: true } }"));
    h.backend.loadMachines();
    QTRY_VERIFY(h.backend.resourcesSupported());
    QTRY_COMPARE(host.count("GET", "/resources"), 1);
    QTest::qWait(100);
    h.backend.handleEvent(resourceEv(resource("th", "stopped", now)));
    h.backend.handleEvent(resourceEv(resource("t2", "running", now)));
    QJsonObject silent = resource("t3", "running", now);
    silent["stale"] = true;
    h.backend.handleEvent(resourceEv(silent));
    auto *chip = qobject_cast<QQuickItem *>(h.find("resourcesChip"));
    QTRY_VERIFY(chip && chip->isVisible());
    h.click(chip);
    auto *list = h.find("resourcesList");
    QTRY_VERIFY(list && list->property("visible").toBool());
    auto shown = [&](const char *name) {
        QList<QQuickItem *> out;
        for (QQuickItem *t : itemsNamed(h.view.contentItem(), name))
            if (t->isVisible())
                out << t;
        return out;
    };

    // Free disk, answered late: the row goes with resource_gone first
    QTRY_COMPARE(shown("resourceFree").size(), 1);
    QQuickItem *free = shown("resourceFree").value(0);
    host.delayMs = 300;
    h.click(free);
    QTRY_COMPARE(free->property("text").toString(), QString("Free 1.4 GB? Images download again"));
    QTest::qWait(550);
    h.click(free);
    QTRY_COMPARE(host.count("DELETE", "/threads/th/resources/docker/disk"), 1);
    h.backend.handleEvent({{"type", "resource_gone"}, {"thread_id", "th"}, {"payload", QVariantMap{{"id", "th/docker"}, {"kind", "docker"}, {"thread_id", "th"}, {"machine_id", "m1"}}}});
    QTRY_COMPARE(shown("resourceRow").size(), 2);
    QTest::qWait(600); // (its answer, after the row went)
    host.delayMs = 0;
    QVERIFY2(h.warnings.filter("Resource").isEmpty(), qPrintable(h.warnings.join("\n")));

    // Stop all asks for what runs when it's clicked again
    auto *all = shown("resourcesStopAll").value(0);
    QVERIFY(all);
    h.click(all);
    QTRY_COMPARE(all->property("text").toString(), QString("Stop all 1?"));
    h.backend.handleEvent(resourceEv(resource("th", "running", now)));
    QTRY_COMPARE(all->property("text").toString(), QString("Stop all 2?"));
    QTest::qWait(550);
    h.click(all);
    for (const char *id : {"th", "t2"})
        QTRY_COMPARE(host.count("POST", QString("/threads/%1/resources/docker/stop").arg(id)), 1);
    QTRY_COMPARE(all->property("text").toString(), QString("Stop all"));
    QTest::qWait(100);
    QCOMPARE(host.count("POST", "/threads/t3/resources/docker/stop"), 0);
    QVERIFY2(h.warnings.filter("Resource").isEmpty() && h.warnings.filter("Res.qml").isEmpty(), qPrintable(h.warnings.join("\n")));
}
