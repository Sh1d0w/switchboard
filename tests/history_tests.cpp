#include "switchboard_tests.h"

// Opt-in benchmark of the transcript with a real chat's history: SB_BENCH_HISTORY names a
// file with GET /threads/{id}/events' answer. Times the model load, opening the chat (the
// first frame at its end) and scrolling it through, in the tidy and the details view.
// SB_BENCH_HISTORY=synthetic uses syntheticHistory() instead (reproducible, no file).
void SwitchboardTests::chatPaneBenchmark() {
    const QString path = qEnvironmentVariable("SB_BENCH_HISTORY");
    if (path.isEmpty())
        QSKIP("set SB_BENCH_HISTORY to a chat's events JSON, or to \"synthetic\"");
    QByteArray raw;
    if (path == "synthetic") {
        raw = QJsonDocument::fromVariant(syntheticHistory()).toJson(QJsonDocument::Compact);
    } else {
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        raw = f.readAll();
    }
    QElapsedTimer t;
    t.start();
    const QVariantList events = QJsonDocument::fromJson(raw).toVariant().toList();
    qInfo("parse %lld KB: %lld ms (%lld events)", qint64(raw.size() / 1024), t.elapsed(), qint64(events.size()));
    QVariantList lean;
    for (const auto &v : events)
        lean << Backend::leanEvent(v.toMap());

    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    Theme theme;
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Backend backend("http://127.0.0.1:1");
    backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "orchestrator"}, {"status", "idle"}});
    backend.m_threads.insert("t0", QVariantMap{{"id", "t0"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}});
    QQuickView view;
    view.engine()->addImageProvider("icon", new IconProvider);
    for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
             {"theme", &theme}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", &md}, {"preview", &preview}, {"clipboard", &clipboard}})
        view.rootContext()->setContextProperty(name, obj);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/ChatPane.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(1100, 900);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QQuickItem *list = nullptr;
    std::function<void(QQuickItem *)> findList = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (!list && c->inherits("QQuickListView") && c->property("cacheBuffer").toInt() > 0)
                list = c;
            findList(c);
        }
    };
    findList(view.contentItem());
    QVERIFY(list);
    auto frame = [&] { QCoreApplication::processEvents(); (void)view.grabWindow(); };

    for (bool details : {false, true}) {
        backend.m_chat.setTidy(!details);
        const QVariantList &evs = details ? events : lean;
        for (int round = 0; round < 3; ++round) {
            backend.m_chat.clear();
            frame();
            t.restart();
            backend.m_chat.load(evs);
            const qint64 model = t.elapsed();
            backend.m_threadId = "t1";
            emit backend.threadSelected();
            frame();
            const qint64 first = t.elapsed();
            frame(); // (what callLater queued)
            const qint64 settled = t.elapsed();
            qInfo("%s round %d: %d rows, model %lld ms, first frame %lld ms, settled %lld ms", details ? "details" : "tidy", round,
                  backend.m_chat.rowCount(), model, first, settled);
        }
        { // a frame with nothing new: what drawing alone costs here (software rendering)
            QElapsedTimer idle;
            idle.start();
            for (int i = 0; i < 20; ++i) {
                view.contentItem()->update();
                frame();
            }
            qInfo("%s idle frame: %.1f ms", details ? "details" : "tidy", idle.elapsed() / 20.0);
        }
        { // a frame moved 1 px: drawing without making any row (software rendering here)
            QElapsedTimer moved;
            const qreal y0 = list->property("contentY").toReal();
            moved.start();
            for (int i = 1; i <= 20; ++i) {
                list->setProperty("contentY", y0 - i);
                frame();
            }
            qInfo("%s 1 px frame: %.1f ms", details ? "details" : "tidy", moved.elapsed() / 20.0);
            list->setProperty("contentY", y0);
            frame();
        }
        // scroll from the end to the top and back, 300 px a frame
        const qreal height = list->property("contentHeight").toReal();
        QList<qint64> steps;
        QList<double> cpu; // this thread's CPU time a frame: what the frame cost, however busy the machine is
        qreal y = list->property("contentY").toReal();
        // (the view lays rows out from its end: originY is negative and moves as rows are
        // made, so the ends are read again on every step)
        auto top = [&] { return list->property("originY").toReal() - list->property("topMargin").toReal(); };
        auto bottom = [&] {
            return list->property("originY").toReal() + list->property("contentHeight").toReal() + list->property("bottomMargin").toReal()
                 - list->height();
        };
        for (int dir : {-1, 1}) {
            for (int i = 0; i < 1000; ++i) {
                const qreal next = dir < 0 ? std::max(top(), y - 300) : std::min(bottom(), y + 300);
                if ((dir < 0 && y <= top()) || (dir > 0 && y >= bottom()))
                    break;
                y = next;
                const double cpu0 = threadCpuMs();
                t.restart();
                // (as the user's scrolling would: setting contentY isn't `moving`, so the view
                // would think it's still at the end and pull itself back there as rows grow)
                list->setProperty("atEnd", false);
                list->setProperty("contentY", y);
                frame();
                steps << t.elapsed();
                cpu << threadCpuMs() - cpu0;
            }
        }
        std::sort(steps.begin(), steps.end());
        qint64 sum = 0;
        for (qint64 s : steps)
            sum += s;
        if (!steps.isEmpty())
            qInfo("%s scroll (content %.0f px): %lld frames, mean %.1f ms, p90 %lld ms, max %lld ms", details ? "details" : "tidy", height,
                  qint64(steps.size()), double(sum) / steps.size(), steps[steps.size() * 9 / 10], steps.last());
        std::sort(cpu.begin(), cpu.end());
        if (!cpu.isEmpty())
            qInfo("%s scroll, CPU time: mean %.1f ms, p90 %.1f ms, max %.1f ms", details ? "details" : "tidy",
                  std::accumulate(cpu.begin(), cpu.end(), 0.0) / cpu.size(), cpu[cpu.size() * 9 / 10], cpu.last());
    }
}

// Opt-in frames of switching chats on a live server (only read from), to catch flashing
// and jumps: SB_SETTINGS_SERVER the server, SB_SHOTS the folder, SB_SWITCH the chat ids in
// the order to open them ("ta,tb,ta"). Each frame's view geometry goes to switch.log.
void SwitchboardTests::chatSwitchFrames() {
    const QString server = qEnvironmentVariable("SB_SETTINGS_SERVER"), dir = qEnvironmentVariable("SB_SHOTS");
    const QStringList ids = qEnvironmentVariable("SB_SWITCH").split(',', Qt::SkipEmptyParts);
    if (server.isEmpty() || dir.isEmpty() || ids.isEmpty())
        QSKIP("set SB_SETTINGS_SERVER, SB_SHOTS and SB_SWITCH");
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
    view.engine()->setNetworkAccessManagerFactory(new GuardedNetworkFactory([&backend] { return backend.origin(); }));
    for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
             {"theme", &theme}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", &md}, {"preview", &preview}, {"clipboard", &clipboard},
             {"schedule", &schedule}, {"hostSetup", &hostSetup}, {"swbctl", Swbctl::shared()}})
        view.rootContext()->setContextProperty(name, obj);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/ChatPane.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(1100, 900);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QQuickItem *list = nullptr;
    std::function<void(QQuickItem *)> findList = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (!list && c->inherits("QQuickListView") && c->property("cacheBuffer").toInt() > 0)
                list = c;
            findList(c);
        }
    };
    findList(view.contentItem());
    QVERIFY(list);
    QFile log(dir + "/switch.log");
    QVERIFY(log.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QElapsedTimer t;
    for (int step = 0; step < ids.size(); ++step) {
        backend.selectThread(ids[step]);
        t.start();
        for (int f = 0; f < 120; ++f) { // ~2 s of frames
            QCoreApplication::processEvents();
            QTest::qWait(16);
            const QImage img = view.grabWindow();
            int faded = 0;
            for (QQuickItem *c : list->property("contentItem").value<QQuickItem *>()->childItems())
                faded += c->isVisible() && c->opacity() < 0.99;
            log.write(QString("%1 %2 t=%3 count=%4 y=%5 h=%6 origin=%7 faded=%8 loading=%9\n")
                          .arg(step).arg(f, 3).arg(t.elapsed(), 5).arg(list->property("count").toInt())
                          .arg(list->property("contentY").toDouble(), 0, 'f', 0).arg(list->property("contentHeight").toDouble(), 0, 'f', 0)
                          .arg(list->property("originY").toDouble(), 0, 'f', 0).arg(faded).arg(backend.historyLoading())
                          .toUtf8());
            img.save(dir + QString("/switch-%1-%2.png").arg(step).arg(f, 3, 10, QChar('0')));
        }
    }
}

void SwitchboardTests::chatHistoryCache() {
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QStringList asked;
    QHash<QString, QByteArray> answers; // path (without the query) -> JSON
    answers.insert("/api/v1/threads/t1/events",
                   R"([{"id":1,"thread_id":"t1","type":"user_message","payload":{"text":"hello"},"ts":1},)"
                   R"({"id":2,"thread_id":"t1","type":"tool_call","payload":{"id":"c1","title":"ls","kind":"execute","status":"completed","output":"BIG OUTPUT"},"ts":2},)"
                   R"({"id":3,"thread_id":"t1","type":"assistant_text","payload":{"message_id":"m1","text":"first answer"},"ts":3}])");
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (QTcpSocket *sock = server.nextPendingConnection()) {
            connect(sock, &QTcpSocket::readyRead, sock, [&, sock] {
                const QByteArray req = sock->peek(65536);
                if (!req.contains("\r\n\r\n"))
                    return;
                sock->readAll();
                const QByteArray target = req.split(' ').value(1);
                asked << QString::fromUtf8(target);
                const QByteArray path = target.split('?').value(0);
                QByteArray body = answers.value(QString::fromUtf8(path), path.endsWith("/events") ? "[]" : "{}");
                if (path.contains("/stream")) // (no live stream here: the test feeds events)
                    body = "";
                sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
                            QByteArray::number(body.size()) + "\r\n\r\n" + body);
                sock->disconnectFromHost();
            });
        }
    });
    Backend backend("http://127.0.0.1:" + QString::number(server.serverPort()));
    backend.setShowDetails(false); // (whatever the preference was left at)
    backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"status", "idle"}});
    backend.m_threads.insert("t2", QVariantMap{{"id", "t2"}, {"status", "idle"}});
    auto history = [&](const QString &id) {
        for (const QString &a : asked)
            if (a.startsWith("/api/v1/threads/" + id + "/events"))
                return a;
        return QString();
    };
    auto text = [&] { // (a text that a tool call followed is narration: its work row's caption)
        QStringList out;
        for (int r = 0; r < backend.m_chat.rowCount(); ++r)
            out << backend.m_chat.data(backend.m_chat.index(r), ChatModel::TextRole).toString()
                       + backend.m_chat.data(backend.m_chat.index(r), ChatModel::MetaRole).toMap().value("caption").toString();
        return out.join("|");
    };

    backend.selectThread("t1"); // first time: from the server, lean
    QVERIFY(backend.historyLoading());
    QTRY_VERIFY(!backend.historyLoading());
    QVERIFY2(history("t1").contains("lean=1"), qPrintable(history("t1")));
    QVERIFY(text().contains("first answer"));

    backend.handleEvent({{"id", 4}, {"thread_id", "t1"}, {"type", "assistant_text"}, {"payload", QVariantMap{{"message_id", "m2"}, {"text", "live answer"}}}, {"ts", 4}});
    backend.selectThread("t2");
    QTRY_VERIFY(!backend.historyLoading());
    // while another chat is open, the stream goes on adding to t1's copy (deltas don't)
    backend.handleEvent({{"id", 0}, {"thread_id", "t1"}, {"type", "assistant_delta"}, {"payload", QVariantMap{{"message_id", "m3"}, {"text", "x"}}}});
    backend.handleEvent({{"id", 5}, {"thread_id", "t1"}, {"type", "tool_call"}, {"payload", QVariantMap{{"id", "c2"}, {"title", "cat"}, {"output", "MORE OUTPUT"}}}, {"ts", 5}});
    backend.handleEvent({{"id", 6}, {"thread_id", "t1"}, {"type", "assistant_text"}, {"payload", QVariantMap{{"message_id", "m4"}, {"text", "while away"}}}, {"ts", 6}});

    asked.clear();
    backend.selectThread("t1"); // again: shown before anything comes back
    QVERIFY(!backend.historyLoading());
    QVERIFY2(text().contains("first answer") && text().contains("live answer") && text().contains("while away"), qPrintable(text()));
    QTRY_VERIFY(!history("t1").isEmpty());
    QVERIFY2(history("t1").contains("since=6") && history("t1").contains("lean=1"), qPrintable(history("t1")));
    const auto &copy = backend.m_history.value("t1");
    QCOMPARE(copy.last, qint64(6));
    QCOMPARE(copy.events.size(), 6); // (3 loaded, 3 from the stream; the delta isn't kept)
    for (const auto &v : copy.events)
        QVERIFY(!v.toMap().value("payload").toMap().contains("output"));

    // something the stream missed comes with the catch-up, in its place
    answers.insert("/api/v1/threads/t2/events",
                   R"([{"id":7,"thread_id":"t2","type":"assistant_text","payload":{"message_id":"m5","text":"t2 says"},"ts":7}])");
    backend.selectThread("t2"); // (its copy is empty: the catch-up brings event 7)
    QTRY_VERIFY(text().contains("t2 says"));

    // the other view drops the copies (they're lean); the details view keeps whole ones
    backend.setShowDetails(true);
    QVERIFY(backend.m_history.isEmpty());
    asked.clear();
    backend.selectThread("t1");
    QVERIFY(backend.historyLoading());
    QTRY_VERIFY(!history("t1").isEmpty());
    QVERIFY(!history("t1").contains("lean=1"));
    QTRY_VERIFY(!backend.historyLoading());
    QVERIFY(backend.m_history.value("t1").events.value(1).toMap().value("payload").toMap().contains("output"));
    backend.selectThread("t2");
    asked.clear();
    backend.selectThread("t1"); // shown from its copy, at once
    QVERIFY(!backend.historyLoading());
    QTRY_VERIFY(history("t1").contains("since=3") && !history("t1").contains("lean=1"));
    backend.setShowDetails(false);
}

// A chat opens at its end, a page of its newest events (?last=), and reads further back a
// page at a time. Built up so, with live events arriving meanwhile, its transcript is the one
// the whole history at once makes, row for row, in the tidy and the details view. A server
// from before ?last= answers with the chat's start: the whole history is read, as it was.
void SwitchboardTests::chatHistoryPages() {
    const QVariantList all = coordinatorHistory(5300);
    const QVariantMap live{{"id", qint64(all.size() + 1)}, {"thread_id", "t1"}, {"type", "assistant_text"},
                           {"payload", QVariantMap{{"message_id", "live"}, {"text", "arrived while it read back"}}}, {"ts", qint64(1800000000000)}};
    for (const bool details : {false, true}) {
        MockGitHost host;
        serveHistory(host, all, false);
        Backend backend(host.url());
        backend.setShowDetails(details);
        backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"status", "idle"}});
        auto reads = [&] {
            QStringList out;
            for (const auto &r : host.log)
                if (r.path == "/threads/t1/events")
                    out << r.query;
            return out;
        };
        backend.selectThread("t1");
        QTRY_VERIFY(!backend.historyLoading());
        QCOMPARE(reads(), QStringList{details ? "last=500" : "lean=1&last=500"});
        QVERIFY(backend.historyOlder());
        QCOMPARE(backend.m_history.value("t1").events.size(), 500);
        QVERIFY(backend.m_chat.rowCount() > 20); // (about 180 rows of a long coordinator chat)
        const qint64 tailFirst = all.at(all.size() - 500).toMap().value("id").toLongLong();
        QCOMPARE(backend.m_chat.originAt(0) >= tailFirst, true);

        int pages = 1;
        while (backend.historyOlder()) {
            backend.loadOlderHistory();
            QVERIFY(backend.historyOlderLoading());
            backend.loadOlderHistory(); // (one page at a time)
            if (pages == 2)
                backend.handleEvent(live);
            QTRY_VERIFY(!backend.historyOlderLoading());
            ++pages;
        }
        QCOMPARE(pages, 11); // 5300 events, 500 a page
        QCOMPARE(reads().size(), 11);
        QVERIFY2(reads().last().endsWith("&before=" + QString::number(all.at(all.size() - 5000).toMap().value("id").toLongLong())), qPrintable(reads().last()));
        QVariantList whole = all;
        whole << live;
        if (!details)
            for (auto &v : whole)
                v = Backend::leanEvent(v.toMap());
        ChatModel once;
        once.setTidy(!details);
        once.load(whole);
        const QStringList got = rowsOf(backend.m_chat), want = rowsOf(once);
        for (int i = 0; i < std::max(got.size(), want.size()); ++i)
            if (got.value(i) != want.value(i))
                QFAIL(qPrintable(QString("row %1 (of %2/%3)\n got  %4\n want %5").arg(i).arg(got.size()).arg(want.size()).arg(got.value(i), want.value(i))));
        QCOMPARE(backend.m_history.value("t1").events.size(), whole.size());
        backend.loadOlderHistory(); // nothing before the first: not asked
        QCOMPARE(reads().size(), 11);
        backend.setShowDetails(false); // (a preference: the next test starts tidy)
    }
    { // a server without ?last=: the history from its start, 5000 a page, all of it
        MockGitHost host;
        serveHistory(host, all, true);
        Backend backend(host.url());
        backend.setShowDetails(false);
        backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"status", "idle"}});
        backend.selectThread("t1");
        QTRY_VERIFY(!backend.historyLoading());
        QVERIFY(!backend.historyOlder());
        QCOMPARE(backend.m_history.value("t1").events.size(), all.size());
        QCOMPARE(host.log.last().query, "lean=1&since=" + QString::number(all.at(4999).toMap().value("id").toLongLong()));
    }
}

// Opening a chat that takes a while shows its shape, breathing, after 150 ms (a quick one
// never does); scrolled near its top, the page before it joins above and the rows in sight
// don't move. Pictures with SB_SHOTS: the loading chat, the older page on its way.
void SwitchboardTests::chatPaneOpensAtItsEnd() {
    const QVariantList all = coordinatorHistory(1200);
    MockGitHost host;
    serveHistory(host, all, false);
    AppHarness h(host.url(), "dark", 1000, 720);
    h.backend.setShowDetails(false);
    for (const char *id : {"t1", "t2"})
        h.backend.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "p"}, {"kind", "orchestrator"}, {"status", "idle"}, {"title", "Coordinator"}});
    h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Demo"}}};
    h.backend.m_projectId = "p";
    QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
    QQuickItem *skeleton = itemsNamed(h.view.contentItem(), "transcriptSkeleton").value(0);
    QVERIFY(skeleton);
    QQuickItem *list = nullptr;
    std::function<void(QQuickItem *)> findList = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (!list && c->inherits("QQuickListView") && c->property("cacheBuffer").toInt() > 0)
                list = c;
            findList(c);
        }
    };
    findList(h.view.contentItem());
    QVERIFY(list);

    // a quick load: nothing but the chat
    qreal most = 0;
    h.backend.selectThread("t2");
    for (int i = 0; i < 30 && h.backend.historyLoading(); ++i) {
        QTest::qWait(10);
        most = std::max(most, skeleton->opacity());
    }
    QTest::qWait(250);
    most = std::max(most, skeleton->opacity());
    QCOMPARE(most, 0.0);

    // a slow one: the skeleton after 150 ms, gone when the chat is there (still loading past
    // the second the skeleton has to show)
    host.getDelayMs = 1200;
    h.backend.selectThread("t1");
    QTest::qWait(80);
    QCOMPARE(skeleton->opacity(), 0.0);
    QTRY_VERIFY_WITH_TIMEOUT(skeleton->opacity() > 0.99, 1000);
    QVERIFY(h.backend.historyLoading());
    h.shot("chat-loading-skeleton");
    QTRY_VERIFY_WITH_TIMEOUT(!h.backend.historyLoading(), 3000);
    QTRY_COMPARE(skeleton->opacity(), 0.0);
    QVERIFY(!skeleton->isVisible());
    QVERIFY(h.backend.historyOlder());
    const int tailRows = h.backend.m_chat.rowCount();

    // near the top: the page before it, the rows in sight staying put
    QTest::qWait(200);
    list->setProperty("atEnd", false);
    list->setProperty("latestPinned", false);
    list->setProperty("contentY", list->property("originY").toReal() + 4000);
    QTest::qWait(100);
    QVERIFY(!h.backend.historyOlderLoading());
    auto sight = [&] { // (origin, y in the view) of the rows in sight
        QList<std::pair<qint64, qreal>> out;
        const qreal y0 = list->property("contentY").toReal();
        for (int i = 0; i < h.backend.m_chat.rowCount(); ++i) {
            QQuickItem *it = nullptr;
            QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, it), Q_ARG(int, i));
            if (it && it->y() + it->height() > y0 && it->y() < y0 + list->height())
                out << std::pair{h.backend.m_chat.originAt(i), it->y() - y0};
        }
        return out;
    };
    host.getDelayMs = 800; // (the rows in sight are taken well before the page comes)
    list->setProperty("contentY", list->property("originY").toReal() + 300);
    QTRY_VERIFY(h.backend.historyOlderLoading());
    list->setProperty("contentY", list->property("originY").toReal() - list->property("topMargin").toReal());
    h.shot("chat-loading-older");
    list->setProperty("contentY", list->property("originY").toReal() + 300);
    QTest::qWait(50);
    const auto held = sight();
    QVERIFY(held.size() >= 3);
    QTRY_VERIFY_WITH_TIMEOUT(!h.backend.historyOlderLoading(), 3000);
    QTest::qWait(100);
    QVERIFY(h.backend.m_chat.rowCount() > tailRows);
    const auto after = sight();
    bool found = false;
    for (const auto &[origin, y] : held) {
        for (const auto &[o2, y2] : after)
            if (o2 == origin && origin > 0) {
                QVERIFY2(std::abs(y2 - y) <= 1, qPrintable(QString("row of event %1 moved from %2 to %3").arg(origin).arg(y).arg(y2)));
                found = true;
            }
        if (found)
            break;
    }
    QVERIFY(found);
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));

    // right to left: the user's bubbles at the left, the agent's lines from the right
    AppHarness rtl(host.url(), "dark", 1000, 720);
    rtl.backend.setShowDetails(false);
    rtl.backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "orchestrator"}, {"status", "idle"}});
    QVERIFY2(rtl.load("Item { LayoutMirroring.enabled: true; LayoutMirroring.childrenInherit: true;"
                      " ChatPane { anchors.fill: parent } }"), qPrintable(rtl.warnings.join("\n")));
    QQuickItem *sk = itemsNamed(rtl.view.contentItem(), "transcriptSkeleton").value(0);
    QVERIFY(sk);
    host.getDelayMs = 1200;
    rtl.backend.selectThread("t1");
    QTRY_VERIFY_WITH_TIMEOUT(sk->opacity() > 0.99, 1000);
    rtl.shot("chat-loading-skeleton-rtl");
    int bubbles = 0;
    for (QQuickItem *c : itemsNamed(sk, "skeletonBubble")) {
        if (!c->isVisible())
            continue;
        QVERIFY2(c->mapToItem(sk, QPointF(c->width() / 2, 0)).x() < sk->width() / 2, "a bubble at the right");
        ++bubbles;
    }
    QCOMPARE(bubbles, 2);
    QTRY_VERIFY_WITH_TIMEOUT(!rtl.backend.historyLoading(), 3000);
}

// A chat whose newest page makes no rows (a stopped agent's status, again and again): it
// reads back until it shows something, never the empty chat's welcome. A coordinator reads
// back to the user's last message, so its plan (teamPlan) has the helpers since.
void SwitchboardTests::chatReadsBackPastRowlessEvents() {
    QVariantList all;
    auto add = [&](const char *type, const QVariantMap &payload) {
        const qint64 id = all.size() + 1;
        all << QVariantMap{{"id", id}, {"thread_id", "t1"}, {"type", type}, {"payload", payload}, {"ts", 1700000000000 + id * 1000}};
    };
    add("user_message", {{"text", "Fix the flaky test"}});
    add("run_started", {});
    add("subagent_started", {{"child", "h1"}, {"title", "Helper 1"}, {"role", "coder"}, {"task", "fix it"}});
    add("assistant_text", {{"message_id", "m1"}, {"text", "A helper is on it."}});
    add("run_finished", {});
    while (all.size() < 1105)
        add("status", {{"status", "idle"}});
    for (const char *kind : {"agent", "orchestrator"}) {
        MockGitHost host;
        serveHistory(host, all, false);
        AppHarness h(host.url(), "dark", 1000, 720);
        h.backend.setShowDetails(false);
        h.backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", kind}, {"status", "idle"}, {"title", "Chat"}});
        h.backend.m_threads.insert("h1", QVariantMap{{"id", "h1"}, {"project_id", "p"}, {"parent_id", "t1"}, {"kind", "agent"}, {"status", "idle"}, {"title", "Helper 1"}});
        h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Demo"}}};
        h.backend.m_projectId = "p";
        QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
        QQuickItem *welcome = itemsNamed(h.view.contentItem(), "chatWelcome").value(0);
        QVERIFY(welcome);
        bool welcomed = false;
        h.backend.selectThread("t1");
        QVERIFY(h.backend.historyLoading() && !welcome->isVisible());
        QObject::connect(welcome, &QQuickItem::visibleChanged, welcome, [&] { welcomed |= welcome->isVisible(); });
        QTRY_VERIFY(!h.backend.historyLoading());
        QTRY_VERIFY_WITH_TIMEOUT(!h.backend.historyOlder() && !h.backend.historyOlderLoading(), 3000);
        QVERIFY2(h.backend.m_chat.rowCount() > 0, kind);
        QCOMPARE(h.backend.m_history.value("t1").events.size(), all.size()); // three pages
        QVERIFY(!welcome->isVisible());
        QVERIFY(!welcomed);
        const QVariantList plan = h.backend.teamPlan();
        QCOMPARE(plan.size(), 1);
        QCOMPARE(plan.first().toMap().value("id").toString(), QString("h1"));
        // the agents stand in as the plan: the ribbon counts them (switchboard-android: PlanRibbonTest)
        QQuickItem *status = itemsNamed(h.view.contentItem(), "planStatus").value(0);
        QVERIFY(status);
        QTRY_COMPARE(status->property("text").toString(), QString("0 of 1 agents done"));
        QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
    }
    for (const char *kind : {"agent", "orchestrator"}) { // no view: only a coordinator reads back
        MockGitHost host;
        serveHistory(host, all, false);
        Backend backend(host.url());
        backend.setShowDetails(false);
        backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"kind", kind}, {"status", "idle"}});
        backend.selectThread("t1");
        QTRY_VERIFY(!backend.historyLoading());
        QTRY_VERIFY(!backend.historyOlderLoading());
        const bool coordinator = QByteArray(kind) == "orchestrator";
        QCOMPARE(backend.m_history.value("t1").events.size(), coordinator ? all.size() : 500);
        QCOMPARE(backend.teamPlan().size(), coordinator ? 1 : 0);
    }
    { // a coordinator left while it reads back goes on when it's opened again
        MockGitHost host;
        serveHistory(host, all, false);
        host.getDelayMs = 100;
        Backend backend(host.url());
        backend.setShowDetails(false);
        backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"kind", "orchestrator"}, {"status", "idle"}});
        backend.m_threads.insert("t2", QVariantMap{{"id", "t2"}, {"kind", "agent"}, {"status", "idle"}});
        backend.selectThread("t1");
        QTRY_VERIFY(!backend.historyLoading());
        QVERIFY(backend.historyOlderLoading());
        backend.selectThread("t2");
        QTest::qWait(300);
        QCOMPARE(backend.m_history.value("t1").events.size(), 500);
        backend.selectThread("t1");
        QTRY_VERIFY(!backend.historyOlder() && !backend.historyOlderLoading());
        QCOMPARE(backend.m_history.value("t1").events.size(), all.size());
        QCOMPARE(backend.teamPlan().size(), 1);
    }
}

// A project whose main chat the app knows opens on it at once (no wait for POST /main,
// which still goes out once: it warms the chat up); the answer doesn't open it again. One
// the app doesn't know yet waits for it. openMain() likewise.
void SwitchboardTests::projectOpensOnItsKnownMainChat() {
    MockGitHost host;
    host.getDelayMs = 300;
    host.delayMs = 300;
    host.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "POST" && r.path == "/projects/p2/main")
            out = R"({"id":"m2","project_id":"p2","kind":"orchestrator"})";
        else if (r.method == "POST" && r.path == "/projects/p3/main")
            out = R"({"id":"m3","project_id":"p3","kind":"orchestrator","created":5})";
        else
            out = r.path.endsWith("/events") || r.path.endsWith("/pulls") || r.path.endsWith("/artifacts") ? "[]" : "{}";
        return true;
    };
    Backend backend(host.url());
    backend.m_projects = {QVariantMap{{"id", "p1"}}, QVariantMap{{"id", "p2"}}, QVariantMap{{"id", "p3"}}};
    backend.m_projectId = "p1";
    for (auto [id, pid, parent, created] : std::initializer_list<std::tuple<const char *, const char *, const char *, int>>{
             {"m1", "p1", "", 1}, {"m2", "p2", "", 2}, {"h2", "p2", "m2", 3}, {"m2b", "p2", "", 4}})
        backend.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", pid}, {"parent_id", parent}, {"kind", "orchestrator"}, {"created", created}});
    backend.m_threadId = "m1";
    auto posts = [&](const QString &path) {
        int n = 0;
        for (const auto &r : host.log)
            n += r.method == "POST" && r.path == path;
        return n;
    };

    backend.selectProject("p2");
    QCOMPARE(backend.m_threadId, QString("m2")); // (its first: the server's choice too)
    backend.selectThread("h2"); // the user moves on while main is out
    QTRY_COMPARE(posts("/projects/p2/main"), 1);
    QTest::qWait(400);
    QCOMPARE(backend.m_threadId, QString("h2"));

    backend.openMain();
    QCOMPARE(backend.m_threadId, QString("m2"));
    QTRY_COMPARE(posts("/projects/p2/main"), 2);

    backend.selectProject("p3"); // its main chat isn't known yet: the answer opens it
    QVERIFY(backend.m_threadId.isEmpty());
    QTRY_COMPARE(backend.m_threadId, QString("m3"));
    QCOMPARE(posts("/projects/p3/main"), 1);
}
