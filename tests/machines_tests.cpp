#include "switchboard_tests.h"

// The Machines list shows the Tailscale a machine runs under its name (its agent reports
// it with every hello; the server reads its own for "This machine"). A machine without
// one — not on Tailscale, or it can't be read — shows nothing there.
void SwitchboardTests::machinesTailscaleVersion() {
    HostSetup hostSetup;
    QmlHarness h(940, 620);
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    h.backend.m_machines = {
        QVariantMap{{"id", "local"}, {"name", "This machine"}, {"online", true}, {"state", "active"}, {"running", 1}, {"capacity", 4}, {"labels", QVariantList{}},
                    {"info", QVariantMap{{"tailscale_version", "1.82.5"}}}},
        QVariantMap{{"id", "m_2"}, {"name", "gpu-box"}, {"online", true}, {"state", "active"}, {"running", 0}, {"capacity", 8}, {"labels", QVariantList{}},
                    {"info", QVariantMap{{"hostname", "gpu-box"}, {"cpus", 32}, {"memory_mb", 131072}, {"tailscale_version", "1.82.5"}}}},
        QVariantMap{{"id", "m_3"}, {"name", "file server"}, {"online", false}, {"state", "active"}, {"running", 0}, {"capacity", 2}, {"labels", QVariantList{}},
                    {"info", QVariantMap{{"hostname", "nas"}, {"cpus", 4}, {"memory_mb", 8192}}},
                    {"disk", QVariantMap{{"free", 3.4 * (1LL << 30)}, {"total", 950 * (1LL << 30)}, {"low", true}}}},
    };
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                    " Material.background: Ui.raised; Material.foreground: Ui.strong; MachinesPane { objectName: \"pane\"; anchors.fill: parent } }"),
             qPrintable(h.warnings.join("\n")));
    h.shot("machines-tailscale");
    int withVersion = 0;
    for (const QString &line : h.texts().split('\n'))
        if (line.contains("Tailscale 1.82.5"))
            withVersion++;
    QCOMPARE(withVersion, 2); // "This machine" and gpu-box; the third has no version and shows none
    QVERIFY(h.texts().contains("Control Plane")); // the local machine's row, whatever the server sent
    QVERIFY(!h.texts().contains("This machine"));
    QVERIFY(h.texts().contains("the server itself · Tailscale 1.82.5"));
    QVERIFY(h.texts().contains("32 CPUs · 128 GB · Tailscale 1.82.5")); // the name above says gpu-box: no repeat
    QVERIFY(!h.texts().contains("gpu-box · 32 CPUs"));
    QVERIFY(h.texts().contains("nas · 4 CPUs · 8 GB")); // a different name keeps its hostname
    QVERIFY(!h.texts().contains("4 CPUs · 8 GB · Tailscale"));
    QVERIFY(h.texts().contains("nas · 4 CPUs · 8 GB · low on disk: 3.4 GB free")); // its disk, from the last reading
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A machine that runs another build than the server's says what it runs and what happens next,
// with the server's reason whole when it can't update itself, or not yet.
void SwitchboardTests::machinesOutdated() {
    HostSetup hostSetup;
    QmlHarness h(940, 620);
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    auto machine = [](const char *id, const char *name, QVariantMap outdated) {
        QVariantMap m{{"id", id}, {"name", name}, {"online", false}, {"state", "active"}, {"running", 0}, {"capacity", 2}, {"labels", QVariantList{name}},
                      {"info", QVariantMap{{"hostname", name}, {"cpus", 6}, {"memory_mb", 14336}}}};
        if (!outdated.isEmpty()) m["outdated"] = outdated;
        return m;
    };
    const QString dev = "the server runs a development build (1.26.0-dev.4+g1a2b3c4), so there is no release for arm64 to download";
    const QString down = "the server couldn't download release 1.26.0 for arm64: downloading from github.com: no answer for 1m0s";
    h.backend.m_machines = {
        QVariantMap{{"id", "local"}, {"name", "This machine"}, {"online", true}, {"state", "active"}, {"running", 1}, {"capacity", 4}, {"labels", QVariantList{}},
                    {"info", QVariantMap{{"cpus", 16}, {"memory_mb", 65536}}}},
        machine("m_1", "macbook", {{"build", "1.25.0"}, {"arch", "arm64"}, {"self_update", true}}),
        machine("m_2", "mac-mini", {{"build", "1.25.0"}, {"arch", "arm64"}, {"self_update", true}, {"reason", down}}),
        machine("m_3", "mac-studio", {{"build", "1.25.0"}, {"arch", "arm64"}, {"self_update", false}, {"reason", dev}}),
        machine("m_4", "mac-lab", {{"build", "1.24.0"}, {"arch", "arm64"}, {"self_update", false}}),
    };
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                    " Material.background: Ui.raised; Material.foreground: Ui.strong; MachinesPane { objectName: \"pane\"; anchors.fill: parent } }"),
             qPrintable(h.warnings.join("\n")));
    h.shot("machines-outdated");
    QSet<int> edges; // the chats column lines up, long reasons or not
    for (QQuickItem *t : itemsNamed(h.view.rootObject(), "machineChats")) edges << qRound(t->mapToScene(QPointF(t->width(), 0)).x());
    QCOMPARE(edges.size(), 1);
    const QStringList lines = h.texts().split('\n');
    QVERIFY(lines.contains("runs 1.25.0: updating itself to the server's"));
    QVERIFY(lines.contains("runs 1.25.0, waiting for its update: " + down));
    QVERIFY(lines.contains("runs 1.25.0 on arm64: update it by hand (" + dev + ")"));
    QVERIFY(lines.contains("runs 1.24.0 on arm64: update it by hand")); // (an older server says no reason)
    QCOMPARE(lines.count("updating itself"), 1);
    QCOMPARE(lines.count("outdated"), 3);
    QVERIFY(!h.texts().contains("swbctl setup machine")); // (it refuses arm64)
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

static const double kGB = 1LL << 30;

static QVariantMap pressureMap(const char *level, const char *reason, double cpu, double available, double total) {
    return {{"level", level}, {"reason", reason}, {"cpu_percent", cpu}, {"load", cpu / 10}, {"cores", 16}, {"memory_available", available * kGB}, {"memory_total", total * kGB}};
}

// A machine's row says how hard it is pressed: a chip when busy or overloaded with the server's
// reason under the name, its CPU and memory otherwise. Nothing from an older server, for a
// level this app doesn't know, or offline.
void SwitchboardTests::machinesPressure() {
    HostSetup hostSetup;
    QmlHarness h(940, 700);
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    auto machine = [](const char *id, const char *name, int cpus, int gb, int running, double diskFree, QVariantMap pressure, bool online = true) {
        QVariantMap m{{"id", id}, {"name", name}, {"online", online}, {"state", "active"}, {"running", running}, {"capacity", 6}, {"labels", QVariantList{}},
                      {"info", QVariantMap{{"hostname", name}, {"cpus", cpus}, {"memory_mb", gb * 1024}}}, {"disk", QVariantMap{{"free", diskFree * kGB}, {"total", 475 * kGB}}}};
        if (!pressure.isEmpty()) m["pressure"] = pressure;
        return m;
    };
    h.backend.m_machines = {
        machine("local", "This machine", 8, 32, 2, 210, pressureMap("ok", "", 23.4, 18.2, 31.2)),
        machine("m_1", "atlas", 16, 64, 4, 126, pressureMap("busy", "CPU 91% busy", 91.2, 22, 62.7)),
        machine("m_2", "forge", 12, 32, 5, 88, pressureMap("high", "chats' memory at 26.4 of 27.3 GB", 64, 4.1, 31.2)),
        machine("m_3", "older", 4, 16, 1, 60, {}),
        machine("m_4", "newer", 4, 16, 1, 61, pressureMap("melting", "a level of a later server", 10, 9, 15.5)),
        machine("m_5", "nas", 4, 8, 0, 300, pressureMap("high", "stale", 99, 0.1, 7.7), false),
    };
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                    " Material.background: Ui.raised; Material.foreground: Ui.strong; MachinesPane { objectName: \"pane\"; anchors.fill: parent } }"),
             qPrintable(h.warnings.join("\n")));
    h.shot("machines-pressure");
    QStringList chips;
    for (QQuickItem *c : itemsNamed(h.view.rootObject(), "machinePressure"))
        chips << (c->isVisible() ? c->property("text").toString() + ": " + c->property("tip").toString() : QString("-"));
    QCOMPARE(chips, QStringList({"-", "busy: CPU 91% busy", "overloaded: chats' memory at 26.4 of 27.3 GB", "-", "-", "-"}));
    const QStringList lines = h.texts().split('\n');
    QVERIFY(lines.contains("the server itself · 8 CPUs · 32 GB · 210 GB of 475 GB disk free · CPU 23%, memory 42%"));
    QVERIFY(lines.contains("16 CPUs · 64 GB · 126 GB of 475 GB disk free · CPU 91% busy"));
    QVERIFY(lines.contains("4 CPUs · 16 GB · 60 GB of 475 GB disk free"));
    QVERIFY(lines.contains("4 CPUs · 16 GB · 61 GB of 475 GB disk free"));
    QVERIFY(lines.contains("4 CPUs · 8 GB · 300 GB of 475 GB disk free"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The usage sheet's Pressure: the level with its reason, the chats' memory against the ceiling
// they share, and how long work waited; only what the machine reported, nothing without it.
void SwitchboardTests::machinePressureCard() {
    MockGitHost host;
    const QByteArray head = R"({"hostname":"forge","os":"Debian GNU/Linux 13","kernel":"6.12.57+deb13-amd64","arch":"x86_64","uptime_s":1036800,"cpu":{"percent":64,"cores":12,"load":[9.12,7.40,5.02]},)"
                            R"("memory":{"used":29097984000,"total":33500954624,"available":4402341478,"swap_used":1181116006,"swap_total":8589934592},)"
                            R"("disks":[{"mount":"/","fs":"ext4","roles":["system","docker","data"],"total":510027366400,"free":94489280512,"percent":81}])";
    QByteArray pressure;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.path != "/machines/m_2/usage") return false;
        out = head + pressure + "}";
        return true;
    };
    const QVariantMap machine{{"id", "m_2"}, {"name", "forge"}, {"online", true}, {"info", QVariantMap{{"hostname", "forge"}, {"build", "1.27.0"}}}};
    const auto show = [&](QmlHarness &h, const QByteArray &p) {
        pressure = p;
        QObject *sheet = h.find("usage");
        QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, machine), Q_ARG(QVariant, "usage"));
    };
    const auto shown = [](QmlHarness &h, const char *name) {
        QQuickItem *i = qobject_cast<QQuickItem *>(h.find(name));
        return i && i->isVisible();
    };
    QmlHarness h(640, 960, host.url());
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                    " Material.background: Ui.raised; Material.foreground: Ui.strong; MachineUsage { objectName: \"usage\" } }"),
             qPrintable(h.warnings.join("\n")));
    show(h, R"(,"pressure":{"level":"high","reason":"chats' memory at 26.4 of 27.3 GB","cpu_percent":64,"load":9.12,"cores":12,"memory_available":4402341478,"memory_total":33500954624,)"
            R"("cpu":{"some":38.2,"full":0},"memory":{"some":7.6,"full":2.1},"io":{"some":3.4,"full":0.9},"chats":{"memory":28346784154,"memory_max":29313343488}})");
    QTRY_VERIFY(shown(h, "machinePressureCard"));
    QCOMPARE(h.find("machinePressureLevel")->property("text").toString(), QString("overloaded"));
    QCOMPARE(h.find("machinePressureReason")->property("text").toString(), QString("Chats' memory at 26.4 of 27.3 GB"));
    QVERIFY(shown(h, "machineChatMemory"));
    QCOMPARE(h.find("machineChatMemory")->property("detail").toString(), QString("26 GB of the 27 GB chats may use together"));
    QCOMPARE(h.find("machineWaits")->property("text").toString(), QString("Time work waited, last 10 seconds: CPU 38%  ·  Memory 8%  ·  Disk 3%"));
    QTRY_VERIFY(qAbs(h.find("machineChatMemory")->property("shown").toDouble() - 0.967) < 0.001);
    h.shot("machine-pressure");

    show(h, R"(,"pressure":{"level":"ok","reason":"","cpu_percent":12,"load":1,"cores":12,"memory_available":4402341478,"memory_total":33500954624,"chats":{"memory":1,"memory_max":0}})");
    QTRY_COMPARE(h.find("machinePressureLevel")->property("text").toString(), QString("OK"));
    QCOMPARE(h.find("machinePressureReason")->property("text").toString(), QString("Room for more work"));
    QVERIFY(!shown(h, "machineChatMemory") && !shown(h, "machineWaits")); // (no ceiling; an older kernel's machine)

    show(h, ""); // an older server
    QTRY_VERIFY(h.texts().contains("Kernel") && !shown(h, "machinePressureCard"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A machine's usage in the window: centred from the first frame to the last, whenever its
// reading lands and whichever tab shows, at one height that doesn't jump between them.
void SwitchboardTests::machineUsageStaysCentred() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const double GB = 1LL << 30;
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedModals(mw);
    const auto seeded = mw.custom;
    const QVariantMap forge{{"id", "m_2"}, {"name", "forge"}, {"online", true}, {"state", "active"}, {"running", 3}, {"capacity", 6}, {"labels", QVariantList{}},
                            {"info", QVariantMap{{"hostname", "forge-01"}, {"cpus", 12}, {"memory_mb", 31949}, {"build", "1.30.0"}, {"tailscale_version", "1.92.3"}}},
                            {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}, {"android", QVariantMap{{"tier", "device"}, {"limit", 2}}}, {"browser", QVariantMap{{"tier", "browser"}, {"limit", 4}}}}}};
    bool answers = false; // the usage's first reading is held back
    bool bare = false;    // and one with little in it
    auto chat = [&](const char *id, const char *title) {
        mw.backend.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", mw.pid}, {"title", title}, {"status", "running"}});
    };
    chat("th_checkout", "Fix checkout flow");
    chat("th_signup", "Test the sign-up form");
    chat("th_ci", "Move CI to the new runners");
    auto sized = [&](QJsonObject r, double used, double limit, int cpus) {
        r["memory"] = QJsonObject{{"used", used * GB}, {"limit", limit * GB}};
        r["cpus"] = cpus;
        return r;
    };
    QJsonObject docker = sized(resource("th_checkout", "running", now, mw.pid, "m_2"), 2.1, 12, 6);
    docker["detail"] = QJsonObject{{"tier", "vm"}, {"containers", 3}, {"ports", QJsonArray{8080, 5432}}};
    QJsonObject browser = sized(resource("th_signup", "running", now, mw.pid, "m_2"), 0.6, 4, 2);
    browser["id"] = "th_signup/browser";
    browser["kind"] = "browser";
    browser["detail"] = QJsonObject{};
    browser["stops"] = QJsonObject{{"rule", "idle"}, {"after_s", 600}, {"text", "after 10 min without browser use, or with its chat"}};
    const QJsonArray resources{docker, browser, resource("th_ci", "stopped", now, mw.pid, "m_2")};
    mw.custom = [&, seeded](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.path == "/machines") { out = QJsonDocument(QJsonArray::fromVariantList({forge})).toJson(); return true; }
        if (r.path == "/machines/m_2/usage") {
            if (!answers) { status = 503; out = R"({"error":"the machine didn't answer in time"})"; return true; }
            if (bare) {
                out = R"({"hostname":"forge-01","os":"Debian GNU/Linux 13","kernel":"6.12.57+deb13-amd64","uptime_s":1047600,"cpu":{"percent":34,"cores":12,"load":[4.12,3.60,2.85]},)"
                      R"("memory":{"used":14280000000,"total":33500954624,"available":19220954624},"disks":[]})";
                return true;
            }
            out = R"({"hostname":"forge-01","os":"Debian GNU/Linux 13","kernel":"6.12.57+deb13-amd64","arch":"amd64","uptime_s":1047600,"cpu":{"percent":34,"cores":12,"load":[4.12,3.60,2.85]},)"
                  R"("memory":{"used":14280000000,"total":33500954624,"available":19220954624,"swap_used":644245094,"swap_total":8589934592},)"
                  R"("pressure":{"level":"ok","reason":"","cpu_percent":34,"load":4.12,"cores":12,"memory_available":19220954624,"memory_total":33500954624,)"
                  R"("cpu":{"some":3.2,"full":0},"memory":{"some":0,"full":0},"io":{"some":1.1,"full":0.4},"chats":{"memory":9878424781,"memory_max":29313343488}},)"
                  R"("disks":[{"mount":"/","fs":"ext4","roles":["system","docker"],"total":510027366400,"free":234612588544,"percent":54},)"
                  R"({"mount":"/srv/switchboard","fs":"ext4","roles":["data"],"total":1000204886016,"free":690141371351,"percent":31}],)"
                  R"("docker":{"chats":3,"containers":5,"images":8,"images_bytes":19756849562,"cache_bytes":1288490188,"root":"/var/lib/docker"},)"
                  R"("docker_host":{"version":"29.10.2","source":"ce","package":"docker-ce","live_restore":true}})";
            return true;
        }
        if (r.path == "/machines/m_2/resources" || r.path == "/resources") {
            out = QJsonDocument(QJsonObject{{"resources", resources}, {"shared", QJsonArray{}}}).toJson();
            return true;
        }
        if (r.path == "/machines/m_2/storage") {
            const QJsonObject ok{{"ok", true}, {"note", "comes back when a chat needs it"}}, no{{"ok", false}, {"why_not", "a chat's container uses it"}};
            const QString built = QDateTime::currentDateTimeUtc().addDays(-3).toString(Qt::ISODate);
            auto image = [&](const char *id, const char *name, const char *pname, const char *kind, bool inUse, double size) {
                return QJsonObject{{"id", id}, {"names", QJsonArray{name}}, {"project_name", pname}, {"kind", kind}, {"current", true}, {"in_use", inUse},
                                   {"size", size * GB}, {"unique", size * GB}, {"created", built}, {"clean", inUse ? no : ok}};
            };
            out = QJsonDocument(QJsonObject{
                {"taken", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"disk", QJsonObject{{"path", "/var/lib/docker"}, {"total", 475 * GB}, {"used", 256.5 * GB}, {"free", 218.5 * GB}}},
                {"totals", QJsonObject{{"images", 18.4 * GB}, {"build_cache", 1.2 * GB}, {"projects", 5.6 * GB}, {"chats", 4.1 * GB}, {"other", 0.3 * GB}, {"reclaimable", 6.9 * GB}, {"tidy", 1.2 * GB}}},
                {"images", QJsonArray{image("sha256:aaa", "sb/p-harbor:4f2a91c0d3b7", "Harbor Lights", "project", false, 5.7),
                                      image("sha256:bbb", "sb/p-store:0a77c1e2f9d4", "Storefront", "project", true, 10.8), image("sha256:base", "switchboard/base:b6188966a61b", "", "base", true, 1.9)}},
                {"build_cache", QJsonObject{{"size", 1.2 * GB}, {"clean", ok}}},
                {"projects", QJsonArray{QJsonObject{{"id", "pj_store"}, {"name", "Storefront"}, {"size", 5.6 * GB}, {"parts", QJsonObject{{"repos", 1.8 * GB}, {"cache", 3.8 * GB}}},
                                                    {"chats_here", QJsonObject{{"running", 2}}}, {"clean", no}, {"clean_cache", no}}}},
                {"chats", QJsonArray{QJsonObject{{"id", "th_checkout"}, {"title", "Fix checkout flow"}, {"project", "pj_store"}, {"state", "running"}, {"size", 4.1 * GB},
                                                 {"parts", QJsonObject{{"work", 3.9 * GB}, {"home", 0.2 * GB}}}, {"clean_cache", no}}}},
                {"other", QJsonArray{QJsonObject{{"name", "assets"}, {"size", 0.3 * GB}}}}, {"foreign_images", QJsonArray{}}}).toJson();
            return true;
        }
        return seeded && seeded(r, status, out);
    };
    QCoreApplication::installTranslator(&mw.translator); // (English, with its plurals)
    auto removeTranslator = qScopeGuard([&] { QCoreApplication::removeTranslator(&mw.translator); });
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1440, 900);
    winDo(w, "settings.openTab(4)");
    QObject *m = w->findChild<QObject *>("machineSheet");
    QVERIFY(m);
    mw.backend.m_machines = {forge};
    m->setProperty("tickMs", 100);
    QMetaObject::invokeMethod(m, "show", Q_ARG(QVariant, forge), Q_ARG(QVariant, "usage"));
    QTRY_VERIFY(m->property("opened").toBool());
    auto centred = [&] {
        return qAbs(m->property("x").toReal() + m->property("width").toReal() / 2 - w->width() / 2.0) <= 1
            && qAbs(m->property("y").toReal() + m->property("height").toReal() / 2 - w->height() / 2.0) <= 1;
    };
    QTRY_VERIFY(!m->property("err").toString().isEmpty());
    QVERIFY(centred());
    const qreal height = m->property("height").toReal();
    mw.shot(w, "machine-usage-waiting");
    answers = true;
    QTRY_VERIFY(m->property("live").toBool());
    auto card = [&](const char *name) { return qobject_cast<QQuickItem *>(m->findChild<QObject *>(name)); };
    for (auto [left, right] : {std::pair{"machineCpuCard", "machineMemoryCard"}, std::pair{"machinePressureCard", "machineDisksCard"}}) { // side by side, equal
        QQuickItem *a = card(left), *b = card(right);
        QVERIFY(a && b);
        QTRY_VERIFY(a->width() > 0 && qAbs(a->width() - b->width()) <= 1 && a->height() == b->height());
        QTRY_COMPARE(a->mapToScene(QPointF()).y(), b->mapToScene(QPointF()).y());
    }
    QTRY_VERIFY(qAbs(card("machineChatMemory")->property("shown").toDouble() - 0.337) < 0.001); // (the meters have eased in)
    const std::initializer_list<std::pair<const char *, const char *>> tabs{{"usage", "machineDisksCard"}, {"storage", "clean:image:sha256:aaa"}, {"resources", "resourceStop"}};
    for (auto [tab, shows] : tabs) {
        QMetaObject::invokeMethod(m, "pick", Q_ARG(QVariant, tab));
        QTRY_VERIFY(!itemsNamed(m->property("contentItem").value<QQuickItem *>(), shows).isEmpty()
                    && itemsNamed(m->property("contentItem").value<QQuickItem *>(), shows).first()->isVisible());
        QVERIFY2(centred(), tab);
        QCOMPARE(m->property("height").toReal(), height);
        mw.shot(w, QString("machine-tab-") + tab);
    }
    QMetaObject::invokeMethod(m, "pick", Q_ARG(QVariant, "usage")); // the last tile opens Resources, by its edge too
    QTRY_VERIFY(itemsNamed(m->property("contentItem").value<QQuickItem *>(), "machineResourcesTile").value(0));
    QQuickItem *tile = itemsNamed(m->property("contentItem").value<QQuickItem *>(), "machineResourcesTile").first();
    QTRY_VERIFY(tile->isVisible() && tile->width() > 0);
    QTest::mouseClick(w, Qt::LeftButton, {}, tile->mapToScene(QPointF(6, tile->height() / 2)).toPoint());
    QTRY_COMPARE(m->property("tab").toString(), QString("resources"));
    // neither pressure nor disks (an older server that can't read them): no gap in their place
    QMetaObject::invokeMethod(m, "pick", Q_ARG(QVariant, "usage"));
    bare = true;
    QTRY_VERIFY(!card("machineDisksCard")->isVisible() && !card("machinePressureCard")->isVisible());
    QTRY_VERIFY(card("machineHostCard")->mapToScene(QPointF()).y() - card("machineMemoryCard")->mapToScene(QPointF(0, card("machineMemoryCard")->height())).y() < 60);
    bare = false;
    QTRY_VERIFY(card("machineDisksCard")->isVisible());
    w->resize(900, 560); // (and in a smaller window)
    QTRY_VERIFY(w->height() == 560 && centred());
    for (auto [tab, shows] : tabs) {
        QMetaObject::invokeMethod(m, "pick", Q_ARG(QVariant, tab));
        QVERIFY2(centred(), tab);
        mw.shot(w, QString("machine-small-") + tab);
    }
}

// A Mac: offered only by a server that takes one, by hand, with what differs there; its row says
// what it is, and its machine has no Docker without a VM switch.
void SwitchboardTests::machinesMac() {
    HostSetup hostSetup;
    QmlHarness h(900, 640); // (no server: the list is the one set here)
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    h.backend.m_machines = {
        QVariantMap{{"id", "local"}, {"name", "This machine"}, {"online", true}, {"state", "active"}, {"running", 1}, {"capacity", 4}, {"docker_no_vm", false},
                    {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}}}, {"info", QVariantMap{{"os", "linux"}, {"cpus", 16}, {"memory_mb", 64512}}}},
        QVariantMap{{"id", "m_mac"}, {"name", "macbook"}, {"online", true}, {"state", "active"}, {"running", 2}, {"capacity", 3}, {"labels", QVariantList{"mac"}}, {"docker_no_vm", false},
                    {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "compose"}}}}},
                    {"info", QVariantMap{{"os", "darwin"}, {"provider", "docker-desktop"}, {"hostname", "Mias-MacBook-Pro"}, {"arch", "arm64"}, {"cpus", 12}, {"memory_mb", 18432}}}},
    };
    const QVariantMap network{{"kind", "tailscale"}, {"primary", "https://switchboard.example.ts.net"}, {"machines", true}};
    h.backend.m_server = QVariantMap{{"version", "1.29.0"}, {"network", network}};
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                    " Material.background: Ui.raised; Material.foreground: Ui.strong; MachinesPane { objectName: \"pane\"; anchors.fill: parent }"
                    " NoVmSwitch { objectName: \"noVm\"; machineId: \"m_mac\" } }"),
             qPrintable(h.warnings.join("\n")));
    QTRY_VERIFY(h.texts().contains("Mac (Docker Desktop) · Mias-MacBook-Pro · 12 CPUs · 18 GB"));
    QVERIFY(!h.find("noVm")->property("visible").toBool());
    QVERIFY(!h.find("machineMac")->property("visible").toBool()); // (an older server takes Linux only)

    QVariantMap takes = network;
    takes["machine_os"] = QVariantList{"linux", "darwin"};
    h.backend.m_server = QVariantMap{{"version", "1.30.0"}, {"network", takes}};
    emit h.backend.serverChanged();
    QTRY_VERIFY(h.find("machineMac")->property("visible").toBool());
    QVERIFY(h.texts().contains("Name a computer, then set it up over SSH or run a command on it."));
    h.shot("machines-mac");
    h.find("pane")->setProperty("added", QVariantMap{{"machine", QVariantMap{{"id", "m_new"}, {"name", "mac-mini"}}}, {"server", "https://switchboard.example.ts.net"}, {"token", "sbm_4f1e9c0b7d2a8e63"},
                                                     {"install", "curl -fsSL https://raw.githubusercontent.com/Sh1d0w/switchboard-core/v1.30.0/scripts/add-machine.sh | sh -s -- 1.30.0 https://switchboard.example.ts.net"}});
    QTRY_VERIFY(h.find("machineMacAdded")->property("visible").toBool());
    h.shot("machines-mac-added");
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// docs pictures: Settings -> Machines with three machines, and one machine's Usage tab
void SwitchboardTests::docMachineShots() {
    HostSetup hostSetup;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/machines/m_2/usage") {
            out = R"({"hostname":"atlas","os":"Arch Linux","kernel":"6.18.4-arch1-1","arch":"amd64","uptime_s":180000,"cpu":{"percent":23,"cores":16,"load":[1.85,1.75,1.30]},)"
                  R"("memory":{"used":31138512896,"total":67645734912,"available":35433480192,"swap_used":8375186227,"swap_total":67645734912},)"
                  R"("disks":[{"mount":"/","fs":"btrfs","roles":["system","docker"],"total":510027366400,"free":126701535232,"percent":74},)"
                  R"({"mount":"/tmp","fs":"tmpfs","roles":["data"],"total":33285996544,"free":25769803776,"percent":24}],)"
                  R"("docker":{"chats":0,"containers":5,"images":8,"root":"/var/lib/docker"}})";
            return true;
        }
        return false;
    };
    const QVariantList machines{
        QVariantMap{{"id", "local"}, {"name", "This machine"}, {"online", true}, {"state", "active"}, {"running", 0}, {"capacity", 4}, {"labels", QVariantList{}}, {"info", QVariantMap{}}},
        QVariantMap{{"id", "m_2"}, {"name", "gpu-box"}, {"online", true}, {"state", "active"}, {"running", 0}, {"capacity", 2}, {"labels", QVariantList{"gpu"}},
                    {"info", QVariantMap{{"hostname", "atlas"}, {"cpus", 16}, {"memory_mb", 64512}, {"build", "0.2.0"}}}},
        QVariantMap{{"id", "m_3"}, {"name", "nas"}, {"online", false}, {"state", "active"}, {"running", 0}, {"capacity", 4}, {"labels", QVariantList{}},
                    {"info", QVariantMap{{"hostname", "nas"}}}},
    };
    {
        QmlHarness h(900, 600); // (no server: the list is the one set here)
        h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
        h.backend.m_machines = machines;
        h.backend.m_server = QVariantMap{{"version", "0.2.0"}, {"network", QVariantMap{{"kind", "tailscale"}, {"urls", QVariantList{"https://switchboard.example.ts.net"}},
                                                                                      {"primary", "https://switchboard.example.ts.net"}, {"machines", true}}}};
        QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                        " Material.background: Ui.raised; Material.foreground: Ui.strong; MachinesPane { objectName: \"pane\"; anchors.fill: parent } }"),
                 qPrintable(h.warnings.join("\n")));
        QTRY_VERIFY(h.texts().contains("atlas · 16 CPUs · 63 GB"));
        h.shot("machines-pane");
    }
    {
        QmlHarness h(600, 880, host.url());
        h.backend.setEngine(h.view.engine());
        QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                        " Material.background: Ui.raised; Material.foreground: Ui.strong; MachineUsage { objectName: \"usage\" } }"),
                 qPrintable(h.warnings.join("\n")));
        QObject *sheet = h.find("usage");
        QVERIFY(sheet);
        QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, machines[1]), Q_ARG(QVariant, "usage"));
        QTRY_VERIFY2_WITH_TIMEOUT(h.texts().contains("Kernel"), qPrintable(h.texts() + "\n" + h.warnings.join("\n")), 8000);
        QTest::qWait(500);
        h.shot("machine-usage");
    }
}

// A machine's storage: Switchboard's footprint by kind against the disk, each item with its
// size and state and the clean-ups the server offers; one it doesn't is disabled with the
// reason on hover. A clean-up asks once more, posts {kind, id}, says what it freed and
// reads the storage again. Never polled. An older machine says to update it.
void SwitchboardTests::machineStorage() {
    MockGitHost host;
    int reads = 0;
    bool cleaned = false, lowDisk = false;
    const qint64 GB = 1LL << 30, MB = 1LL << 20;
    auto image = [](const char *id, QJsonArray names, const char *pj, const char *pname, const char *kind, bool current, bool inUse, qint64 size, qint64 unique,
                    QJsonObject clean) {
        return QJsonObject{{"id", id}, {"names", names}, {"project", pj}, {"project_name", pname}, {"kind", kind}, {"current", current}, {"in_use", inUse},
                           {"size", size}, {"unique", unique}, {"created", QDateTime::currentDateTimeUtc().addDays(-3).toString(Qt::ISODate)}, {"clean", clean}};
    };
    auto ok = [](const char *note) { return QJsonObject{{"ok", true}, {"note", note}}; };
    auto no = [](const char *why) { return QJsonObject{{"ok", false}, {"why_not", why}}; };
    auto report = [&]() {
        QJsonArray images{
            image("sha256:aaa", {"127.0.0.1:41000/sb/p-pj_harbor:4f2a91c0d3b7", "127.0.0.1:41000/sb/p-pj_harbor@sha256:9c1e"}, "pj_harbor", "Harbor Lights", "project", true, false,
                  7.6 * GB, 5.7 * GB, ok("re-pulled from the control plane next time a chat of it starts here (takes a few minutes)")),
            image("sha256:bbb", {"127.0.0.1:41000/sb/p-pj_store:0a77c1e2f9d4"}, "pj_store", "Storefront", "project", true, true, 6.3 * GB, 4.4 * GB,
                  no("a chat's container uses it")),
            image("sha256:base", {"switchboard/base:b6188966a61b", "127.0.0.1:41000/sb/base:b6188966a61b"}, "", "", "base", true, true, 1.9 * GB, 1.9 * GB,
                  no("the current base image: every chat here starts from it")),
        };
        if (!cleaned)
            images.insert(1, image("sha256:ccc", {"127.0.0.1:41000/sb/p-pj_harbor:1b9f00e7aa21"}, "pj_harbor", "Harbor Lights", "project", false, false, 6.1 * GB, 2.3 * GB,
                                   ok("an earlier build: no chat starts from it now")));
        const qint64 imgs = (cleaned ? 0 : 2.3 * GB) + 5.7 * GB + 4.4 * GB + 1.9 * GB + 1.4 * GB;
        QJsonObject r{
            {"taken", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"partial", false},
            {"disk", QJsonObject{{"path", "/var/lib/docker"}, {"total", 475 * GB}, {"used", lowDisk ? 472 * GB : 355 * GB}, {"free", lowDisk ? 3 * GB : 120 * GB}}},
            {"totals", QJsonObject{{"images", imgs}, {"build_cache", 1.2 * GB}, {"projects", 13 * GB}, {"chats", 6.9 * GB}, {"other", 310 * MB},
                                   {"reclaimable", (cleaned ? 0 : 2.3 * GB) + 5.7 * GB + 1.2 * GB + 7.4 * GB + 900 * MB},
                                   {"tidy", (cleaned ? 0 : 2.3 * GB) + 1.2 * GB + 900 * MB}}},
            {"images", images},
            {"build_cache", QJsonObject{{"size", 1.2 * GB}, {"reclaimable", 1.2 * GB}, {"clean", ok("image builds take longer until it fills again")}}},
            {"projects", QJsonArray{
                QJsonObject{{"id", "pj_harbor"}, {"name", "Harbor Lights"}, {"size", 7.4 * GB}, {"parts", QJsonObject{{"repos", 3.1 * GB}, {"upstream", 0}, {"cache", 4.2 * GB}, {"build", 4096}, {"other", 90 * MB}}},
                            {"chats_here", QJsonObject{{"running", 0}, {"held", 0}, {"freed", 6}}}, {"last_active", QDateTime::currentDateTimeUtc().addDays(-9).toString(Qt::ISODate)},
                            {"clean", ok("its copy and image here go; both come back from the control plane when a chat of it next starts here")},
                            {"clean_cache", ok("package downloads come back as its chats need them")}},
                QJsonObject{{"id", "pj_store"}, {"name", "Storefront"}, {"size", 5.6 * GB}, {"parts", QJsonObject{{"repos", 1.8 * GB}, {"upstream", 0}, {"cache", 3.8 * GB}, {"build", 0}, {"other", 0}}},
                            {"chats_here", QJsonObject{{"running", 1}, {"held", 2}, {"freed", 3}}}, {"last_active", QDateTime::currentDateTimeUtc().addSecs(-600).toString(Qt::ISODate)},
                            {"clean", no("a chat of it is running here")}, {"clean_cache", no("a chat of it is running here")}}}},
            {"chats", QJsonArray{
                QJsonObject{{"id", "t1"}, {"title", "Checkout load test"}, {"project", "pj_store"}, {"state", "running"}, {"size", 4.1 * GB},
                            {"parts", QJsonObject{{"work", 2.9 * GB}, {"scratch_cache", 700 * MB}, {"renders", 300 * MB}, {"home", 200 * MB}}},
                            {"clean_cache", no("it's running: stop it first")}},
                QJsonObject{{"id", "t2"}, {"title", "Promo video for the autumn sale"}, {"project", "pj_store"}, {"state", "idle"}, {"size", 2.2 * GB},
                            {"parts", QJsonObject{{"work", 900 * MB}, {"scratch_cache", 900 * MB}, {"renders", 350 * MB}, {"home", 50 * MB}}},
                            {"clean_cache", ok("motion and recording caches and stills: made again when needed; videos and recordings stay")}},
                QJsonObject{{"id", "t_9f3e"}, {"title", ""}, {"project", ""}, {"state", "unknown"}, {"size", 600 * MB},
                            {"parts", QJsonObject{{"work", 600 * MB}, {"scratch_cache", 0}, {"renders", 0}, {"home", 0}}}, {"clean_cache", no("nothing to clear")}},
                QJsonObject{{"id", "t_4c1a"}, {"title", ""}, {"project", ""}, {"state", "deleted"}, {"size", 300 * MB},
                            {"parts", QJsonObject{{"work", 300 * MB}, {"scratch_cache", 0}, {"renders", 0}, {"home", 0}}}, {"clean_cache", no("nothing to clear")}}}},
            {"other", QJsonArray{QJsonObject{{"name", "assets"}, {"size", 210 * MB}}, QJsonObject{{"name", "tmp"}, {"size", 100 * MB}}}},
            {"foreign_images", QJsonArray{QJsonObject{{"names", QJsonArray{"moby/buildkit:buildx-stable-1"}}, {"size", 220 * MB}}}},
        };
        return QJsonDocument(r).toJson();
    };
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.method == "GET" && r.path == "/machines/m_2/storage") {
            reads++;
            out = report();
            return true;
        }
        if (r.method == "POST" && r.path == "/machines/m_2/storage/clean") {
            cleaned = true;
            out = QJsonDocument(QJsonObject{{"freed", 2469606195LL}, {"done", "removed the image 127.0.0.1:41000/sb/p-pj_harbor:1b9f00e7aa21 (2.3 GB)"}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path == "/machines/m_2/usage") {
            out = R"({"hostname":"worker","os":"Arch Linux","kernel":"6.18","arch":"x86_64","uptime_s":86400,"cpu":{"percent":12,"cores":16,"load":[0.5,0.4,0.3]},)"
                  R"("memory":{"used":21000000000,"total":64000000000,"available":43000000000,"swap_used":0,"swap_total":0},)"
                  R"("disks":[{"mount":"/","fs":"ext4","roles":["system","docker","data"],"total":510000000000,"free":47000000000,"percent":91}]})";
            return true;
        }
        if (r.method == "GET" && r.path == "/machines/m_err/storage") {
            status = 503;
            out = QJsonDocument(QJsonObject{{"error", "the machine didn't answer in time"}}).toJson();
            return true;
        }
        if (r.method == "POST" && r.path == "/machines/m_err/storage/clean") {
            out = QJsonDocument(QJsonObject{{"freed", 0}, {"done", "still running on the machine: measure again in a few minutes to see what it freed"}}).toJson();
            return true;
        }
        if (r.path == "/machines/m_old/storage") {
            status = 409;
            out = QJsonDocument(QJsonObject{{"error", "update this machine: its Switchboard is older than the server and can't report its storage"}}).toJson();
            return true;
        }
        return false;
    };
    QTemporaryDir lang;
    Translator translator(lang.path() + "/language"); // (none: English, with its plurals)
    QCoreApplication::installTranslator(&translator);
    auto removeTranslator = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
    QmlHarness h(900, 820, host.url());
    h.backend.setEngine(h.view.engine()); // (request() answers into QML through it)
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                    " Material.background: Ui.raised; Material.foreground: Ui.strong; MachineUsage { objectName: \"usage\" } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *sheet = h.find("usage");
    QVERIFY(sheet);
    QVERIFY(sheet->setProperty("tickMs", 200)); // (Usage asks again every 200 ms: the waits below outlast it)
    const QVariant worker = QVariantMap{{"id", "m_2"}, {"name", "worker"}, {"info", QVariantMap{{"hostname", "worker"}}}};
    QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, worker), Q_ARG(QVariant, "storage"));
    QTRY_COMPARE(reads, 1);
    QTRY_VERIFY2_WITH_TIMEOUT(h.texts().contains("Switchboard takes"), qPrintable(h.texts() + "\n" + h.warnings.join("\n")), 8000);
    QTest::qWait(300);
    QString t = h.texts();
    for (const char *want : {"Usage", "Storage", "Switchboard takes 37 GB", "120 GB free of 475 GB on /var/lib/docker", "Images", "Base image", "Harbor Lights",
                             "Storefront", "current", "earlier", "in use", "5.7 GB", "2.3 GB", "Build cache", "Projects", "repositories 3.1 GB  ·  package cache 4.2 GB",
                             "6 finished", "1 chat running", "Chats", "Promo video for the autumn sale", "idle", "running", "unknown", "Unknown chat t_9f3e", "deleted",
                             "Tidy now frees about 4.4 GB; what chats start from stays. The buttons below free up to 17 GB in all.",
                             "Switchboard's own files", "Other images on this Docker", "moby/buildkit:buildx-stable-1", "Remove", "Clear caches", "Empty cache", "Tidy now"})
        QVERIFY2(t.contains(want), qPrintable(QString(want) + " in:\n" + t));
    QVERIFY(!t.contains("Low on disk"));
    // the hostname isn't repeated under a name that says the same
    QVERIFY2(!sheet->property("note").toString().contains("worker"), qPrintable(sheet->property("note").toString()));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    h.shot("machine-storage");

    auto button = [&](const QString &name) {
        const auto l = itemsNamed(h.view.contentItem(), name);
        return l.isEmpty() ? nullptr : l.first();
    };
    auto inner = [](QQuickItem *b) { return b->childItems().value(0); }; // (the ConfirmButton)
    // what isn't offered: disabled, its reason on hover
    QQuickItem *base = button("clean:image:sha256:base");
    QVERIFY(base);
    QVERIFY(!inner(base)->isEnabled());
    QCOMPARE(base->property("tip").toString(), QString("the current base image: every chat here starts from it"));
    QQuickItem *flick = nullptr; // (scroll it into view first)
    for (QQuickItem *p = base->parentItem(); p && !flick; p = p->parentItem())
        if (p->inherits("QQuickFlickable"))
            flick = p;
    QVERIFY(flick);
    auto into = [&](QQuickItem *b) {
        const QPointF in = b->mapToItem(flick->property("contentItem").value<QQuickItem *>(), QPointF(0, 0));
        flick->setProperty("contentY", qMax(0.0, in.y() - 120));
        QTest::qWait(80);
    };
    into(base);
    const QPoint at = base->mapToScene(QPointF(base->width() / 2, base->height() / 2)).toPoint();
    QTest::mouseMove(&h.view, at + QPoint(1, 0));
    QTest::mouseMove(&h.view, at);
    QTRY_VERIFY(base->property("tipShown").toBool());
    h.shot("machine-storage-why-not");
    QTest::mouseMove(&h.view, QPoint(5, 5));
    QTRY_VERIFY(!base->property("tipShown").toBool());
    flick->setProperty("contentY", 0);
    QQuickItem *tidyTop = nullptr;
    QTRY_VERIFY([&] {
        for (QQuickItem *b : itemsNamed(h.view.contentItem(), "clean:tidy:"))
            if (b->isVisible() && b->mapToScene(QPointF(0, 0)).y() >= 0)
                tidyTop = b;
        return tidyTop != nullptr;
    }());
    const QPoint tidyAt = tidyTop->mapToScene(QPointF(tidyTop->width() / 2, tidyTop->height() / 2)).toPoint();
    QTest::mouseMove(&h.view, tidyAt + QPoint(1, 0));
    QTest::mouseMove(&h.view, tidyAt);
    QTRY_VERIFY(tidyTop->property("tipShown").toBool());
    h.shot("machine-storage-tidy-tip");
    QTest::mouseMove(&h.view, QPoint(5, 5));
    QTRY_VERIFY(!tidyTop->property("tipShown").toBool());
    QVERIFY(!button("clean:chat_cache:t1")->childItems().value(0)->isEnabled());
    QVERIFY(button("clean:chat_cache:t2")->childItems().value(0)->isEnabled());
    QVERIFY(!button("clean:project:pj_store")->childItems().value(0)->isEnabled());

    // the earlier Harbor Lights image: armed by the first click, removed by the second
    QQuickItem *old = button("clean:image:sha256:ccc");
    QVERIFY(old);
    into(old);
    h.click(inner(old));
    QTest::qWait(50);
    // the second click's question says what removing it means
    QVERIFY2(h.texts().contains("Remove? Nothing starts from it"), qPrintable(h.texts()));
    QCOMPARE(host.count("POST", "/machines/m_2/storage/clean"), 0);
    h.shot("machine-storage-confirm");
    QTest::qWait(600); // (a double click doesn't count)
    h.click(inner(old));
    // a tab switch while it runs (a read meanwhile) mustn't leave it "Cleaning up…"
    QMetaObject::invokeMethod(sheet, "pick", Q_ARG(QVariant, "usage"));
    QMetaObject::invokeMethod(sheet, "pick", Q_ARG(QVariant, "storage"));
    QTRY_COMPARE(host.count("POST", "/machines/m_2/storage/clean"), 1);
    const auto post = host.changes().last();
    QCOMPARE(post.body["kind"].toString(), QString("image"));
    QCOMPARE(post.body["id"].toString(), QString("sha256:ccc"));
    QTRY_COMPARE(reads, 3); // the tab's read, and the one after the clean-up
    QTRY_VERIFY(h.texts().contains("Freed 2.3 GB: removed the image 127.0.0.1:41000/sb/p-pj_harbor:1b9f00e7aa21 (2.3 GB)"));
    QTRY_VERIFY(!button("clean:image:sha256:ccc"));
    QObject *storageView = h.find("machineStorage");
    QVERIFY(storageView);
    QTRY_COMPARE(storageView->property("cleaning").toString(), QString());
    QVERIFY(!h.texts().contains("Cleaning up…"));
    into(button("clean:chat_cache:t2"));
    h.shot("machine-storage-chats");
    // the Usage tab and back: no new scan (the server keeps one a minute; never polled), while
    // Usage itself asks again a few times
    const int usageReads = host.count("GET", "/machines/m_2/usage");
    QMetaObject::invokeMethod(sheet, "pick", Q_ARG(QVariant, "usage"));
    QTest::qWait(700);
    QVERIFY(host.count("GET", "/machines/m_2/usage") >= usageReads + 1); // (one tick at least: a loaded machine answers slowly)
    QCOMPARE(reads, 3);
    QTRY_VERIFY(h.texts().contains("Memory"));
    QTRY_COMPARE(sheet->property("note").toString(), QString("Arch Linux  ·  up 1 day"));
    h.shot("machine-usage-tab");
    QMetaObject::invokeMethod(sheet, "pick", Q_ARG(QVariant, "storage"));
    QTRY_COMPARE(reads, 4);
    QTest::qWait(700); // (nothing polls Storage: as long as a few of Usage's ticks)
    QCOMPARE(reads, 4);

    // low on disk: the notice says what happens
    lowDisk = true;
    QMetaObject::invokeMethod(storageView, "load", Q_ARG(QVariant, true));
    QTRY_COMPARE(reads, 5);
    QTRY_VERIFY2(h.texts().contains("Low on disk: below 15% free"), qPrintable(h.texts()));
    QVERIFY2(h.texts().contains("3.0 GB free of 475 GB on /var/lib/docker"), qPrintable(h.texts()));
    flick->setProperty("contentY", 0);
    QTest::qWait(150);
    h.shot("machine-storage-low");

    // an armed clean-up doesn't survive a new reading (rows may move: a click mustn't
    // confirm another item), and the buttons wait while it's read
    QQuickItem *cur = button("clean:image:sha256:aaa");
    QVERIFY(cur);
    into(cur);
    h.click(inner(cur));
    QTRY_COMPARE(storageView->property("armed").toString(), QString("image:sha256:aaa"));
    QVERIFY(h.texts().contains("Remove? Rebuilt next start (minutes)"));
    QMetaObject::invokeMethod(storageView, "load", Q_ARG(QVariant, true));
    QVERIFY(storageView->property("loading").toBool());
    QCOMPARE(storageView->property("armed").toString(), QString());
    QVERIFY(!inner(button("clean:image:sha256:aaa"))->isEnabled());
    QTRY_COMPARE(reads, 6);
    QTRY_VERIFY(!storageView->property("loading").toBool());
    QTRY_VERIFY(inner(button("clean:image:sha256:aaa"))->isEnabled());
    QVERIFY(!button("clean:image:sha256:aaa")->property("armed").toBool());
    QVERIFY(!h.texts().contains("Remove? "));
    QCOMPARE(host.count("POST", "/machines/m_2/storage/clean"), 1);

    // a machine whose storage can't be read now: Tidy now still works (it needs no reading)
    QMetaObject::invokeMethod(sheet, "close");
    QTest::qWait(200);
    const QVariant slowBox = QVariantMap{{"id", "m_err"}, {"name", "slow-box"}};
    QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, slowBox), Q_ARG(QVariant, "storage"));
    QTRY_VERIFY(h.texts().contains("Can't read this machine's storage"));
    QVERIFY(h.texts().contains("Tidy now still frees what this machine no longer needs."));
    QQuickItem *tidy = nullptr;
    for (QQuickItem *b : itemsNamed(h.view.contentItem(), "clean:tidy:"))
        if (b->isVisible())
            tidy = b;
    QVERIFY(tidy);
    h.click(inner(tidy));
    QTRY_VERIFY(h.texts().contains("Tidy now?"));
    h.shot("machine-storage-error-tidy");
    QTest::qWait(600);
    h.click(inner(tidy));
    QTRY_COMPARE(host.count("POST", "/machines/m_err/storage/clean"), 1);
    QCOMPARE(host.changes().last().body["kind"].toString(), QString("tidy"));
    // nothing freed yet: what it did, alone
    QTRY_VERIFY2(h.texts().contains("Still running on the machine: measure again in a few minutes to see what it freed"), qPrintable(h.texts()));
    QVERIFY(!h.texts().contains("Freed 0"));

    // an older machine: no tidy-up offered either
    QMetaObject::invokeMethod(sheet, "close");
    QTest::qWait(200);
    const QVariant oldBox = QVariantMap{{"id", "m_old"}, {"name", "old-box"}};
    QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, oldBox), Q_ARG(QVariant, "storage"));
    QTRY_VERIFY(h.texts().contains("Can't read this machine's storage"));
    QVERIFY(h.texts().contains("Update this machine: its Switchboard is older than the server and can't report its storage."));
    QVERIFY(!h.texts().contains("Tidy now"));
    h.shot("machine-storage-outdated");
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}
