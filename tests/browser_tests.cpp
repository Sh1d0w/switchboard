#include "switchboard_tests.h"

// the last request's body to `path` (the app reads things again after an answer: the log's last isn't always it)
QJsonObject SwitchboardTests::bodyOf(const MockGitHost &host, const QString &method, const QString &path) {
    QJsonObject out;
    for (const auto &q : host.log)
        if (q.method == method && q.path == path) out = q.body;
    return out;
}

// ---- the browser (switchboard-core: docs/site/reference/client-contract.md, "Agents' browser", "The browser's live view") ----

// The action log's records: an object's fields of the contract's types only; anything else
// (not JSON, an array, a string, wrong types, a point off any frame) is skipped or dropped
// field by field; the page's words keep their markup as text, lose their control characters
// and are clipped; the log keeps the newest 500.
void SwitchboardTests::browserActionRecords() {
    bool ok = true;
    auto a = ScreenActions::parse(R"({"t":1765800000000,"kind":"click","text":"Sign in","x":412.5,"y":300,"by":"agent"})", &ok);
    QVERIFY(ok);
    QCOMPARE(a.t, qint64(1765800000000));
    QCOMPARE(a.kind, QString("click"));
    QCOMPARE(a.text, QString("Sign in"));
    QVERIFY(a.hasPoint());
    QCOMPARE(a.x, 412.5);
    for (const QByteArray &bad : {QByteArray("not json"), QByteArray("[1,2,3]"), QByteArray("\"click\""), QByteArray("42"), QByteArray()}) {
        ScreenActions::parse(bad, &ok);
        QVERIFY2(!ok, bad.constData());
    }
    // wrong types: dropped one by one, the rest kept
    a = ScreenActions::parse(R"({"t":"yesterday","kind":7,"text":{"a":1},"url":["x"],"x":"12","y":-4,"by":true})", &ok);
    QVERIFY(ok);
    QCOMPARE(a.t, qint64(0));
    QVERIFY(a.kind.isEmpty() && a.text.isEmpty() && a.url.isEmpty() && a.by.isEmpty());
    QVERIFY(!a.hasPoint());
    a = ScreenActions::parse(R"({"kind":"click","x":10,"y":1e300})", &ok);
    QVERIFY(!a.hasPoint()); // (a point off any frame: none)
    // markup stays text; line breaks and control characters are spaces; a long one is clipped
    a = ScreenActions::parse(QJsonDocument(QJsonObject{{"kind", "click"}, {"text", "<b>Pay</b>\n<img src=x onerror=alert(1)>\x01" + QString(QChar(0x202e))}}).toJson(), &ok);
    QCOMPARE(a.text, QString("<b>Pay</b> <img src=x onerror=alert(1)>"));
    a = ScreenActions::parse(QJsonDocument(QJsonObject{{"kind", "navigate"}, {"url", QString(5000, 'a')}}).toJson(), &ok);
    QCOMPARE(a.url.size(), ScreenActions::maxText + 1);
    QVERIFY(a.url.endsWith(QChar(0x2026)));
    // the log keeps the newest 500, in order
    ScreenActions log;
    QList<ScreenActions::Action> many;
    for (int i = 0; i < 620; ++i) {
        ScreenActions::Action x;
        x.t = i;
        x.kind = "scroll";
        many << x;
    }
    log.append(many.mid(0, 300));
    log.append(many.mid(300));
    QCOMPARE(log.count(), ScreenActions::cap);
    QCOMPARE(log.at(0).t, qint64(120));
    QCOMPARE(log.at(log.count() - 1).t, qint64(619));
    QCOMPARE(log.get(0).value("kind").toString(), QString("scroll"));
    QVERIFY(!log.get(0).contains("x")); // (no point: no x)
    log.clear();
    QCOMPARE(log.count(), 0);
}

// A browser's live view from a server: its own route (and the client header), M's address,
// title and tabs, the action log (the backlog, then each as it comes; garbage and unknown
// records skipped), the last click while its frame is the newest (gone on a new page, or a
// frame more than 5 s after it), a reconnect that replaces the log instead of doubling it,
// the browser's own refusal words, and the end a machine that can't cast the page yet sends.
void SwitchboardTests::browserScreenStream() {
    const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
    ScreenServer srv;
    srv.onOpen = [&](QTcpSocket *s) {
        ScreenServer::send(s, browserMeta("http://localhost:3000/checkout", "Checkout", 2, 1)
                                  + browserAction({{"t", double(t0 - 9000)}, {"kind", "navigate"}, {"url", "http://localhost:3000/checkout"}})
                                  + screenRecord('A', "not json") + screenRecord('A', "[\"click\"]")
                                  + browserAction({{"t", double(t0 - 2000)}, {"kind", "click"}, {"text", "Your details"}, {"x", 40}, {"y", 30}})
                                  + screenRecord('C', R"({"held":false})") + screenRecord('Z', "a later record")
                                  + browserAction({{"t", double(t0 - 1000)}, {"kind", "type"}, {"text", "typed 16 characters into #email"}})
                                  + screenFrameAt(Qt::white, 160, 100, t0),
                           13);
    };
    LightTheme light;
    QmlHarness h(400, 300, srv.url());
    h.view.rootContext()->setContextProperty("theme", light.theme.get());
    QVERIFY2(h.load("import QtQuick\nimport Switchboard\nRectangle { color: Ui.bg; property bool on: true;"
                    " DeviceScreen { objectName: \"dev\"; anchors.fill: parent; server: backend; kind: \"browser\"; threadId: \"th\"; active: parent.on } }"),
             qPrintable(h.warnings.join("\n")));
    auto *dev = qobject_cast<DeviceScreen *>(h.find("dev"));
    QVERIFY(dev);
    dev->retryDelays = {50, 50, 50};
    dev->clickHoldMs = 600000; // (here a click goes by the frames' clock)
    QTRY_COMPARE(dev->state(), QString("live"));
    QTRY_COMPARE(dev->frames(), 1);
    QVERIFY2(srv.heads[0].startsWith("GET /api/v1/threads/th/resources/browser/screen HTTP/1.1"), srv.heads[0].constData());
    QVERIFY(srv.heads[0].contains("Switchboard-Client-Api: " + QByteArray::number(Backend::clientApi)));
    QCOMPARE(dev->meta().value("url").toString(), QString("http://localhost:3000/checkout"));
    QCOMPARE(dev->meta().value("tabs").toInt(), 2);
    ScreenActions &log = dev->actionLog();
    QCOMPARE(log.count(), 3); // (the garbage and the unknown records skipped)
    QCOMPARE(log.at(0).kind, QString("navigate"));
    QCOMPARE(log.at(1).text, QString("Your details"));
    QCOMPARE(log.at(2).text, QString("typed 16 characters into #email"));
    // the click, 2 s before the newest frame: ringed
    QCOMPARE(dev->lastClick().value("x").toDouble(), 40.0);
    QCOMPARE(dev->lastClick().value("seq").toInt(), log.at(1).seq);
    // a frame 6 s after it: the click is old news
    QTcpSocket *s = srv.last();
    ScreenServer::send(s, screenFrameAt(Qt::white, 160, 100, t0 + 4500), 9);
    QTRY_VERIFY(dev->lastClick().isEmpty());
    // a new click, then another page: its ring goes with the page
    ScreenServer::send(s, browserAction({{"t", double(t0 + 4600)}, {"kind", "click"}, {"text", "Pay"}, {"x", 100}, {"y", 80}}));
    QTRY_COMPARE(dev->lastClick().value("x").toDouble(), 100.0);
    QCOMPARE(log.count(), 4);
    // on a still page (no more frames) it goes by this clock
    dev->clickHoldMs = 1;
    ScreenServer::send(s, browserAction({{"t", double(t0 + 4600)}, {"kind", "click"}, {"text", "Pay"}, {"x", 100}, {"y", 80}}));
    QTRY_COMPARE(log.count(), 5);
    QTRY_VERIFY(dev->lastClick().isEmpty());
    dev->clickHoldMs = 600000;
    ScreenServer::send(s, browserAction({{"t", double(t0 + 4600)}, {"kind", "click"}, {"text", "Pay"}, {"x", 100}, {"y", 80}}));
    QTRY_COMPARE(dev->lastClick().value("seq").toInt(), log.at(5).seq);
    ScreenServer::send(s, browserMeta("http://localhost:3000/done", "Thanks", 2, 1, 160, 100, 2));
    QTRY_VERIFY(dev->lastClick().isEmpty());
    // a backlog's click long before the newest frame never rings
    ScreenServer::send(s, screenFrameAt(Qt::white, 160, 100, t0 + 20000) + browserAction({{"t", double(t0 + 5000)}, {"kind", "click"}, {"x", 1}, {"y", 1}}));
    QTRY_COMPARE(log.count(), 7);
    QVERIFY(dev->lastClick().isEmpty());
    // the connection goes without E: the next one's backlog replaces the log (never doubled)
    dev->clickHoldMs = 1000; // (its click is 2 s old: no news)
    QSignalSpy marked(dev, &DeviceScreen::lastClickChanged);
    s->disconnectFromHost();
    QTRY_COMPARE(int(srv.heads.size()), 2);
    QTRY_COMPARE(dev->state(), QString("live"));
    QTRY_COMPARE(log.count(), 3);
    // a still page's reconnect: its frame is as old as the click before it, neither is news
    QTRY_COMPARE(dev->frames(), 4);
    srv.last()->disconnectFromHost();
    QTRY_COMPARE(int(srv.heads.size()), 3);
    QTRY_COMPARE(dev->frames(), 5);
    QCOMPARE(log.count(), 3);
    QCOMPARE(marked.size(), 0);
    // the browser's own words for a refusal
    QCOMPARE(DeviceScreen::words(409, "the browser isn't running", "browser"), QString("The browser isn't running. The agent starts it when it opens a page."));
    QCOMPARE(DeviceScreen::words(404, "this chat has no such resource", "browser"), QString("This chat has no browser now."));
    QCOMPARE(DeviceScreen::words(429, "", "browser"), QString("4 are watching already."));
    srv.status = 409;
    dev->restart();
    QTRY_COMPARE(dev->status(), 409);
    QCOMPARE(dev->message(), QString("The browser isn't running. The agent starts it when it opens a page."));
    // a machine that can't cast the page yet: one E, its reason, and no retry
    srv.status = 200;
    srv.onOpen = [](QTcpSocket *s) {
        ScreenServer::send(s, screenRecord('E', R"({"reason":"the browser's live view isn't available on this machine yet","by":"error"})"));
        s->disconnectFromHost();
    };
    const int asked = int(srv.heads.size());
    dev->restart();
    QTRY_COMPARE(dev->state(), QString("ended"));
    QCOMPARE(dev->message(), QString("the browser's live view isn't available on this machine yet"));
    QCOMPARE(dev->endedBy(), QString("error"));
    QTest::qWait(300);
    QCOMPARE(int(srv.heads.size()), asked + 1);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The browser's viewer window: whose browser (the chat, Chrome, the shape, the machine), the
// address line from M (its address, its title as plain text even with markup in it, the tabs),
// the page with the last click ringed, the action log beside it in the log's words (the page's
// words as plain text), the memory in the foot and Stop browser, sent once to the browser's
// own route; and the end a machine that can't cast the page sends, said in place of the page.
void SwitchboardTests::browserViewerWindow() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString markup = "<b>Harbor</b> Lights &amp; <i>Checkout</i> <img src=\"x\">";
    ScreenServer srv;
    srv.onOpen = [&](QTcpSocket *s) {
        QByteArray recs = browserMeta("http://localhost:3000/checkout", markup, 3, 2, 1280, 800);
        const QList<QJsonObject> acts{
            {{"t", double(now - 9000)}, {"kind", "navigate"}, {"text", "went to http://localhost:3000/checkout"}, {"url", "http://localhost:3000/checkout"}},
            {{"t", double(now - 7000)}, {"kind", "click"}, {"text", "clicked 'Your details'"}, {"x", 300}, {"y", 210}},
            {{"t", double(now - 6000)}, {"kind", "type"}, {"text", "typed 16 characters into #email"}},
            {{"t", double(now - 5000)}, {"kind", "shot"}},
            {{"t", double(now - 4500)}, {"kind", "blocked"}, {"text", "blocked fonts.example-cdn.com · not in the allowlist"}},
            {{"t", double(now - 4000)}, {"kind", "script"}, {"text", "3 scripts run"}},
            {{"t", double(now - 3000)}, {"kind", "key"}, {"text", "pressed Enter ×2"}},
            {{"t", double(now - 2500)}, {"kind", "dance"}, {"text", "<a href=\"x\">a later kind</a>"}},
            {{"t", double(now - 2000)}, {"kind", "more"}, {"text", "…and 12 more"}},
            {{"t", double(now - 1000)}, {"kind", "click"}, {"by", "user"}, {"text", "clicked 'Sign in'"}, {"x", 900}, {"y", 560}},
        };
        for (const auto &a : acts)
            recs += browserAction(a);
        QImage page(1280, 800, QImage::Format_RGB32);
        page.fill(QColor("#f4f1ea"));
        {
            QPainter p(&page);
            p.fillRect(0, 0, 1280, 64, QColor("#1f2a44"));
            p.setPen(Qt::white);
            QFont f = p.font();
            f.setPixelSize(22);
            p.setFont(f);
            p.drawText(40, 40, "Harbor Lights");
            p.setPen(QColor("#1f2a44"));
            f.setPixelSize(30);
            p.setFont(f);
            p.drawText(80, 150, "Your details");
            for (int i = 0; i < 3; ++i)
                p.fillRect(80, 190 + i * 80, 560, 48, QColor("#ffffff")), p.drawRect(80, 190 + i * 80, 560, 48);
            p.fillRect(760, 190, 420, 300, QColor("#ffffff"));
            p.fillRect(820, 520, 300, 70, QColor("#e0a526"));
            p.drawText(900, 565, "Sign in");
        }
        QByteArray jpeg;
        QBuffer buf(&jpeg);
        buf.open(QIODevice::WriteOnly);
        page.save(&buf, "JPEG", 85);
        char t[8];
        qToBigEndian<quint64>(quint64(now), t);
        recs += screenRecord('F', QByteArray(t, 8) + jpeg);
        ScreenServer::send(s, recs, 4096);
    };
    QmlHarness h(200, 200, srv.url());
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Checkout flow tests"}, {"status", "running"}});
    h.backend.m_machines = {QVariantMap{{"id", "m1"}, {"name", "gmktec"}, {"capability", QVariantMap{{"browser", QVariantMap{{"tier", "browser"}, {"limit", 0}}}}}}};
    h.backend.handleEvent(resourceEv(browserRes("th", "running", now, 2)));
    h.backend.setEngine(h.view.engine());
    QVERIFY(h.load("import QtQuick\nItem {}"));
    QQmlComponent c(h.view.engine(), QUrl("qrc:/DeviceViewer.qml"));
    std::unique_ptr<QObject> o(c.createWithInitialProperties({{"threadId", "th"}, {"kind", "browser"}}, h.view.rootContext()));
    QVERIFY2(o, qPrintable(c.errorString()));
    auto *w = qobject_cast<QQuickWindow *>(o.get());
    QVERIFY(w);
    QCOMPARE(w->objectName(), QString("browserViewer"));
    w->resize(1180, 760);
    w->findChild<DeviceScreen *>("deviceScreen")->clickHoldMs = 600000; // (however long the test takes)
    w->show();
    QVERIFY(QTest::qWaitForWindowExposed(w));
    auto shown = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(w->contentItem(), name))
            if (t->isVisible()) out << t->property("text").toString();
        return out.join("|");
    };
    QTRY_COMPARE(srv.open(), 1);
    QCOMPARE(w->title(), QString("Browser · Checkout flow tests"));
    QCOMPARE(shown("deviceViewerWhat"), QString("Chrome 159 · Desktop · 1280×800 · on gmktec"));
    QTRY_COMPARE(shown("browserViewerState"), QString("Live"));
    QVERIFY(itemsNamed(w->contentItem(), "browserViewOnly").value(0)->isVisible());
    QCOMPARE(shown("deviceViewerViewersText"), QString("2 watching"));
    QCOMPARE(shown("browserUrlHost") + shown("browserUrl"), QString("http://localhost:3000/checkout"));
    QCOMPARE(shown("browserTabsText"), QString("3 tabs"));
    // the page's title, markup and all, as text: never rich text
    QCOMPARE(shown("browserTitle"), markup);
    for (QQuickItem *t : itemsNamed(w->contentItem(), "browserTitle"))
        QCOMPARE(t->property("textFormat").toInt(), int(Qt::PlainText));
    auto *dev = qobject_cast<DeviceScreen *>(w->findChild<QObject *>("deviceScreen"));
    QVERIFY(dev);
    QTRY_COMPARE(dev->frames(), 1);
    // the log, in its words; an unknown kind's text as it is (as text)
    QTRY_COMPARE(itemsNamed(w->contentItem(), "browserActionText").size(), 10);
    QStringList words;
    for (QQuickItem *t : itemsNamed(w->contentItem(), "browserActionText")) {
        words << t->property("text").toString();
        QCOMPARE(t->property("textFormat").toInt(), int(Qt::PlainText));
    }
    QCOMPARE(words, (QStringList{"went to http://localhost:3000/checkout", "clicked 'Your details'", "typed 16 characters into #email", "took a screenshot",
                                 "blocked fonts.example-cdn.com · not in the allowlist", "3 scripts run", "pressed Enter ×2", "<a href=\"x\">a later kind</a>", "…and 12 more",
                                 "A viewer clicked 'Sign in'"}));
    QCOMPARE(shown("browserActionsMode"), QString("Watching"));
    QVERIFY(!itemsNamed(w->contentItem(), "browserActionsEmpty").value(0)->isVisible());
    // the last click, ringed where it was on the picture
    QQuickItem *ring = itemsNamed(w->contentItem(), "browserClickRing").value(0);
    QTRY_VERIFY(ring && ring->isVisible());
    const QRectF pic = dev->picture();
    const QPointF centre = ring->mapToItem(dev, QPointF(ring->width() / 2, ring->height() / 2));
    QVERIFY2(qAbs(centre.x() - (pic.x() + 900 * pic.width() / 1280)) < 1.5 && qAbs(centre.y() - (pic.y() + 560 * pic.height() / 800)) < 1.5,
             qPrintable(QString("%1,%2 in %3,%4 %5x%6").arg(centre.x()).arg(centre.y()).arg(pic.x()).arg(pic.y()).arg(pic.width()).arg(pic.height())));
    QCOMPARE(shown("deviceViewerMemory"), QString("412 MB of 2.0 GB"));
    QCOMPARE(itemsNamed(w->contentItem(), "deviceViewerStop").value(0)->property("text").toString(), QString("Stop browser"));
    // its machine doesn't offer take control (capability.browser.control): no button
    for (QQuickItem *t : itemsNamed(w->contentItem(), "browserTakeControl"))
        QVERIFY(!t->isVisible());
    if (!qEnvironmentVariableIsEmpty("SB_SHOTS")) {
        QTest::qWait(500);
        w->grabWindow().save(qEnvironmentVariable("SB_SHOTS") + "/browser-viewer.png");
    }
    // Stop browser: once, to the browser's route
    QVERIFY(QMetaObject::invokeMethod(w, "stopDevice"));
    QVERIFY(QMetaObject::invokeMethod(w, "stopDevice"));
    QTRY_VERIFY(!w->property("stopping").toBool());
    QTest::qWait(150);
    int stops = 0;
    for (const QByteArray &hd : srv.heads)
        stops += hd.startsWith("POST /api/v1/threads/th/resources/browser/stop ");
    QCOMPARE(stops, 1);
    // the browser stops while watched: its reason, said as the browser's
    ScreenServer::send(srv.last(), screenRecord('E', R"({"reason":"not used for 5 minutes","by":"idle"})"));
    QTRY_COMPARE(shown("deviceViewerNoticeText"), QString("The browser stopped: not used for 5 minutes."));
    QCOMPARE(shown("browserViewerState"), QString("Ended"));
    // a machine that can't cast the page yet: its reason in place of the page
    srv.onOpen = [](QTcpSocket *s) { ScreenServer::send(s, screenRecord('E', R"({"reason":"the browser's live view isn't available on this machine yet","by":"error"})")); };
    QVERIFY(QMetaObject::invokeMethod(dev, "restart"));
    QTRY_COMPARE(shown("deviceViewerNoticeText"), QString("The browser's live view isn't available on this machine yet."));
    if (!qEnvironmentVariableIsEmpty("SB_SHOTS")) {
        QTest::qWait(400);
        w->grabWindow().save(qEnvironmentVariable("SB_SHOTS") + "/browser-viewer-not-available.png");
    }
    w->close();
    QTRY_COMPARE(srv.open(), 0);
    o.reset();
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A browser in the chat's list: "Browser" and its Chrome, what it is (its shape, its memory),
// when it stops, who watches, Watch (which asks for the browser's viewer); the user's own Stop
// reads "Stopped by you", with Start while its chat runs (the browser's start route); one the
// idle stop took reads "Stopped"; failed, the reason; getting ready, the browser's steps; the
// words of several kinds at once, and a failed browser's Set up again only when its machine's
// root failed.
void SwitchboardTests::browserResourceRows() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "POST") { out = R"({"ok":true})"; return true; }
        return false;
    };
    QmlHarness h(600, 1000, host.url());
    h.backend.m_machines = {QVariantMap{{"id", "m1"}, {"name", "gmktec"}, {"capability", QVariantMap{{"browser", QVariantMap{{"tier", "browser"}, {"limit", 0}}}}}}};
    h.backend.m_threadId = "th";
    for (const char *t : {"th", "t2", "t3", "t4", "t5"})
        h.backend.m_threads.insert(t, QVariantMap{{"id", t}, {"project_id", "pj"}, {"title", QString("Chat ") + t}, {"status", QString(t) == "t5" ? "done" : "running"}});
    h.backend.handleEvent(resourceEv(browserRes("th", "running", now, 2)));
    h.backend.handleEvent(resourceEv(browserRes("t2", "stopped", now, 0, true)));
    h.backend.handleEvent(resourceEv(browserRes("t3", "stopped", now)));
    h.backend.handleEvent(resourceEv(browserRes("t4", "failed", now)));
    h.backend.handleEvent(resourceEv(browserRes("t5", "preparing", now)));
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Layouts\nimport Switchboard\nRectangle { color: Ui.bg;"
                    " ColumnLayout { x: 20; y: 12; width: parent.width - 40; spacing: 6;"
                    "  Repeater { model: backend.resources.slice().sort((a, b) => a.thread_id < b.thread_id ? -1 : 1);"
                    "   ResourceRow { required property var modelData; objectName: \"row-\" + modelData.thread_id; Layout.fillWidth: true; r: modelData } }"
                    "  ResourceCard { objectName: \"card\"; Layout.fillWidth: true; Layout.preferredHeight: height; threadId: \"t5\"; animated: false; after: 0 } } }"),
             qPrintable(h.warnings.join("\n")));
    auto rowText = [&](const char *row, const char *name) {
        QQuickItem *r = itemsNamed(h.view.contentItem(), row).value(0);
        QStringList out;
        for (QQuickItem *t : itemsNamed(r, name))
            if (t->isVisible()) out << t->property("text").toString();
        return out.join("|");
    };
    auto button = [&](const char *row, const char *name) { return itemsNamed(itemsNamed(h.view.contentItem(), row).value(0), name).value(0); };
    QCOMPARE(rowText("row-th", "resourceTitle"), QString("Browser"));
    QCOMPARE(rowText("row-th", "resourceTitleDetail"), QString("Chrome 159"));
    QVERIFY2(rowText("row-th", "resourceState").startsWith("Running · 2:0"), qPrintable(rowText("row-th", "resourceState")));
    QCOMPARE(rowText("row-th", "resourceHolds"), QString("Desktop · 1280×800 · 412 MB of 2.0 GB"));
    QCOMPARE(rowText("row-th", "resourceDisk"), QString("Disk 38 MB · shares 1.0 GB"));
    QCOMPARE(rowText("row-th", "resourceStops"), QString("Stops after 5 min without use, or with its chat"));
    QCOMPARE(rowText("row-th", "resourceViewersText"), QString("2 watching"));
    QVERIFY(button("row-th", "resourceWatch")->isVisible());
    QVERIFY(!button("row-th", "resourceStart")->isVisible());
    QSignalSpy watch(&h.backend, &Backend::browserWatchRequested);
    QSignalSpy device(&h.backend, &Backend::deviceWatchRequested);
    h.click(button("row-th", "resourceWatch"));
    QTRY_COMPARE(watch.size(), 1);
    QCOMPARE(watch[0][0].toString(), QString("th"));
    QCOMPARE(device.size(), 0);
    // the user's own Stop holds: "Stopped by you", and Start while the chat runs
    QCOMPARE(rowText("row-t2", "resourceState"), QString("Stopped by you"));
    QCOMPARE(rowText("row-t2", "resourceStops"), QString("Stopped 3 min ago: you stopped it. Disk kept: 38 MB"));
    QVERIFY(button("row-t2", "resourceStart")->isVisible());
    QVERIFY(!button("row-t2", "resourceWatch")->isVisible());
    QCOMPARE(rowText("row-t3", "resourceState"), QString("Stopped"));
    QCOMPARE(rowText("row-t3", "resourceStops"), QString("Stopped 3 min ago: not used for 5 minutes. Disk kept: 38 MB"));
    h.click(button("row-t2", "resourceStart"));
    QTRY_COMPARE(host.count("POST", "/threads/t2/resources/browser/start"), 1);
    QVERIFY(button("row-t2", "resourceStart")->property("busy").toBool()); // (until its row changes)
    QVERIFY(!button("row-t2", "resourceFree")->property("busy").toBool()); // (only Start turns)
    // failed: the reason, no Set up again (the cause isn't the machine's); then its root failed there: Set up again
    QCOMPARE(rowText("row-t4", "resourceState"), QString("Couldn't start"));
    QCOMPARE(rowText("row-t4", "resourceStops"), QString("Chrome used all of its 2 GB of memory"));
    QVERIFY(!button("row-t4", "resourceSetup")->isVisible());
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "browser-root"}, {"kind", "browser-root"}, {"machine_id", "m1"}, {"state", "failed"},
                                                                                 {"reason", "Docker isn't there to build the browser"}}}});
    QTRY_VERIFY(button("row-t4", "resourceSetup")->isVisible());
    h.click(button("row-t4", "resourceSetup"));
    QTRY_COMPARE(host.count("POST", "/machines/m1/resources/setup"), 1);
    QCOMPARE(bodyOf(host, "POST", "/machines/m1/resources/setup"), (QJsonObject{{"kind", "browser"}}));
    // getting ready: the download and its bar; the first use's card in the browser's steps
    QVERIFY2(rowText("row-t5", "resourcePrep").startsWith("Downloading Chrome 159 · 50 of 160 MB"), qPrintable(rowText("row-t5", "resourcePrep")));
    QTRY_VERIFY(itemsNamed(h.view.contentItem(), "card").value(0)->property("shown").toBool());
    QCOMPARE(rowText("card", "resourceCardTitle"), QString("Getting the browser ready on gmktec"));
    QCOMPARE(rowText("card", "resourceCardStep"), QString("Browser root (once per machine)|Chrome download|Starting the browser"));
    h.shot("browser-resource-rows");
    // the chip counts it; several kinds' words
    QCOMPARE(h.eval(h.view.rootObject(), "Res.chipTip(backend.chatResources(\"th\", false))").toString(),
             QString("1 running · 412 MB memory"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.countsLine(backend.resources)").toString(), QString("3 browsers"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.kindsWord(['docker', 'android', 'browser'])").toString(), QString("Docker + 2"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.kindsWord(['docker', 'browser'])").toString(), QString("Docker + browser"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.kindIcon('browser')").toString(), QString("app-window"));
    // a shape it doesn't know, or none: its size only
    QCOMPARE(h.eval(h.view.rootObject(), "Res.browserWhat({shape: '', width: 1024, height: 768})").toString(), QString("1024×768"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.browserWhat({shape: 'kiosk', width: 1920, height: 1080, webgl: true})").toString(), QString("1920×1080 · WebGL"));
    // a user holds it (detail.control "user"): the rows say so
    QCOMPARE(h.eval(h.view.rootObject(), "Res.browserWhat({shape: 'desktop', width: 1280, height: 800, control: 'user'})").toString(), QString("Desktop · 1280×800 · in control"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.browserWhat({shape: 'desktop', width: 1280, height: 800, control: ''})").toString(), QString("Desktop · 1280×800"));
    // the log's lines: the server's whole line as it is (client-contract.md: A's `text`); its kind's
    // words where it has none; the user's own ("You …") and another viewer's ("A viewer …")
    const QList<std::pair<QString, QString>> lines{
        {"Res.actionWords('click', '', \"double-clicked 'Pay now'\", '')", "double-clicked 'Pay now'"},
        {"Res.actionWords('click', '', 'Pay now', '')", "Pay now"},
        {"Res.actionWords('click', '', '', '')", "clicked"},
        {"Res.actionWords('key', '', 'pressed Escape', '')", "pressed Escape"},
        {"Res.actionWords('scroll', '', 'scrolled down', '')", "scrolled down"},
        {"Res.actionWords('shot', '', '2 screenshots taken', '')", "2 screenshots taken"},
        {"Res.actionWords('navigate', '', '', 'https://example.com/a')", "went to https://example.com/a"},
        {"Res.actionWords('blocked', '', 'blocked cdn.example.com · not in the allowlist', '')", "blocked cdn.example.com · not in the allowlist"},
        {"Res.actionWords('download', '', 'started a download: report.pdf', '')", "started a download: report.pdf"},
        {"Res.actionWords('tab', '', 'closed a tab: Checkout', '')", "closed a tab: Checkout"},
        {"Res.actionWords('dialog', '', 'the page said: Saved', '')", "the page said: Saved"},
        {"Res.actionWords('more', '', '…and 12 more', '')", "…and 12 more"},
        {"Res.actionWords('zoom', '', 'zoomed to 150%', '')", "zoomed to 150%"},
        {"Res.actionWords('click', 'user', \"clicked 'Pay now'\", '')", "A viewer clicked 'Pay now'"},
        {"Res.actionWords('type', 'you', \"typed into 'Email'\", '')", "You typed into 'Email'"},
        {"Res.actionWords('dance', '', '', '')", "dance"},
    };
    for (const auto &[js, want] : lines)
        QCOMPARE(h.eval(h.view.rootObject(), js).toString(), want);
    // each kind's tiers: a device's and a browser's own aren't read as none (an unknown one is)
    QCOMPARE(h.eval(h.view.rootObject(), "Res.capOf({android: {tier: 'device'}}, 'android').tier").toString(), QString("device"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.capOf({browser: {tier: 'browser'}}, 'browser').tier").toString(), QString("browser"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.capOf({browser: {tier: 'gpu'}}, 'browser').tier").toString(), QString("none"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.capOf({docker: {tier: 'vm'}}, 'browser').tier").toString(), QString());
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Project settings → Docker & devices: the Browser row (the server's default until set, PATCH
// at once, "Use the default"), its shape and WebGL, Prepare now, and each machine's root for
// it, live; where it can't run, why, with the AppArmor profile's words before its Set up, or
// the how-to and Check again; a machine on an older Switchboard says to update it.
void SwitchboardTests::browserProjectSection() {
    QJsonObject project{{"id", "pj"}, {"name", "Harbor Lights"}, {"docker", "on"}, {"android", ""}, {"browser", "on"}, {"browser_default", true}, {"browser_shape", ""}, {"browser_webgl", false}};
    QJsonObject patched;
    const QJsonObject bcap{{"tier", "browser"}, {"limit", 0}, {"chrome", "159.0.8154.59"}, {"control", false}};
    QJsonArray machines{QJsonObject{{"machine_id", "m1"}, {"machine", "atlas"}, {"online", true},
                                    {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}}}, {"browser", bcap}}}, {"prepared", QJsonObject{{"docker", "ready"}, {"browser", "missing"}}}},
                        QJsonObject{{"machine_id", "m2"}, {"machine", "pier"}, {"online", true},
                                    {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}}},
                                                               {"browser", QJsonObject{{"tier", "none"}, {"reason", "Chrome's sandbox needs user namespaces, and AppArmor restricts them here"},
                                                                                       {"fix", "apparmor"}, {"docs", "https://example.com/how-to#what-a-machine-needs"}, {"limit", 0}}}}},
                                    {"prepared", QJsonObject{{"docker", "ready"}}}},
                        QJsonObject{{"machine_id", "m3"}, {"machine", "old-nuc"}, {"online", true},
                                    {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}}}}}, {"prepared", QJsonObject{{"docker", "ready"}}}}};
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/projects/pj/resources") {
            out = QJsonDocument(QJsonObject{{"resources", QJsonArray{}}, {"shared", QJsonArray{}}, {"machines", machines}}).toJson(QJsonDocument::Compact);
            return true;
        }
        if (r.method == "GET" && r.path == "/resources/setup") {
            out = QJsonDocument(QJsonObject{{"browser", QJsonObject{{"on", true}, {"chrome", "159.0.8154.59"}, {"memory_gb", 2}, {"disk_gb", 2}, {"idle_quiet_min", 5},
                                                                    {"shapes", QJsonArray{QJsonObject{{"id", "desktop"}, {"width", 1280}, {"height", 800}},
                                                                                          QJsonObject{{"id", "laptop"}, {"width", 1440}, {"height", 900}},
                                                                                          QJsonObject{{"id", "tablet"}, {"width", 820}, {"height", 1180}}}},
                                                                    {"machines", QJsonArray{}}}}}).toJson(QJsonDocument::Compact);
            return true;
        }
        if (r.method == "PATCH" && r.path == "/projects/pj") {
            patched = r.body;
            for (auto it = r.body.begin(); it != r.body.end(); ++it) project[it.key()] = it.value();
            if (r.body.contains("browser")) {
                project["browser_default"] = r.body.value("browser").toString().isEmpty();
                if (r.body.value("browser").toString().isEmpty()) project["browser"] = "on";
            }
            out = "{}";
            return true;
        }
        if (r.method == "GET" && r.path == "/projects/pj") { out = QJsonDocument(QJsonObject{{"project", project}}).toJson(QJsonDocument::Compact); return true; }
        if (r.method == "POST" && r.path == "/projects/pj/resources/browser/prepare") { out = R"({"machines":["m1"]})"; return true; }
        if (r.method == "POST") { out = R"({"ok":true})"; return true; }
        return false;
    };
    QmlHarness h(900, 1150, host.url());
    h.backend.m_machines = {QVariantMap{{"id", "m1"}, {"name", "atlas"}, {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}, {"browser", bcap.toVariantMap()}}}}};
    h.backend.m_project = project.toVariantMap();
    h.backend.m_projectId = "pj";
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nimport Switchboard\nRectangle { width: 900; height: 1150; color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " ProjectResources { objectName: \"sec\"; x: 32; y: 14; width: parent.width - 64; active: true } }"),
             qPrintable(h.warnings.join("\n")));
    auto lines = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(h.view.contentItem(), name))
            if (t->isVisible()) out << t->property("text").toString();
        return out;
    };
    auto item = [&](const char *name) { return itemsNamed(h.view.contentItem(), name).value(0); };
    QTRY_VERIFY(item("projectBrowserRow") && item("projectBrowserRow")->isVisible());
    QVERIFY(item("projectBrowserSwitch")->property("checked").toBool()); // (on by default)
    QVERIFY2(h.texts().contains("On (default)."), qPrintable(h.texts()));
    QVERIFY(!item("projectBrowserDefault")->isVisible());
    QTRY_COMPARE(item("projectBrowserShape")->property("model").toStringList(),
                 (QStringList{"Desktop · 1280×800 (default)", "Laptop · 1440×900", "Tablet · 820×1180"}));
    QCOMPARE(item("projectBrowserShape")->property("currentIndex").toInt(), 0);
    QVERIFY(!item("projectBrowserWebgl")->property("checked").toBool());
    // each machine: not prepared yet; AppArmor's words before its Set up; an older Switchboard
    QTRY_COMPARE(lines("browserReadinessLine"), (QStringList{"Browser: not prepared (the first agent to open a page here prepares it)",
                                                             "A browser can't run here: Chrome's sandbox needs user namespaces, and AppArmor restricts them here",
                                                             "Browser: Update this machine to give its agents a browser"}));
    QCOMPARE(lines("browserApparmorNote").size(), 1);
    QVERIFY(lines("browserApparmorNote")[0].startsWith("Set up adds an AppArmor profile, switchboard-browser, which lets Switchboard's browser units"));
    QList<QQuickItem *> acts;
    for (auto *a : itemsNamed(h.view.contentItem(), "readinessBrowserAct")) if (a->isVisible()) acts << a;
    QCOMPARE(acts.size(), 1);
    QCOMPARE(acts[0]->property("text").toString(), QString("Set up"));
    h.shot("browser-project-row");
    h.click(acts[0]);
    QTRY_COMPARE(host.count("POST", "/machines/m2/resources/setup"), 1);
    QCOMPARE(bodyOf(host, "POST", "/machines/m2/resources/setup"), (QJsonObject{{"kind", "browser"}}));
    // the shape and WebGL: PATCH at once (the default shape is "")
    QMetaObject::invokeMethod(item("projectBrowserShape"), "activated", Q_ARG(int, 2));
    QTRY_COMPARE(patched.value("browser_shape").toString(), QString("tablet"));
    QTRY_COMPARE(item("projectBrowserShape")->property("currentIndex").toInt(), 2);
    QTRY_VERIFY(item("projectBrowserShape")->isEnabled());
    QMetaObject::invokeMethod(item("projectBrowserShape"), "activated", Q_ARG(int, 0));
    QTRY_COMPARE(patched.value("browser_shape").toString(), QString(""));
    QTRY_VERIFY(item("projectBrowserWebgl")->isEnabled());
    h.click(item("projectBrowserWebgl"));
    QTRY_COMPARE(patched.value("browser_webgl").toBool(), true);
    QTRY_VERIFY(item("projectBrowserWebgl")->isEnabled());
    // Prepare now, and its progress live
    QTRY_VERIFY(item("prepareBrowser")->isEnabled());
    h.click(item("prepareBrowser"));
    QTRY_COMPARE(host.count("POST", "/projects/pj/resources/browser/prepare"), 1);
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "browser-root"}, {"kind", "browser-root"}, {"machine_id", "m1"}, {"state", "preparing"},
                                                                                 {"progress", QVariantMap{{"step", "root"}, {"text", "Building the browser's root"}, {"done", 4}, {"total", 0}, {"unit", "steps"}}}}}});
    QTRY_COMPARE(lines("browserReadinessLine").value(0), QString("Browser: Building the browser's root"));
    QTRY_VERIFY(!item("prepareBrowser")->isEnabled());
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "browser-root"}, {"kind", "browser-root"}, {"machine_id", "m1"}, {"state", "ready"},
                                                                                 {"chrome", "159.0.8154.59"}, {"disk", 1073741824.0}, {"used_by", 0}}}});
    QTRY_COMPARE(lines("browserReadinessLine").value(0), QString("Browser ready · Chrome 159 · 1.0 GB"));
    QVERIFY2(h.texts().contains("Ready on 1 of 1 machines."), qPrintable(h.texts()));
    // off: PATCH off; then the default again
    h.click(item("projectBrowserSwitch"));
    QTRY_COMPARE(patched.value("browser").toString(), QString("off"));
    QTRY_VERIFY(item("projectBrowserDefault")->isVisible());
    QCOMPARE(item("projectBrowserDefault")->property("text").toString(), QString("Use the default (on)"));
    QVERIFY(!item("projectBrowserShape")->isVisible());
    h.click(item("projectBrowserDefault"));
    QTRY_VERIFY(patched.contains("browser") && patched.value("browser").toString().isEmpty());
    QTRY_VERIFY(item("projectBrowserSwitch")->property("checked").toBool());
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Settings → Docker & devices, the Browser card: Browser for agents (every project's default),
// the Chrome it pins, memory, disk and the idle stop (saved when edited, out of range back
// to the saved), and each machine: ready with its root (Remove asks once more) and how many at
// once; one whose Set up loads the AppArmor profile (its words first); one whose administrator
// fixes it (the how-to, Check again); an older one; one not set up (Set up there).
void SwitchboardTests::browserSettingsCard() {
    bool on = true;
    int mem = 2;
    QList<QJsonObject> puts;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        const auto settings = [&] { return QJsonDocument(QJsonObject{{"docker_keep", false}, {"browser_on", on}, {"browser_memory_gb", mem}, {"browser_disk_gb", 2},
                                                                     {"browser_idle_quiet_min", 5}}).toJson(); };
        if (r.method == "GET" && r.path == "/resources/setup") {
            const QJsonObject ok{{"browser", QJsonObject{{"tier", "browser"}, {"limit", 2}, {"chrome", "159.0.8154.59"}, {"control", false}}}};
            const QJsonObject root{{"id", "browser-root"}, {"kind", "browser-root"}, {"machine_id", "local"}, {"machine", "atlas"}, {"state", "ready"},
                                   {"chrome", "159.0.8154.59"}, {"disk", 1073741824.0}, {"used_by", 0}};
            QJsonArray ms{QJsonObject{{"machine_id", "local"}, {"machine", "atlas"}, {"online", true}, {"capability", ok}, {"state", "ready"}, {"bytes", 1073741824.0},
                                      {"items", QJsonArray{root}}, {"running", 1}},
                          QJsonObject{{"machine_id", "m2"}, {"machine", "pier"}, {"online", true}, {"state", "cant"}, {"bytes", 0}, {"items", QJsonArray{}}, {"running", 0},
                                      {"capability", QJsonObject{{"browser", QJsonObject{{"tier", "none"}, {"reason", "Chrome's sandbox needs user namespaces, and AppArmor restricts them here"},
                                                                                         {"fix", "apparmor"}, {"limit", 0}}}}}},
                          QJsonObject{{"machine_id", "m3"}, {"machine", "nas"}, {"online", true}, {"state", "cant"}, {"bytes", 0}, {"items", QJsonArray{}}, {"running", 0},
                                      {"capability", QJsonObject{{"browser", QJsonObject{{"tier", "none"}, {"reason", "Chrome's sandbox needs user namespaces: an administrator loads Switchboard's AppArmor profile"},
                                                                                         {"docs", "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/browser-for-agents.md#what-a-machine-needs"}, {"limit", 0}}}}}},
                          QJsonObject{{"machine_id", "m4"}, {"machine", "old-nuc"}, {"online", true}, {"state", "cant"}, {"bytes", 0}, {"items", QJsonArray{}}, {"running", 0},
                                      {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}}}}}},
                          QJsonObject{{"machine_id", "m5"}, {"machine", "gmktec"}, {"online", true}, {"state", "missing"}, {"bytes", 0}, {"items", QJsonArray{}}, {"running", 0},
                                      {"capability", ok}}};
            out = QJsonDocument(QJsonObject{{"docker", QJsonObject{{"keep", false}, {"machines", QJsonArray{}}}},
                                            {"browser", QJsonObject{{"on", on}, {"chrome", "159.0.8154.59"}, {"memory_gb", mem}, {"disk_gb", 2}, {"idle_quiet_min", 5},
                                                                    {"shapes", QJsonArray{}}, {"machines", ms}}}}).toJson(QJsonDocument::Compact);
            return true;
        }
        if (r.method == "GET" && r.path == "/settings/resources") { out = settings(); return true; }
        if (r.method == "PUT" && r.path == "/settings/resources") {
            puts << r.body;
            if (r.body.contains("browser_on")) on = r.body.value("browser_on").toBool();
            if (r.body.contains("browser_memory_gb")) mem = r.body.value("browser_memory_gb").toInt();
            out = settings();
            return true;
        }
        if (r.method == "POST" && r.path == "/resources/setup") { out = R"({"machines":["m5"]})"; return true; }
        if (r.method == "PUT" || r.method == "DELETE" || r.method == "POST") { out = R"({"ok":true})"; return true; }
        return false;
    };
    QmlHarness h(900, 1250, host.url());
    h.backend.m_machines = {QVariantMap{{"id", "local"}, {"name", "atlas"}, {"capability", QVariantMap{{"browser", QVariantMap{{"tier", "browser"}}}}}}};
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nimport Switchboard\nRectangle { width: 900; height: 1250; color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " ResourcesPane { objectName: \"pane\"; x: 32; y: 14; width: parent.width - 64; active: true } }"),
             qPrintable(h.warnings.join("\n")));
    auto lines = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(h.view.contentItem(), name))
            if (t->isVisible()) out << t->property("text").toString();
        return out;
    };
    auto shownItems = [&](const char *name) {
        QList<QQuickItem *> out;
        for (QQuickItem *t : itemsNamed(h.view.contentItem(), name))
            if (t->isVisible()) out << t;
        return out;
    };
    QTRY_COMPARE(lines("browserMachineState"), (QStringList{"Ready · 1.0 GB · Chrome 159 · 1 running",
                                                            "Can't run a browser: Chrome's sandbox needs user namespaces, and AppArmor restricts them here",
                                                            "Can't run a browser: Chrome's sandbox needs user namespaces: an administrator loads Switchboard's AppArmor profile",
                                                            "Update this machine to give its agents a browser", "Not set up"}));
    QCOMPARE(lines("browserChromeText"), QStringList{"Chrome 159.0.8154.59 · pinned with this server"});
    QVERIFY(shownItems("browserOn").value(0)->property("checked").toBool());
    // AppArmor's words, once, beside the machine whose Set up loads it; the how-to beside the other
    QCOMPARE(lines("browserApparmorNote").size(), 1);
    openFixes();
    QCOMPARE(lines("fixDocs"), QStringList{"How to fix"});
    QStringList acts;
    for (auto *a : shownItems("browserMachineAct")) acts << a->property("text").toString();
    QCOMPARE(acts, (QStringList{"Set up", "Check again", "Set up"}));
    QCOMPARE(lines("browserLimit"), (QStringList{"2", "2"}));
    QTRY_COMPARE(lines("browserSetting:browser_memory_gb"), QStringList{"2"});
    QCOMPARE(lines("browserSetting:browser_disk_gb"), QStringList{"2"});
    QCOMPARE(lines("browserSetting:browser_idle_quiet_min"), QStringList{"5"});
    h.shot("browser-settings-card");
    // AppArmor's Set up: the machine's setup, for the browser
    h.click(shownItems("browserMachineAct").value(0));
    QTRY_COMPARE(host.count("POST", "/machines/m2/resources/setup"), 1);
    QCOMPARE(bodyOf(host, "POST", "/machines/m2/resources/setup"), (QJsonObject{{"kind", "browser"}}));
    // a machine not set up: Set up there
    QTRY_VERIFY(shownItems("browserMachineAct").value(2)->isEnabled());
    h.click(shownItems("browserMachineAct").value(2));
    QTRY_COMPARE(host.count("POST", "/resources/setup"), 1);
    QCOMPARE(bodyOf(host, "POST", "/resources/setup"), (QJsonObject{{"kind", "browser"}, {"machines", QJsonArray{"m5"}}}));
    // memory: saved when edited; out of range: back to the saved
    auto *memField = shownItems("browserSetting:browser_memory_gb").value(0);
    h.click(memField);
    QTest::keyClick(&h.view, Qt::Key_A, Qt::ControlModifier);
    h.type("4");
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE(mem, 4);
    QCOMPARE(puts.last(), (QJsonObject{{"browser_memory_gb", 4}}));
    QTRY_VERIFY(!h.find("pane")->property("savingBrowser").toBool()); // (answered: until then the saved value is the old one)
    QMetaObject::invokeMethod(h.find("pane"), "setBrowserNumber", Q_ARG(QVariant, "browser_memory_gb"), Q_ARG(QVariant, QVariant::fromValue<QObject *>(memField)),
                              Q_ARG(QVariant, 1), Q_ARG(QVariant, 8));
    memField->setProperty("text", "99");
    QMetaObject::invokeMethod(h.find("pane"), "setBrowserNumber", Q_ARG(QVariant, "browser_memory_gb"), Q_ARG(QVariant, QVariant::fromValue<QObject *>(memField)),
                              Q_ARG(QVariant, 1), Q_ARG(QVariant, 8));
    QCOMPARE(memField->property("text").toString(), QString("4"));
    QCOMPARE(puts.size(), 1);
    // a machine's Browsers at once
    auto *limit = shownItems("browserLimit").value(0);
    h.click(limit);
    QTest::keyClick(&h.view, Qt::Key_A, Qt::ControlModifier);
    h.type("3");
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE(host.count("PUT", "/machines/local/resources/browser-limit"), 1);
    QCOMPARE(bodyOf(host, "PUT", "/machines/local/resources/browser-limit"), (QJsonObject{{"limit", 3}}));
    // Browser for agents off: every project that follows it
    h.click(shownItems("browserOn").value(0));
    QTRY_VERIFY(!on);
    QCOMPARE(puts.last(), (QJsonObject{{"browser_on", false}}));
    // Remove the root: asks once more
    auto rm = shownItems("browserRemoveRoot");
    QCOMPARE(rm.size(), 1);
    h.click(rm[0]);
    QTRY_COMPARE(rm[0]->property("text").toString(), QString("Remove? Built again on next use (minutes)"));
    QTest::qWait(550);
    h.click(rm[0]);
    QTRY_COMPARE(host.count("DELETE", "/machines/local/resources/shared/browser-root"), 1);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A machine with browsers: its Resources tab says it can run them (how many at once) or why
// not, with Check again for the browser; its Storage has the chats' profiles and the root in
// their own section and segment, with their own Free / Remove words; its edit sets Browsers at
// once with its own PUT only when it changed.
void SwitchboardTests::browserMachineViews() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QVariantList machines;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/machines/m1/resources") {
            out = QJsonDocument(QJsonObject{{"resources", QJsonArray{browserRes("th", "running", now, 1), resource("t2", "running", now)}}, {"shared", QJsonArray{}}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path == "/machines/m2/resources") { out = R"({"resources":[],"shared":[]})"; return true; }
        if (r.method == "GET" && r.path == "/machines/m1/storage") {
            out = QJsonDocument(QJsonObject{{"taken", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"disk", QJsonObject{{"total", 500e9}, {"free", 300e9}, {"used", 200e9}, {"path", "/"}}},
                {"totals", QJsonObject{{"images", 0}, {"build_cache", 0}, {"projects", 0}, {"chats", 0}, {"other", 0}, {"reclaimable", 0}, {"resources", 1503238553.0 + 39845888.0 + 1073741824.0}}},
                {"images", QJsonArray{}}, {"build_cache", QJsonObject{}}, {"projects", QJsonArray{}}, {"chats", QJsonArray{}}, {"other", QJsonArray{}}, {"foreign_images", QJsonArray{}},
                {"resources", QJsonArray{QJsonObject{{"id", "t2/docker"}, {"clean", "resource_disk"}, {"kind", "docker"}, {"thread_id", "t2"}, {"title", "Migrate CI"}, {"project", "pj"},
                                                     {"state", "running"}, {"size", 1503238553.0}, {"clean_option", QJsonObject{{"why_not", "its Docker runs: stop it first"}}}},
                                         QJsonObject{{"id", "t3/browser"}, {"clean", "resource_disk"}, {"kind", "browser"}, {"thread_id", "t3"}, {"title", "Checkout flow tests"}, {"project", "pj"},
                                                     {"state", "stopped"}, {"size", 39845888.0}, {"clean_option", QJsonObject{{"ok", true}, {"note", "Free its profile"}}}},
                                         QJsonObject{{"id", "browser-root"}, {"clean", "resource_shared"}, {"kind", "browser-root"}, {"title", "The browser's root"},
                                                     {"state", "ready"}, {"size", 1073741824.0}, {"clean_option", QJsonObject{{"why_not", "a browser runs from it"}}}}}}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path == "/machines") { out = QJsonDocument::fromVariant(machines).toJson(QJsonDocument::Compact); return true; }
        if (r.method == "PUT" || r.method == "PATCH") { out = QJsonDocument(r.body).toJson(); return true; }
        if (r.method == "POST") { out = R"({"ok":true,"freed":0,"done":"freed"})"; return true; }
        return false;
    };
    QmlHarness h(760, 900, host.url());
    const QVariantMap m1{{"id", "m1"}, {"name", "gmktec"}, {"online", true},
                         {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}, {"browser", QVariantMap{{"tier", "browser"}, {"limit", 3}}}}}};
    const QVariantMap m2{{"id", "m2"}, {"name", "pier"}, {"online", true},
                         {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}},
                                                    {"browser", QVariantMap{{"tier", "none"}, {"reason", "Chrome's sandbox needs user namespaces, and AppArmor restricts them here"},
                                                                            {"fix", "apparmor"}, {"limit", 0}}}}}};
    h.backend.m_machines = {m1, m2};
    h.backend.m_projects = {QVariantMap{{"id", "pj"}, {"name", "Portal"}}};
    for (const char *t : {"th", "t2", "t3"})
        h.backend.m_threads.insert(t, QVariantMap{{"id", t}, {"project_id", "pj"}, {"title", QString("Chat ") + t}, {"status", "running"}});
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                    " Material.background: Ui.raised; Material.foreground: Ui.strong; MachineUsage { objectName: \"usage\" } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *sheet = h.find("usage");
    auto lines = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(h.view.contentItem(), name))
            if (t->isVisible()) out << t->property("text").toString();
        return out;
    };
    QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, m1), Q_ARG(QVariant, "resources"));
    QTRY_COMPARE(lines("resourceTitle").size(), 2);
    QCOMPARE(lines("machineCanRun"), QStringList{"Can run: Docker (VM) · browsers, 3 at once"});
    QCOMPARE(lines("machineResourcesHead"), QStringList{"1 Docker · 1 browser"});
    QCOMPARE(lines("resourceWatch"), QStringList{"Watch"});
    // Storage: the profile and the root in their own section and segment
    QMetaObject::invokeMethod(sheet, "pick", Q_ARG(QVariant, "storage"));
    QTRY_VERIFY(itemsNamed(h.view.contentItem(), "storageBrowser").value(0) && itemsNamed(h.view.contentItem(), "storageBrowser").value(0)->isVisible());
    const QString texts = h.texts();
    for (const char *want : {"Checkout flow tests", "Browser root", "What every browser here runs from, Chrome included", "Migrate CI"})
        QVERIFY2(texts.contains(QString::fromUtf8(want)), qPrintable(QString::fromUtf8(want) + " in " + texts));
    QObject *bsec = itemsNamed(h.view.contentItem(), "storageBrowser").value(0);
    QCOMPARE(h.eval(bsec, "view.segBytes('browser')").toDouble(), 39845888.0 + 1073741824.0);
    QCOMPARE(h.eval(bsec, "view.segBytes('resources')").toDouble(), 1503238553.0); // (the report's total less the browser's)
    QVERIFY(h.eval(bsec, "view.segShown('browser') && view.segShown('resources') && !view.segShown('android')").toBool());
    auto *freeBtn = itemsNamed(h.view.contentItem(), "clean:resource_disk:t3/browser").value(0);
    QVERIFY(freeBtn);
    h.shot("browser-machine-storage");
    h.click(freeBtn);
    QTRY_VERIFY2(h.texts().contains("Free? Sign-ins and downloads go"), qPrintable(h.texts()));
    // a machine that can't: why, AppArmor's words, Check again for the browser
    QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, m2), Q_ARG(QVariant, "resources"));
    QTRY_COMPARE(lines("machineCanRun"), QStringList{"Can run: Docker (VM)\nA browser can't run here: Chrome's sandbox needs user namespaces, and AppArmor restricts them here"});
    QCOMPARE(lines("machineApparmorNote").size(), 1);
    QQuickItem *again = nullptr;
    for (QQuickItem *d : itemsNamed(h.view.contentItem(), "machineCheckAgain")) if (d->isVisible()) again = d;
    QVERIFY(again);
    h.click(again);
    QTRY_COMPARE(host.count("POST", "/machines/m2/resources/setup"), 1);
    QJsonObject setupBody;
    for (const auto &q : host.log) if (q.method == "POST" && q.path == "/machines/m2/resources/setup") setupBody = q.body;
    QCOMPARE(setupBody, (QJsonObject{{"kind", "browser"}}));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));

    // Settings → Machines, the machine's edit: Browsers at once, its own PUT only when changed
    HostSetup hostSetup;
    QmlHarness h2(940, 760, host.url());
    h2.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    h2.backend.setEngine(h2.view.engine());
    const QVariantMap base{{"online", true}, {"state", "active"}, {"running", 0}, {"capacity", 4}, {"labels", QVariantList{}}, {"info", QVariantMap{}}};
    QVariantMap local = base, pier = base;
    local.insert({{"id", "local"}, {"name", "This machine"}, {"capability", QVariantMap{{"browser", QVariantMap{{"tier", "browser"}, {"limit", 0}}}}}});
    pier.insert({{"id", "m2"}, {"name", "pier"}, {"capability", m2.value("capability")}});
    machines = {local, pier};
    h2.backend.m_machines = machines;
    QVERIFY2(h2.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                     " MachinesPane { objectName: \"pane\"; anchors.fill: parent } }"),
             qPrintable(h2.warnings.join("\n")));
    QObject *pane = h2.find("pane");
    auto lines2 = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(h2.view.contentItem(), name))
            if (t->isVisible()) out << t->property("text").toString();
        return out;
    };
    auto open = [&](const char *id, const char *limit) {
        pane->setProperty("edit", QVariantMap{{"labels", ""}, {"capacity", "4"}, {"price", ""}, {"androidLimit", "0"}, {"browserLimit", limit}});
        pane->setProperty("editing", id);
    };
    open("m2", "0");
    QTRY_COMPARE(lines2("machineBrowserCap"), QStringList{"Can't run a browser: Chrome's sandbox needs user namespaces, and AppArmor restricts them here"});
    QVERIFY(lines2("machineBrowserLimit").isEmpty());
    open("local", "0");
    QTRY_COMPARE(lines2("machineBrowserCap"), QStringList{"Can run agents' browsers."});
    QQuickItem *field = nullptr;
    for (auto *f : itemsNamed(h2.view.contentItem(), "machineBrowserLimit")) if (f->isVisible()) field = f;
    QVERIFY(field);
    h2.click(field);
    QTest::keyClick(&h2.view, Qt::Key_A, Qt::ControlModifier);
    h2.type("2");
    QQuickItem *save = nullptr;
    std::function<void(QQuickItem *)> find = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (c->isVisible() && c->property("text").toString() == "Save" && c->property("busy").isValid()) save = c;
            find(c);
        }
    };
    find(h2.view.contentItem());
    QVERIFY(save);
    h2.click(save);
    QTRY_COMPARE(host.count("PUT", "/machines/local/resources/browser-limit"), 1);
    QCOMPARE(host.count("PUT", "/machines/local/resources/android-limit"), 0);
    open("local", "0");
    find(h2.view.contentItem());
    h2.click(save);
    QTRY_COMPARE(host.count("PATCH", "/machines/local"), 2);
    QTest::qWait(100);
    QCOMPARE(host.count("PUT", "/machines/local/resources/browser-limit"), 1);
    QVERIFY2(h2.warnings.isEmpty(), qPrintable(h2.warnings.join("\n")));
}

// "Browser can't start here": in a chat of a project whose browser is on, placed on a machine
// that can't run one (its reason, what isn't available and what still works, Open Settings),
// or on an older Switchboard (update it); never for a project with it off, a chat on a
// machine that can, or a server without the browser; closed, it stays closed for that machine.
void SwitchboardTests::browserCantCard() {
    LightTheme light;
    QmlHarness h(820, 420);
    h.view.rootContext()->setContextProperty("theme", light.theme.get());
    const QVariantMap can{{"id", "m1"}, {"name", "atlas"}, {"capability", QVariantMap{{"browser", QVariantMap{{"tier", "browser"}, {"limit", 0}}}}}};
    const QVariantMap cant{{"id", "m2"}, {"name", "pier"}, {"capability", QVariantMap{{"browser", QVariantMap{{"tier", "none"}, {"fix", "apparmor"},
                                                                                                               {"reason", "Chrome's sandbox isn't available (AppArmor restricts user namespaces)."}}}}}};
    const QVariantMap older{{"id", "m3"}, {"name", "old-nuc"}, {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}}}};
    h.backend.m_machines = {can, cant, older};
    h.backend.m_project = {{"id", "pj"}, {"name", "Harbor Lights"}, {"browser", "on"}, {"browser_default", true}};
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Checkout flow tests"}, {"status", "idle"}, {"machine_id", "m2"}});
    h.backend.m_threadId = "th";
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport Switchboard\nRectangle { color: Ui.bg; BrowserCantCard { objectName: \"card\"; y: 20; width: parent.width } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *card = h.find("card");
    QTRY_VERIFY(card->property("shown").toBool());
    QVERIFY2(h.texts().contains("Browser can't start here"), qPrintable(h.texts()));
    QVERIFY2(h.texts().contains("pier can't run a browser: Chrome's sandbox isn't available (AppArmor restricts user namespaces)."), qPrintable(h.texts()));
    QVERIFY2(h.texts().contains("Graphics, motion videos and HTML to PDF still work. Fix it in Settings → Docker & devices → Browser."), qPrintable(h.texts()));
    h.shot("browser-cant-start");
    QSignalSpy settings(&h.backend, &Backend::settingsRequested);
    h.click(itemsNamed(h.view.contentItem(), "browserCantSettings").value(0));
    QTRY_COMPARE(settings.size(), 1);
    QCOMPARE(settings[0][0].toInt(), 10);
    // an older Switchboard there
    QVariantMap t = h.backend.thread();
    t["machine_id"] = "m3";
    card->setProperty("thread", t);
    QTRY_VERIFY2(h.texts().contains("old-nuc runs an older Switchboard: update this machine to give its agents a browser."), qPrintable(h.texts()));
    // a machine that can; a project with it off; a coordinator; a server without the browser
    t["machine_id"] = "m1";
    card->setProperty("thread", t);
    QTRY_VERIFY(!card->property("shown").toBool());
    t["machine_id"] = "m2";
    card->setProperty("thread", t);
    QTRY_VERIFY(card->property("shown").toBool());
    card->setProperty("lean", true);
    QVERIFY(!card->property("shown").toBool());
    card->setProperty("lean", false);
    h.backend.m_project["browser"] = "off";
    emit h.backend.projectChanged();
    QTRY_VERIFY(!card->property("shown").toBool());
    h.backend.m_project["browser"] = "on";
    emit h.backend.projectChanged();
    QTRY_VERIFY(card->property("shown").toBool());
    h.backend.m_machines = {QVariantMap{{"id", "m2"}, {"name", "pier"}, {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}}}}};
    emit h.backend.machinesChanged();
    QTRY_VERIFY(!card->property("shown").toBool()); // (no machine says anything of a browser: a server without it)
    // closed: stays closed for that machine
    h.backend.m_machines = {can, cant, older};
    emit h.backend.machinesChanged();
    QTRY_VERIFY(card->property("shown").toBool());
    h.click(itemsNamed(h.view.contentItem(), "browserCantClose").value(0));
    QTRY_VERIFY(!card->property("shown").toBool());
    t["machine_id"] = "m3";
    card->setProperty("thread", t);
    QTRY_VERIFY(card->property("shown").toBool()); // (another machine's)
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A server without the browser (no machine has capability.browser) shows nothing of it: no
// project row, no Settings card, no can't-start card, no browser word in the ••• tip.
void SwitchboardTests::browserNotOnThisServer() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/resources/setup") { out = R"({"docker":{"keep":false,"machines":[]}})"; return true; }
        if (r.method == "GET" && r.path == "/projects/pj/resources") { out = R"({"resources":[],"shared":[],"machines":[]})"; return true; }
        if (r.method == "GET" && r.path == "/settings/resources") { out = R"({"docker_keep":false})"; return true; }
        return false;
    };
    QmlHarness h(900, 900, host.url());
    h.backend.m_machines = {QVariantMap{{"id", "local"}, {"name", "atlas"}, {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}}}}};
    h.backend.m_project = {{"id", "pj"}, {"name", "Portal"}, {"docker", "on"}, {"browser", "on"}};
    h.backend.m_projectId = "pj";
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"status", "idle"}, {"machine_id", "local"}});
    h.backend.m_threadId = "th";
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Layouts\nimport Switchboard\nRectangle { color: Ui.bg; ColumnLayout { width: parent.width;"
                    " ProjectResources { Layout.fillWidth: true; active: true } ResourcesPane { Layout.fillWidth: true; active: true }"
                    " BrowserCantCard { objectName: \"card\"; Layout.fillWidth: true } } }"),
             qPrintable(h.warnings.join("\n")));
    QTest::qWait(400);
    for (const char *name : {"projectBrowserRow", "browserSetup", "browserReadinessLine", "browserMachine"})
        for (QQuickItem *i : itemsNamed(h.view.contentItem(), name))
            QVERIFY2(!i->isVisible(), name);
    QVERIFY(!h.find("card")->property("shown").toBool());
    QVERIFY2(!h.texts().contains("Browser"), qPrintable(h.texts()));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Watch in the app's window: a chat's device and its browser each have their own viewer (one
// per chat and kind), the browser's reading the browser's screen.
void SwitchboardTests::browserWatchInTheWindow() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    int browserScreens = 0, deviceScreens = 0;
    auto base = mw.custom;
    mw.custom = [&, base](const MockGitHost::Req &r, int &st, QByteArray &out) {
        if (r.method == "GET" && r.path == "/threads/h1/resources/browser/screen") {
            ++browserScreens;
            out = browserMeta("http://localhost:3000/", "Home", 1, 1) + screenFrame(Qt::white, 160, 100)
                  + screenRecord('E', R"({"reason":"the browser stopped","by":"agent"})");
            return true;
        }
        if (r.method == "GET" && r.path == "/threads/h1/resources/android/screen") {
            ++deviceScreens;
            out = screenMeta(72, 160, 1) + screenFrame(Qt::green) + screenRecord('E', R"({"reason":"the device stopped","by":"agent"})");
            return true;
        }
        return base ? base(r, st, out) : false;
    };
    b.m_machines = {QVariantMap{{"id", "m1"}, {"name", "gmktec"}, {"online", true},
                                {"capability", QVariantMap{{"android", QVariantMap{{"tier", "device"}, {"limit", 0}}}, {"browser", QVariantMap{{"tier", "browser"}, {"limit", 0}}}}}}};
    QJsonObject br = browserRes("h1", "running", now, 1);
    b.handleEvent(resourceEv(device("h1", "running", now, 1)));
    b.handleEvent(resourceEv(br));
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    auto viewers = [](const char *name) {
        QList<QQuickWindow *> out;
        for (QWindow *t : QGuiApplication::topLevelWindows())
            if (t->objectName() == name && t->isVisible()) out << qobject_cast<QQuickWindow *>(t);
        return out;
    };
    b.watchScreen("h1", "browser");
    QTRY_COMPARE(viewers("browserViewer").size(), 1);
    QCOMPARE(viewers("browserViewer").first()->title(), QString("Browser · Fix the login form"));
    QTRY_COMPARE(browserScreens, 1);
    b.watchDevice("h1");
    QTRY_COMPARE(viewers("deviceViewer").size(), 1);
    QTRY_COMPARE(deviceScreens, 1);
    QCOMPARE(viewers("browserViewer").size(), 1);
    b.watchScreen("h1", "browser"); // (the same window again)
    QTest::qWait(200);
    QCOMPARE(viewers("browserViewer").size(), 1);
    w->close();
    QTRY_VERIFY(viewers("browserViewer").isEmpty() && viewers("deviceViewer").isEmpty());
}

// A refusal the chat's browser met says so; a machine's browser notice has its own summary.
// ---- take control (switchboard-core: docs/site/reference/client-contract.md, "Take control") ----

// BrowserControl by itself: nothing is sent unless it holds control; a take with the stream's
// viewer; messages one at a time, seq counted from 1, `m` the picture's n, moves merged to the
// last, wheels summed, a new picture's n dropping what was queued for the old one; 429 and 400
// said and dropped, 409 the end of the hold; a reconnect's stream taken again with the token;
// a C record without this app's hold, with its reason, ends it; Qt's keys as the table's codes,
// a dead key not sent, a layout's character from the physical key; a wheel notch (a
// touchpad-tagged one too) 100 CSS px; the address line's rules; a paste past 16 KB refused.
void SwitchboardTests::browserControlRules() {
    struct Sent {
        QString route;
        QJsonObject body;
        BrowserControl::Answer answer;
    };
    QList<Sent> sent;
    BrowserControl c;
    c.setSender([&](const QString &route, const QByteArray &body, BrowserControl::Answer answer) {
        sent << Sent{route, QJsonDocument::fromJson(body).object(), answer};
    });
    // not in control: nothing at all
    c.move(10, 10, 0);
    c.button(true, 10, 10, "left", 1, 0);
    c.key(true, "KeyA", "a", 0, false);
    c.text("x");
    c.wheel(1, 1, 0, 100, 0);
    c.nav("reload");
    c.answerDialog(true);
    QCOMPARE(c.paste("hello"), QString("Take control first."));
    QCOMPARE(c.go("example.com"), QString("Take control first."));
    QTest::qWait(80);
    QVERIFY(sent.isEmpty());
    // a take needs the stream's viewer
    c.take();
    QVERIFY(sent.isEmpty());
    QVERIFY(!c.error().isEmpty());
    c.setViewer("v-1");
    QVERIFY(c.error().isEmpty()); // (another stream: what was refused before it is over)
    c.setFrame(3, 1280, 800);
    c.take();
    QCOMPARE(sent.size(), 1);
    QCOMPARE(sent[0].route, QString("control"));
    QCOMPARE(sent[0].body, (QJsonObject{{"action", "take"}, {"viewer", "v-1"}}));
    QCOMPARE(c.state(), QString("taking"));
    sent[0].answer(200, R"({"control":"tok-9","idle_s":300})");
    QVERIFY(c.on());
    QCOMPARE(c.idleLeft(), 300);
    // a click: one message, seq 1, the picture's n
    c.button(true, 640, 400, "left", 1, 0);
    c.button(false, 640, 400, "left", 1, 0);
    QTRY_COMPARE(sent.size(), 2);
    QCOMPARE(sent[1].route, QString("input"));
    QCOMPARE(sent[1].body.value("control").toString(), QString("tok-9"));
    QCOMPARE(sent[1].body.value("seq").toInt(), 1);
    QCOMPARE(sent[1].body.value("m").toInt(), 3);
    QCOMPARE(sent[1].body.value("events").toArray(),
             (QJsonArray{QJsonObject{{"type", "down"}, {"x", 640}, {"y", 400}, {"button", "left"}}, QJsonObject{{"type", "up"}, {"x", 640}, {"y", 400}, {"button", "left"}}}));
    // while it's on its way: moves merged to the last, wheels summed; the next once it's answered
    c.move(1, 1, 0);
    c.move(2, 2, 0);
    c.move(3, 3, BrowserControl::Shift);
    c.wheel(3, 3, 0, 100, 0);
    c.wheel(3, 3, 0, 100, 0);
    QTest::qWait(80);
    QCOMPARE(sent.size(), 2);
    sent[1].answer(204, {});
    QTRY_COMPARE(sent.size(), 3);
    QCOMPARE(sent[2].body.value("seq").toInt(), 2);
    QCOMPARE(sent[2].body.value("events").toArray(),
             (QJsonArray{QJsonObject{{"type", "move"}, {"x", 3}, {"y", 3}, {"mods", 8}}, QJsonObject{{"type", "wheel"}, {"x", 3}, {"y", 3}, {"dx", 0}, {"dy", 200}}}));
    // a new picture: what was queued for the old one goes
    c.key(true, "KeyB", "b", 0, false);
    c.setFrame(4, 1280, 800);
    sent[2].answer(204, {});
    QTest::qWait(80);
    QCOMPARE(sent.size(), 3);
    // the server let go of what was held on the old picture: the key's up isn't sent (a stray one)
    c.key(false, "KeyB", "", 0, false);
    c.key(true, "Enter", "x", 0, false); // (a named key's character isn't sent)
    QTRY_COMPARE(sent.size(), 4);
    QCOMPARE(sent[3].body.value("m").toInt(), 4);
    QCOMPARE(sent[3].body.value("events").toArray(), (QJsonArray{QJsonObject{{"type", "key"}, {"down", true}, {"code", "Enter"}}}));
    // 429: said, dropped, still in control
    sent[3].answer(429, R"({"error":"too fast"})");
    QCOMPARE(c.error(), QString("too fast"));
    QVERIFY(c.on());
    c.text("é");
    QTRY_COMPARE(sent.size(), 5);
    sent[4].answer(204, {});
    QVERIFY(c.error().isEmpty());
    // focus lost: the up of what's held (Enter, still down)
    c.releaseHeld();
    QTRY_COMPARE(sent.size(), 6);
    QCOMPARE(sent[5].body.value("events").toArray(), (QJsonArray{QJsonObject{{"type", "key"}, {"down", false}, {"code", "Enter"}}}));
    sent[5].answer(204, {});
    // a paste: text with paste true; past 16 KB refused, nothing sent
    QCOMPARE(c.paste(QString(17 * 1024, 'a')), QString("Too long to paste: 16 KB at most at once."));
    QCOMPARE(c.paste("one-time code 314159"), QString());
    QTRY_COMPARE(sent.size(), 7);
    QCOMPARE(sent[6].body.value("events").toArray(), (QJsonArray{QJsonObject{{"type", "text"}, {"text", "one-time code 314159"}, {"paste", true}}}));
    sent[6].answer(204, {});
    // 16 KB that its JSON escapes swell (quotes, newlines, control characters: up to 6 bytes each)
    // fits a message (128 KB as sent): sent whole, in one message
    const QString escaped = QString("\"\n\x01").repeated(16 * 1024 / 3 + 1).left(16 * 1024);
    QCOMPARE(escaped.toUtf8().size(), 16 * 1024);
    QCOMPARE(c.paste(escaped), QString());
    QTRY_COMPARE(sent.size(), 8);
    QVERIFY(QJsonDocument(sent[7].body).toJson(QJsonDocument::Compact).size() > 16 * 1024 * 3);
    QCOMPARE(sent[7].body.value("events").toArray().first().toObject().value("text").toString(), escaped);
    sent[7].answer(204, {});
    sent.removeAt(7); // (the numbering below as before)
    QVERIFY(c.error().isEmpty());
    // the address line: https:// added; other schemes refused
    QCOMPARE(c.go("javascript:alert(1)"), QString("Only http and https addresses open here."));
    QCOMPARE(c.go("ftp://files.example.com"), QString("Only http and https addresses open here."));
    QCOMPARE(c.go("localhost:3000/checkout"), QString());
    QTRY_COMPARE(sent.size(), 8);
    QCOMPARE(sent[7].body.value("events").toArray(), (QJsonArray{QJsonObject{{"type", "go"}, {"url", "https://localhost:3000/checkout"}}}));
    sent[7].answer(204, {});
    QString why;
    QCOMPARE(BrowserControl::address("http://example.com/a?b=1", &why), QString("http://example.com/a?b=1"));
    QVERIFY(BrowserControl::address("not an address", &why).isEmpty());
    // a user or password in it, or no host: refused here with the reason (the server says 400)
    QCOMPARE(c.go("https://admin:hunter2@accounts.example.com/"), QString("An address with a user name or password can't be opened here."));
    QCOMPARE(c.go("admin@accounts.example.com"), QString("An address with a user name or password can't be opened here."));
    QCOMPARE(c.go("https:///path-only"), QString("That isn't an address."));
    QCOMPARE(c.go("http://"), QString("That isn't an address."));
    QTest::qWait(60);
    QCOMPARE(sent.size(), 8);
    // a reconnect's stream: taken again with the token; input waits meanwhile
    c.setViewer("v-2");
    QCOMPARE(sent.size(), 9);
    QCOMPARE(sent[8].body, (QJsonObject{{"action", "take"}, {"viewer", "v-2"}, {"control", "tok-9"}}));
    c.nav("reload");
    QTest::qWait(80);
    QCOMPARE(sent.size(), 9);
    sent[8].answer(200, R"({"control":"tok-9","idle_s":300})");
    QTRY_COMPARE(sent.size(), 10);
    QCOMPARE(sent[9].body.value("events").toArray(), (QJsonArray{QJsonObject{{"type", "nav"}, {"to", "reload"}}}));
    QCOMPARE(sent[9].body.value("seq").toInt(), 1); // (counted again from the take, as the server does)
    // 409: not in control any more: off, why, nothing more sent
    sent[9].answer(409, "{\"error\":\"you're not in control\"}");
    QVERIFY(!c.on());
    QCOMPARE(c.ended(), QString("you're not in control"));
    c.text("more");
    QTest::qWait(80);
    QCOMPARE(sent.size(), 10);
    // the C record that follows says why, in the server's words (only the holder's stream gets one)
    c.takeC({{"held", false}, {"you", false}, {"idle_s", 0}, {"reason", "5 minutes without input"}});
    QCOMPARE(c.ended(), QString("5 minutes without input"));
    // taken again; a C record that says it lapsed ends it with its reason; another viewer's hold
    c.take();
    sent[10].answer(200, R"({"control":"tok-10","idle_s":300})");
    QVERIFY(c.on());
    c.takeC({{"held", false}, {"you", false}, {"idle_s", 0}, {"reason", "5 minutes without input"}});
    QVERIFY(!c.on());
    QCOMPARE(c.ended(), QString("5 minutes without input"));
    c.takeC({{"held", true}, {"you", false}, {"idle_s", 280}});
    QVERIFY(c.other());
    // hand back: release with the token; a refused take says the server's words
    c.takeC({{"held", false}, {"you", false}, {"idle_s", 0}});
    c.take();
    sent[11].answer(200, R"({"control":"tok-11","idle_s":300})");
    c.handBack();
    QCOMPARE(sent[12].body, (QJsonObject{{"action", "release"}, {"control", "tok-11"}}));
    sent[12].answer(200, R"({"control":"","idle_s":0})");
    QCOMPARE(c.state(), QString("off"));
    c.take();
    sent[13].answer(409, R"({"error":"another viewer is in control"})");
    QCOMPARE(c.error(), QString("another viewer is in control"));
    QVERIFY(!c.on());
    // a take waits for the launcher (busy: "taking"); the stream's C from before it (the stream's
    // first record, without a reason) doesn't end it once it's answered
    c.take();
    QCOMPARE(c.state(), QString("taking"));
    c.takeC({{"held", false}, {"you", false}, {"idle_s", 0}});
    QCOMPARE(c.state(), QString("taking"));
    sent[14].answer(200, R"({"control":"tok-14","idle_s":300})");
    QVERIFY(c.on());
    c.takeC({{"held", false}, {"you", false}, {"idle_s", 0}});
    QVERIFY(c.on());
    c.takeC({{"held", true}, {"you", true}, {"idle_s", 300}});
    QVERIFY(c.on());
    // the browser's machine goes offline: control ends with the server's reason
    c.button(true, 5, 5, "left", 1, 0);
    c.takeC({{"held", false}, {"you", false}, {"idle_s", 0}, {"reason", "the browser's machine isn't answering"}});
    QVERIFY(!c.on());
    QCOMPARE(c.ended(), QString("the browser's machine isn't answering"));
    c.releaseHeld(); // (nothing held any more: the server let go)
    QTest::qWait(80);
    for (int i = 15; i < sent.size(); ++i)
        QVERIFY2(sent[i].route != "input" || !QJsonDocument(sent[i].body).toJson().contains("\"up\""), "an up after control ended");

    {
        // a take on its way when the view goes (hidden, ended): off at once, and the hold its
        // answer brings all the same is handed back, not kept
        QList<Sent> s2;
        BrowserControl d;
        d.setSender([&](const QString &route, const QByteArray &body, BrowserControl::Answer answer) {
            s2 << Sent{route, QJsonDocument::fromJson(body).object(), answer};
        });
        d.setViewer("w-1");
        d.setFrame(1, 1280, 800);
        d.take();
        d.handBack();
        QCOMPARE(d.state(), QString("off"));
        QCOMPARE(s2.size(), 1);
        s2[0].answer(200, R"({"control":"late-1","idle_s":300})");
        QVERIFY(!d.on());
        QCOMPARE(s2.size(), 2);
        QCOMPARE(s2[1].body, (QJsonObject{{"action", "release"}, {"control", "late-1"}}));
        s2[1].answer(200, R"({"control":"","idle_s":0})");
        d.take();
        d.streamEnded("the browser stopped");
        QCOMPARE(d.state(), QString("off"));
        s2[2].answer(200, R"({"control":"late-2","idle_s":300})");
        QVERIFY(!d.on());
        QCOMPARE(s2[3].body, (QJsonObject{{"action", "release"}, {"control", "late-2"}}));
        d.take(); // (the stream's id went with it)
        QCOMPARE(s2.size(), 4);
        // a hold the C record calls this stream's, with no token here (a take's answer was
        // lost): not another viewer's, so it can be taken again (the server gives the same token)
        d.setViewer("w-2");
        d.takeC({{"held", true}, {"you", true}, {"idle_s", 300}});
        QVERIFY(!d.other());
        d.takeC({{"held", true}, {"you", false}, {"idle_s", 300}});
        QVERIFY(d.other());
        d.takeC({{"held", false}, {"you", false}, {"idle_s", 0}});
        d.take();
        s2[4].answer(200, R"({"control":"tok-a","idle_s":300})");
        QVERIFY(d.on());
        // a message the server wasn't reached with is tried again with its seq; a reconnect's
        // take again (the server's seq starts again) drops it: its old seq, sent after, would
        // have the server drop every message that follows
        d.text("a");
        QTRY_COMPARE(s2.size(), 6);
        QCOMPARE(s2[5].body.value("seq").toInt(), 1);
        s2[5].answer(204, {});
        d.text("b");
        QTRY_COMPARE(s2.size(), 7);
        QCOMPARE(s2[6].body.value("seq").toInt(), 2);
        s2[6].answer(0, {}); // (tried again in 250 ms)
        d.setViewer("w-3");
        QCOMPARE(s2.size(), 8);
        s2[7].answer(200, R"({"control":"tok-a","idle_s":300})");
        QVERIFY(d.on());
        QTest::qWait(400);
        QCOMPARE(s2.size(), 8); // (the old message isn't sent again)
        d.text("c");
        QTRY_COMPARE(s2.size(), 9);
        QCOMPARE(s2[8].body.value("seq").toInt(), 1);
        QCOMPARE(s2[8].body.value("events").toArray(), (QJsonArray{QJsonObject{{"type", "text"}, {"text", "c"}}}));
        s2[8].answer(204, {});
        // another viewer's hold in the record that ends this app's
        QTest::qWait(10);
        d.takeC({{"held", true}, {"you", false}, {"idle_s", 300}, {"reason", "your view of the browser closed"}});
        QVERIFY(!d.on());
        QVERIFY(d.other());
        // a prompt's answer: 4 KB of UTF-8 at most, never half a character
        d.takeC({{"held", false}, {"you", false}, {"idle_s", 0}});
        d.take();
        s2[9].answer(200, R"({"control":"tok-b","idle_s":300})");
        d.answerDialog(true, QString("a") + QString::fromUtf8("\xf0\x9f\x99\x82").repeated(2000));
        QTRY_COMPARE(s2.size(), 11);
        const QString answer = s2[10].body.value("events").toArray().first().toObject().value("text").toString();
        QVERIFY2(answer.toUtf8().size() <= 4096 && answer.toUtf8().size() > 4090, qPrintable(QString::number(answer.toUtf8().size())));
        QVERIFY(!answer.contains(QChar(0xfffd)) && !answer.back().isHighSurrogate());
        QCOMPARE(BrowserControl::clipped(QString::fromUtf8("a\xc3\xa9"), 2), QString("a"));
        s2[10].answer(204, {});
        // handed back by the app itself (its view's stream broke): said with why
        d.handBack("the page's stream was broken");
        QCOMPARE(s2[11].body, (QJsonObject{{"action", "release"}, {"control", "tok-b"}}));
        QCOMPARE(d.ended(), QString("the page's stream was broken"));
        s2[11].answer(200, R"({"control":"","idle_s":0})");
        // a stream back more than 10 s after it went: the server ended the hold, and a take
        // with the old token would be a new one nobody asked for; not sent, said why
        d.take();
        s2[12].answer(200, R"({"control":"tok-c","idle_s":300})");
        QVERIFY(d.on());
        d.streamGone();
        d.goneAtForTests = QDateTime::currentMSecsSinceEpoch() - 11000;
        d.streamOpening();
        d.setViewer("w-9");
        QVERIFY(!d.on());
        QCOMPARE(d.ended(), QString("your view of the browser closed"));
        QCOMPARE(s2.size(), 13);
    }

    // Qt's keys as the table's
    const auto keyOf = [](int key, const QString &text, Qt::KeyboardModifiers mods = {}, quint32 scan = 0, bool xkb = false) {
        QKeyEvent e(QEvent::KeyPress, key, mods, scan, 0, 0, text);
        return BrowserControl::keyOf(&e, xkb);
    };
    QCOMPARE(keyOf(Qt::Key_A, "a"), (QVariantMap{{"code", "KeyA"}, {"key", "a"}}));
    QCOMPARE(keyOf(Qt::Key_A, "\x01", Qt::ControlModifier), (QVariantMap{{"code", "KeyA"}, {"key", "a"}}));
    QCOMPARE(keyOf(Qt::Key_A, "A", Qt::ShiftModifier), (QVariantMap{{"code", "KeyA"}, {"key", "A"}}));
    QCOMPARE(keyOf(Qt::Key_Return, "\r"), (QVariantMap{{"code", "Enter"}}));
    QCOMPARE(keyOf(Qt::Key_At, "@", Qt::ShiftModifier), (QVariantMap{{"code", "Digit2"}, {"key", "@"}}));
    QVERIFY(keyOf(Qt::Key_Dead_Acute, "").isEmpty());          // (its letter comes as committed text)
    QVERIFY(keyOf(Qt::Key_AltGr, "").isEmpty());
    QCOMPARE(keyOf(Qt::Key_Eacute, "é"), (QVariantMap{{"text", "é"}})); // (no physical key known: its character)
    QVERIFY(keyOf(Qt::Key_VolumeUp, "").isEmpty());
    // the physical key where XKB gives it: an AZERTY's A key (evdev 16 + 8) types "a", code KeyQ
    QCOMPARE(keyOf(Qt::Key_A, "a", {}, 24, true), (QVariantMap{{"code", "KeyQ"}, {"key", "a"}}));
    QCOMPARE(keyOf(Qt::Key_Eacute, "é", {}, 11, true), (QVariantMap{{"code", "Digit2"}, {"key", "é"}}));
    // a virtual keyboard's keys (wtype, auto-type: any key on any keycode) and a remapped one:
    // what the key gave, not the keycode's place
    QCOMPARE(keyOf(Qt::Key_T, "t", {}, 9, true), (QVariantMap{{"code", "KeyT"}, {"key", "t"}}));     // (t on Escape's keycode)
    QCOMPARE(keyOf(Qt::Key_Eacute, "é", {}, 9, true), (QVariantMap{{"text", "é"}}));                 // (é there: its character)
    QCOMPARE(keyOf(Qt::Key_Tab, "\t", {}, 38, true), (QVariantMap{{"code", "Tab"}}));               // (Tab on A's)
    QCOMPARE(keyOf(Qt::Key_End, "", {}, 9, true), (QVariantMap{{"code", "End"}}));                  // (End on Escape's)
    QCOMPARE(keyOf(Qt::Key_Escape, "\x1b", {}, 66, true), (QVariantMap{{"code", "Escape"}}));       // (Caps Lock as Escape)
    QCOMPARE(keyOf(Qt::Key_Shift, "", {}, 62, true), (QVariantMap{{"code", "ShiftRight"}}));        // (a modifier keeps its side)
    QCOMPARE(keyOf(Qt::Key_Return, "\r", {}, 104, true), (QVariantMap{{"code", "Enter"}}));         // (the keypad's Enter)
    QCOMPARE(keyOf(0x6d3, "", Qt::ControlModifier), (QVariantMap{}));        // (no scan code, no Latin key: nothing)
    QCOMPARE(keyOf(0x6d3, "\x03", Qt::ControlModifier, 54, true), (QVariantMap{{"code", "KeyC"}})); // (a Cyrillic layout's Ctrl+C stays C)
    QCOMPARE(BrowserControl::codeOfScan(9), QString("Escape"));
    QCOMPARE(BrowserControl::codeOfScan(36), QString("Enter"));
    QCOMPARE(BrowserControl::codeOfScan(133), QString("MetaLeft"));
    QCOMPARE(BrowserControl::modsOf(Qt::ControlModifier | Qt::ShiftModifier), 10);
    // wheels: a mouse notch, Hyprland's touchpad-tagged notch (pixels 15, no phase), a touchpad's pixels
    QCOMPARE(BrowserControl::wheelDelta({0, -120}, {}, Qt::NoScrollPhase, 1), QPointF(0, 100));
    QCOMPARE(BrowserControl::wheelDelta({0, 120}, {0, 15}, Qt::NoScrollPhase, 2), QPointF(0, -100));
    QCOMPARE(BrowserControl::wheelDelta({0, -40}, {0, -20}, Qt::ScrollUpdate, 1.5), QPointF(0, 30));
    QCOMPARE(BrowserControl::wheelDelta({0, -120 * 200}, {}, Qt::NoScrollPhase, 1), QPointF(0, 10000));
}

// Take control in the viewer, against a fake server: offered where the machine can hand the
// page over; until taken, a click, a key or a wheel in the picture sends nothing. Taken: the bar,
// the yellow outline, back/forward/reload and an empty address line beside the page's host;
// a click in the frame's pixels, a drag, a wheel notch from a touchpad-tagged device, a dead
// key's letter, typing, a paste (Ctrl+V), Esc going to the page (not closing the window); the
// user's own log lines as "You …"; a page's dialog answered; 429 said, 409 the end; another
// viewer's hold; Hand back and Ctrl+Alt+Esc.
void SwitchboardTests::browserTakeControlWindow() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QImage page(1280, 800, QImage::Format_RGB32);
    page.fill(QColor("#f4f1ea"));
    {
        QPainter p(&page);
        p.fillRect(0, 0, 1280, 64, QColor("#1f2a44"));
        p.setPen(Qt::white);
        QFont f = p.font();
        f.setPixelSize(22);
        p.setFont(f);
        p.drawText(40, 40, "Example Accounts");
        p.setPen(QColor("#1f2a44"));
        f.setPixelSize(28);
        p.setFont(f);
        p.drawText(440, 200, "Sign in to continue");
        p.fillRect(440, 240, 400, 48, Qt::white);
        p.drawRect(440, 240, 400, 48);
        p.fillRect(440, 310, 400, 48, Qt::white);
        p.drawRect(440, 310, 400, 48);
        p.fillRect(540, 390, 200, 56, QColor("#e0a526"));
        p.drawText(595, 428, "Sign in");
    }
    QByteArray jpeg;
    {
        QBuffer buf(&jpeg);
        buf.open(QIODevice::WriteOnly);
        page.save(&buf, "JPEG", 85);
    }
    const auto meta = [&](qint64 n, const QJsonObject &dialog = {}) {
        QJsonObject m{{"width", 1280}, {"height", 800}, {"css_width", 1280}, {"css_height", 800}, {"url", "https://accounts.example.com/signin?next=…"},
                      {"title", "Sign in"}, {"tabs", 2}, {"chrome", "159.0.8154.59"}, {"max_fps", 10}, {"viewers", 2}, {"n", n}, {"viewer", "view-1"}};
        if (!dialog.isEmpty()) m["dialog"] = dialog;
        return screenRecord('M', QJsonDocument(m).toJson(QJsonDocument::Compact));
    };
    const auto controlRec = [](bool held, bool you, int idle, const QString &reason = {}) {
        QJsonObject c{{"held", held}, {"you", you}, {"idle_s", idle}};
        if (!reason.isEmpty()) c["reason"] = reason;
        return screenRecord('C', QJsonDocument(c).toJson(QJsonDocument::Compact));
    };
    ScreenServer srv;
    srv.onOpen = [&](QTcpSocket *s) {
        char t[8];
        qToBigEndian<quint64>(quint64(now), t);
        ScreenServer::send(s, controlRec(false, false, 0) + meta(1)
                                  + browserAction({{"t", double(now - 9000)}, {"kind", "navigate"}, {"text", "went to https://accounts.example.com/signin?next=…"}, {"url", "https://accounts.example.com/signin?next=…"}})
                                  + browserAction({{"t", double(now - 8000)}, {"kind", "type"}, {"text", "typed 17 characters into 'Email'"}})
                                  + screenRecord('F', QByteArray(t, 8) + jpeg),
                           4096);
    };
    QTimer keepAlive; // (the server's K every 5 s: 15 s of nothing is a dead stream)
    keepAlive.setInterval(4000);
    QObject::connect(&keepAlive, &QTimer::timeout, [&] {
        if (srv.last()) ScreenServer::send(srv.last(), screenRecord('K', {}));
    });
    keepAlive.start();
    QmlHarness h(200, 200, srv.url());
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Checkout flow tests"}, {"status", "running"}});
    h.backend.m_machines = {QVariantMap{{"id", "m1"}, {"name", "gmktec"}, {"capability", QVariantMap{{"browser", QVariantMap{{"tier", "browser"}, {"limit", 0}, {"control", true}}}}}}};
    h.backend.handleEvent(resourceEv(browserRes("th", "running", now, 2)));
    h.backend.setEngine(h.view.engine());
    QVERIFY(h.load("import QtQuick\nItem {}"));
    QQmlComponent comp(h.view.engine(), QUrl("qrc:/DeviceViewer.qml"));
    std::unique_ptr<QObject> o(comp.createWithInitialProperties({{"threadId", "th"}, {"kind", "browser"}}, h.view.rootContext()));
    QVERIFY2(o, qPrintable(comp.errorString()));
    auto *w = qobject_cast<QQuickWindow *>(o.get());
    w->resize(1180, 760);
    w->show();
    QVERIFY(QTest::qWaitForWindowExposed(w));
    w->requestActivate();
    auto item = [&](const char *name) {
        for (QQuickItem *t : itemsNamed(w->contentItem(), name))
            if (t->isVisible()) return t;
        return static_cast<QQuickItem *>(nullptr);
    };
    auto shown = [&](const char *name) { QQuickItem *t = item(name); return t ? t->property("text").toString() : QString(); };
    auto click = [&](QQuickItem *i) { QTest::mouseClick(w, Qt::LeftButton, {}, i->mapToScene({i->width() / 2, i->height() / 2}).toPoint()); };
    // what was sent, the pointer's moves aside (a hover can come with any click)
    auto acts = [&] {
        QList<QJsonObject> out;
        for (const QJsonObject &e : srv.events())
            if (e.value("type") != "move") out << e;
        return out;
    };
    auto lastOf = [](const QList<QJsonObject> &l) { return l.isEmpty() ? QJsonObject() : l.last(); };
    auto lastPost = [&] { return srv.posts.isEmpty() ? QJsonObject() : srv.posts.last().body; };
    auto *dev = qobject_cast<DeviceScreen *>(w->findChild<QObject *>("deviceScreen"));
    QVERIFY(dev);
    QTRY_COMPARE(dev->frames(), 1);
    const auto at = [&](double fx, double fy) { // (the picture moves when the control bar comes)
        const QRectF pic = dev->picture();
        return dev->mapToScene(QPointF(pic.x() + fx * pic.width() / 1280, pic.y() + fy * pic.height() / 800)).toPoint();
    };
    const auto wheelAt = [&](QPoint pos, QPoint angle, QPoint pixels) {
        static QPointingDevice tp("Hyprland touchpad", 4242, QInputDevice::DeviceType::TouchPad, QPointingDevice::PointerType::Finger,
                                  QInputDevice::Capability::Position | QInputDevice::Capability::Scroll | QInputDevice::Capability::PixelScroll, 2, 3);
        QWheelEvent ev(pos, w->mapToGlobal(pos), pixels, angle, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized, &tp);
        QCoreApplication::sendEvent(w, &ev);
    };

    // offered, not taken: nothing reaches the server
    QTRY_VERIFY(item("browserTakeControl"));
    QCOMPARE(shown("browserTakeControl"), QString("Take control"));
    QTest::mouseClick(w, Qt::LeftButton, {}, at(640, 418));
    QTest::keyClick(w, Qt::Key_A);
    wheelAt(at(640, 400), {0, -120}, {0, -15});
    QTest::qWait(120);
    QVERIFY(srv.posts.isEmpty());
    QVERIFY(w->isVisible());
    if (!qEnvironmentVariableIsEmpty("SB_SHOTS")) {
        QTest::mouseMove(w, at(900, 600));
        QTest::qWait(500);
        w->grabWindow().save(qEnvironmentVariable("SB_SHOTS") + "/browser-take-control.png");
    }

    // taken: busy until the launcher beside the browser has it (the answer waits for it)
    srv.holdTakes = true;
    click(item("browserTakeControl"));
    QTRY_COMPARE(srv.heldTakes.size(), 1);
    QVERIFY(item("browserTakeControl")->property("busy").toBool());
    QVERIFY(!item("browserTakeControl")->isEnabled());
    QCOMPARE(shown("browserTakeControl"), QString("Taking control…")); // (the label names the wait, its arc a moment later)
    QTRY_VERIFY(item("busyArc"));
    QTest::mouseClick(w, Qt::LeftButton, {}, at(640, 418)); // (not in control yet: nothing)
    QTest::qWait(100);
    QCOMPARE(srv.posts.size(), 1);
    srv.holdTakes = false;
    srv.answerTakes(200, R"({"control":"tok-1","idle_s":300})");
    QCOMPARE(srv.posts[0].route, QString("control"));
    QCOMPARE(srv.posts[0].body, (QJsonObject{{"action", "take"}, {"viewer", "view-1"}}));
    QVERIFY(srv.posts[0].head.contains("Switchboard-Client-Api: " + QByteArray::number(Backend::clientApi)));
    QTRY_VERIFY(item("browserControlBar"));
    ScreenServer::send(srv.last(), controlRec(true, true, 300));
    QVERIFY(item("browserControlOutline"));
    QCOMPARE(shown("browserControlNote"), QString("What you type goes to this page and to this chat's agent."));
    QCOMPARE(shown("browserViewerState"), QString("Live"));
    QCOMPARE(shown("browserControlHint"), QString("Hands back after 5 min without input"));
    QCOMPARE(shown("browserActionsMode"), QString("You're in control"));
    QVERIFY(item("browserGo") && item("browserBack") && item("browserForward") && item("browserReload"));
    QCOMPARE(item("browserGo")->property("text").toString(), QString()); // (never prefilled: the real address has values where M has …)
    QCOMPARE(shown("browserUrlHost"), QString("https://accounts.example.com"));
    QVERIFY(!item("browserTakeControl"));

    // a click, in the frame's pixels
    QTest::mouseClick(w, Qt::LeftButton, {}, at(640, 418));
    QTRY_VERIFY(acts().size() >= 2);
    QList<QJsonObject> ev = acts();
    QCOMPARE(ev[0].value("type").toString(), QString("down"));
    QCOMPARE(ev[1].value("type").toString(), QString("up"));
    QVERIFY2(qAbs(ev[0].value("x").toDouble() - 640) < 3 && qAbs(ev[0].value("y").toDouble() - 418) < 3, qPrintable(QJsonDocument(ev[0]).toJson()));
    QCOMPARE(srv.inputs().first().value("m").toInt(), 1);
    QCOMPARE(srv.inputs().first().value("seq").toInt(), 1);
    QCOMPARE(srv.inputs().first().value("control").toString(), QString("tok-1"));
    // a drag: down, moves (merged while one is on its way), up
    int before = int(srv.events().size());
    QTest::mousePress(w, Qt::LeftButton, {}, at(450, 260));
    for (int i = 1; i <= 8; ++i)
        QTest::mouseMove(w, at(450 + i * 40, 260));
    QTest::mouseRelease(w, Qt::LeftButton, {}, at(770, 260));
    QTRY_VERIFY(srv.events().size() > before + 1 && srv.events().last().value("type") == "up");
    ev = srv.events().mid(before);
    while (!ev.isEmpty() && ev.first().value("type") == "move") // (the hover to where it starts)
        ev.removeFirst();
    QVERIFY(!ev.isEmpty());
    QCOMPARE(ev.first().value("type").toString(), QString("down"));
    QVERIFY(ev.size() >= 3);
    QVERIFY2(ev.size() < 2 + 8, "moves merged");
    QVERIFY(qAbs(ev[ev.size() - 2].value("x").toDouble() - 770) < 3);
    // a wheel notch from a touchpad-tagged device (Hyprland): 100 CSS px down
    before = int(acts().size());
    wheelAt(at(640, 400), {0, -120}, {0, -15});
    QTRY_COMPARE(int(acts().size()), before + 1);
    QCOMPARE(lastOf(acts()).value("type").toString(), QString("wheel"));
    QCOMPARE(lastOf(acts()).value("dy").toDouble(), 100.0);
    // typing: a key by its code; a dead key sends nothing, its letter comes as committed text
    before = int(acts().size());
    QTest::keyClick(w, Qt::Key_A);
    QTRY_COMPARE(int(acts().size()), before + 2);
    QCOMPARE(acts()[before], (QJsonObject{{"type", "key"}, {"down", true}, {"code", "KeyA"}, {"key", "a"}}));
    QCOMPARE(acts()[before + 1], (QJsonObject{{"type", "key"}, {"down", false}, {"code", "KeyA"}, {"key", "a"}}));
    before = int(acts().size());
    QTest::keyClick(w, Qt::Key_Dead_Acute);
    QInputMethodEvent ime;
    ime.setCommitString("é");
    QVERIFY(w->focusObject() == dev);
    QCoreApplication::sendEvent(dev, &ime);
    QTRY_COMPARE(int(acts().size()), before + 1);
    QCOMPARE(lastOf(acts()), (QJsonObject{{"type", "text"}, {"text", "é"}}));
    // a paste: the clipboard, read on Ctrl+V only, as text with paste
    QGuiApplication::clipboard()->setText("314159");
    before = int(acts().size());
    QTest::keyClick(w, Qt::Key_V, Qt::ControlModifier);
    const QJsonObject pasted{{"type", "text"}, {"text", "314159"}, {"paste", true}};
    QTRY_VERIFY(acts().mid(before).contains(pasted));
    for (const QJsonObject &e : acts().mid(before)) // (Ctrl's own down and up may go: the V never does)
        QVERIFY2(e.value("code") != "KeyV", qPrintable(QJsonDocument(e).toJson()));
    // Esc is the page's while in control: the window stays
    before = int(acts().size());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_COMPARE(int(acts().size()), before + 2);
    QCOMPARE(acts()[before].value("code").toString(), QString("Escape"));
    QVERIFY(w->isVisible());
    // the user's own lines, and the agent's refused one
    ScreenServer::send(srv.last(), browserAction({{"t", double(now)}, {"kind", "click"}, {"by", "you"}, {"text", "clicked 'Sign in'"}, {"x", 640}, {"y", 418}}));
    auto logWords = [&] {
        QStringList out;
        for (QQuickItem *t : itemsNamed(w->contentItem(), "browserActionText")) out << t->property("text").toString();
        return out;
    };
    QTRY_COMPARE(logWords().size(), 3);
    QCOMPARE(logWords().last(), QString("You clicked 'Sign in'"));
    // back, reload, the address line (https:// added; another scheme refused, nothing sent)
    before = int(acts().size());
    click(item("browserReload"));
    QTRY_COMPARE(int(acts().size()), before + 1);
    QCOMPARE(lastOf(acts()), (QJsonObject{{"type", "nav"}, {"to", "reload"}}));
    auto *go = item("browserGo");
    go->forceActiveFocus();
    const int gone = dev->control()->property("idleLeft").toInt();
    ScreenServer::send(srv.last(), controlRec(true, true, gone - 100)); // (one comes every 5 s: the keyboard stays where it is)
    QTRY_VERIFY(dev->control()->property("idleLeft").toInt() <= gone - 100);
    QVERIFY(go->hasActiveFocus());
    go->setProperty("text", "javascript:alert(1)");
    QMetaObject::invokeMethod(go, "accepted");
    QTRY_COMPARE(shown("browserControlLine"), QString("Only http and https addresses open here."));
    go->setProperty("text", "example.com/help");
    QMetaObject::invokeMethod(go, "accepted");
    QTRY_COMPARE(lastOf(acts()), (QJsonObject{{"type", "go"}, {"url", "https://example.com/help"}}));
    QCOMPARE(go->property("text").toString(), QString());
    if (!qEnvironmentVariableIsEmpty("SB_SHOTS")) {
        QTest::mouseMove(w, at(900, 600));
        QTest::qWait(500);
        w->grabWindow().save(qEnvironmentVariable("SB_SHOTS") + "/browser-in-control.png");
    }
    // the last 30 s without input: a countdown
    ScreenServer::send(srv.last(), controlRec(true, true, 25));
    QTRY_VERIFY2(shown("browserControlHint").startsWith("Hands back in 0:2"), qPrintable(shown("browserControlHint")));
    QVERIFY(shown("browserControlHint").endsWith(" without input"));
    ScreenServer::send(srv.last(), controlRec(true, true, 300));
    QTRY_COMPARE(shown("browserControlHint"), QString("Hands back after 5 min without input"));
    // a prompt: answered with the user's text
    ScreenServer::send(srv.last(), meta(1, QJsonObject{{"type", "prompt"}, {"text", "Your name?"}}));
    QTRY_VERIFY(item("browserDialogAnswer"));
    QTRY_VERIFY(item("browserDialogAnswer")->hasActiveFocus());
    item("browserDialogAnswer")->setProperty("text", "Ada");
    ScreenServer::send(srv.last(), meta(1, QJsonObject{{"type", "prompt"}, {"text", "Your name?"}}) + controlRec(true, true, 290)); // (the same dialog again: the answer stays)
    QTRY_VERIFY(dev->control()->property("idleLeft").toInt() <= 290);
    QCOMPARE(item("browserDialogAnswer")->property("text").toString(), QString("Ada"));
    before = int(acts().size());
    click(item("browserDialogOk"));
    QTRY_COMPARE(int(acts().size()), before + 1);
    QCOMPARE(lastOf(acts()), (QJsonObject{{"type", "dialog"}, {"accept", true}, {"text", "Ada"}}));
    ScreenServer::send(srv.last(), meta(1));
    QTRY_VERIFY(!item("browserDialog"));
    dev->forceActiveFocus();
    // a page's dialog: its words as text, answered
    auto *asks = w->findChild<QQuickItem *>("browserDialog");
    asks->setProperty("settleMs", 600000);
    ScreenServer::send(srv.last(), meta(1, QJsonObject{{"type", "confirm"}, {"text", "<b>Leave</b> this page?"}}));
    QTRY_VERIFY(item("browserDialog"));
    QCOMPARE(shown("browserDialogText"), QString("<b>Leave</b> this page?"));
    // by the keyboard: on OK, Tab to Cancel and round; a key as it pops up isn't an answer
    QTRY_VERIFY(item("browserDialogOk")->hasActiveFocus());
    before = int(acts().size());
    QTest::keyClick(w, Qt::Key_Return);
    QTest::keyClick(w, Qt::Key_Tab);
    QVERIFY(item("browserDialogCancel")->hasActiveFocus());
    if (!qEnvironmentVariableIsEmpty("SB_SHOTS")) {
        QTest::qWait(300);
        w->grabWindow().save(qEnvironmentVariable("SB_SHOTS") + "/browser-dialog.png");
    }
    QCOMPARE(int(acts().size()), before);
    asks->setProperty("settling", false);
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_COMPARE(int(acts().size()), before + 1);
    QCOMPARE(lastOf(acts()), (QJsonObject{{"type", "dialog"}, {"accept", false}}));
    ScreenServer::send(srv.last(), meta(1));
    QTRY_VERIFY(!item("browserDialog"));
    QVERIFY(dev->hasActiveFocus()); // (the page's again)
    ScreenServer::send(srv.last(), meta(1, QJsonObject{{"type", "confirm"}, {"text", "<b>Leave</b> this page?"}}));
    QTRY_VERIFY(item("browserDialog"));
    before = int(acts().size());
    click(item("browserDialogOk"));
    QTRY_COMPARE(int(acts().size()), before + 1);
    QCOMPARE(lastOf(acts()), (QJsonObject{{"type", "dialog"}, {"accept", true}}));
    ScreenServer::send(srv.last(), meta(1));
    QTRY_VERIFY(!item("browserDialog"));
    // leaving a page: Chrome gives no words for it
    ScreenServer::send(srv.last(), meta(1, QJsonObject{{"type", "beforeunload"}, {"text", ""}}));
    QTRY_VERIFY(item("browserDialog"));
    QCOMPARE(shown("browserDialogText"), QString("Leave this page? What you entered may be lost."));
    ScreenServer::send(srv.last(), meta(1));
    QTRY_VERIFY(!item("browserDialog"));
    // 429: its words, still in control
    srv.onPost = [](const ScreenServer::Post &p, int &st, QByteArray &body) {
        if (p.route != "input") return false;
        st = 429;
        body = R"({"error":"too fast"})";
        return true;
    };
    dev->forceActiveFocus();
    QTest::keyClick(w, Qt::Key_B);
    QTRY_COMPARE(shown("browserControlNote"), QString("too fast"));
    QVERIFY(item("browserControlBar"));
    // 409: not in control any more
    srv.onPost = [](const ScreenServer::Post &p, int &st, QByteArray &body) {
        if (p.route != "input") return false;
        st = 409;
        body = "{\"error\":\"you're not in control\"}";
        return true;
    };
    QTest::keyClick(w, Qt::Key_C);
    QTRY_VERIFY(!item("browserControlBar"));
    QCOMPARE(shown("browserControlLine"), QString("You're no longer in control: you're not in control."));
    ScreenServer::send(srv.last(), controlRec(false, false, 0, "5 minutes without input")); // (why, to the holder's stream)
    QTRY_COMPARE(shown("browserControlLine"), QString("You're no longer in control: 5 minutes without input."));
    QVERIFY(item("browserTakeControl"));
    srv.onPost = nullptr;
    // nothing sent once it's over
    int posts = int(srv.posts.size());
    QTest::mouseClick(w, Qt::LeftButton, {}, at(640, 418));
    QTest::keyClick(w, Qt::Key_D);
    QTest::qWait(120);
    QCOMPARE(int(srv.posts.size()), posts);
    // another viewer holds it: the button says so, disabled
    ScreenServer::send(srv.last(), controlRec(true, false, 290));
    QTRY_COMPARE(shown("browserTakeControl"), QString("Another viewer is in control"));
    QVERIFY(!item("browserTakeControl")->isEnabled());
    QCOMPARE(shown("browserActionsMode"), QString("A viewer is in control"));
    QCOMPARE(shown("browserControlLine"), QString()); // (theirs now: why this app's ended is past)
    if (!qEnvironmentVariableIsEmpty("SB_SHOTS")) {
        QTest::qWait(400);
        w->grabWindow().save(qEnvironmentVariable("SB_SHOTS") + "/browser-another-in-control.png");
    }
    // free again: taken, then Hand back; taken, then Ctrl+Alt+Esc
    ScreenServer::send(srv.last(), controlRec(false, false, 0));
    QTRY_VERIFY(item("browserTakeControl") && item("browserTakeControl")->isEnabled());
    // a take that loses the race: 409, its words, the button back
    srv.holdTakes = true;
    click(item("browserTakeControl"));
    QTRY_COMPARE(srv.heldTakes.size(), 1);
    srv.holdTakes = false;
    srv.answerTakes(409, R"({"error":"another viewer is in control"})");
    QTRY_COMPARE(shown("browserControlLine"), QString("another viewer is in control"));
    QVERIFY(!item("browserControlBar"));
    QTRY_VERIFY(item("browserTakeControl") && item("browserTakeControl")->isEnabled());
    click(item("browserTakeControl"));
    QTRY_VERIFY(item("browserHandBack"));
    click(item("browserHandBack"));
    QTRY_VERIFY(!srv.posts.isEmpty() && lastPost().value("action") == "release");
    QCOMPARE(lastPost(), (QJsonObject{{"action", "release"}, {"control", "tok-1"}}));
    QTRY_VERIFY(item("browserTakeControl") && item("browserTakeControl")->isEnabled());
    QCOMPARE(shown("browserControlLine"), QString()); // (handed back by the user: nothing to explain)
    click(item("browserTakeControl"));
    QTRY_VERIFY(item("browserControlBar"));
    dev->forceActiveFocus();
    QTest::keyClick(w, Qt::Key_Escape, Qt::ControlModifier | Qt::AltModifier);
    QTRY_VERIFY(!item("browserControlBar"));
    QTRY_VERIFY(lastPost().value("action") == "release");
    for (const QJsonObject &e : srv.events()) // (the app's own: never sent)
        QVERIFY2(!(e.value("code") == "Escape" && e.value("mods").toInt() == 3), "Ctrl+Alt+Esc was sent");
    // control ends with a page's dialog open, by the keys or by the server: Tab still gets round
    for (const bool byServer : {false, true}) {
        QTRY_VERIFY(item("browserTakeControl") && item("browserTakeControl")->isEnabled());
        click(item("browserTakeControl"));
        QTRY_VERIFY(item("browserControlBar"));
        ScreenServer::send(srv.last(), meta(1, QJsonObject{{"type", "confirm"}, {"text", "Reserve?"}}));
        QTRY_VERIFY(item("browserDialogOk") && item("browserDialogOk")->hasActiveFocus());
        if (byServer)
            ScreenServer::send(srv.last(), controlRec(false, false, 0, "5 minutes without input"));
        else
            QTest::keyClick(w, Qt::Key_Escape, Qt::ControlModifier | Qt::AltModifier);
        QTRY_VERIFY(!item("browserControlBar"));
        QTRY_VERIFY(item("browserTakeControl") && item("browserTakeControl")->isEnabled());
        QVERIFY(item("browserDialog"));
        for (int i = 0; i < 6 && !item("browserTakeControl")->hasActiveFocus(); ++i)
            QTest::keyClick(w, Qt::Key_Tab);
        QVERIFY(item("browserTakeControl")->hasActiveFocus());
        ScreenServer::send(srv.last(), meta(1));
        QTRY_VERIFY(!item("browserDialog"));
    }
    // the stream breaks while in control (a record no stream has): handed back at once, said why
    QTRY_VERIFY(item("browserTakeControl") && item("browserTakeControl")->isEnabled()); // (the release answered)
    click(item("browserTakeControl"));
    QTRY_VERIFY(item("browserControlBar"));
    posts = int(srv.posts.size());
    ScreenServer::send(srv.last(), QByteArray("F\x7f\xff\xff\xff", 5));
    QTRY_VERIFY(!item("browserControlBar"));
    QTRY_COMPARE(int(srv.posts.size()), posts + 1);
    QCOMPARE(lastPost(), (QJsonObject{{"action", "release"}, {"control", "tok-1"}}));
    QCOMPARE(shown("browserControlLine"), QString("You're no longer in control: the page's stream was broken."));
    QCOMPARE(shown("deviceViewerNoticeText"), QString("The page's stream was broken."));
    click(item("deviceViewerAgain"));
    QTRY_COMPARE(dev->state(), QString("live"));
    // a key held when the view loses focus: its up is sent
    QTRY_VERIFY(item("browserTakeControl") && item("browserTakeControl")->isEnabled()); // (the release answered)
    click(item("browserTakeControl"));
    QTRY_VERIFY(item("browserControlBar"));
    dev->forceActiveFocus();
    before = int(acts().size());
    QTest::keyPress(w, Qt::Key_Shift);
    QTRY_COMPARE(int(acts().size()), before + 1);
    item("browserGo")->forceActiveFocus();
    QTRY_COMPARE(int(acts().size()), before + 2);
    QCOMPARE(lastOf(acts()), (QJsonObject{{"type", "key"}, {"down", false}, {"code", "ShiftLeft"}}));
    QTest::keyRelease(w, Qt::Key_Shift);
    // a new picture (another page: n 2) is named before its first frame: until that frame is
    // drawn the user still sees picture 1, and a click says so (the server drops it)
    dev->forceActiveFocus();
    const int drawn = dev->frames();
    int inputs = int(srv.inputs().size());
    ScreenServer::send(srv.last(), meta(2));
    QTRY_COMPARE(dev->meta().value("n").toInt(), 2);
    QTest::mouseClick(w, Qt::LeftButton, {}, at(200, 600));
    QTRY_VERIFY(int(srv.inputs().size()) > inputs && srv.events().last().value("type") == "up");
    for (const QJsonObject &in : srv.inputs().mid(inputs))
        QCOMPARE(in.value("m").toInt(), 1);
    {
        char t[8];
        qToBigEndian<quint64>(quint64(now + 1000), t);
        ScreenServer::send(srv.last(), screenRecord('F', QByteArray(t, 8) + jpeg));
    }
    QTRY_COMPARE(dev->frames(), drawn + 1);
    inputs = int(srv.inputs().size());
    QTest::mouseClick(w, Qt::LeftButton, {}, at(200, 600));
    QTRY_VERIFY(int(srv.inputs().size()) > inputs && srv.events().last().value("type") == "up");
    QCOMPARE(srv.inputs().last().value("m").toInt(), 2);
    // the window closed while in control: handed back at once
    posts = int(srv.posts.size());
    w->close();
    QTRY_COMPARE(int(srv.posts.size()), posts + 1);
    QCOMPARE(lastPost().value("action").toString(), QString("release"));
    o.reset();
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// One click, two cues: the agent's click as a pointer with its name where it landed and its row
// lit, each click anew; a later action is the newest while the click's row stays lit; the name
// turns inwards at the picture's edge; a user's click a ring without them; nothing once the page
// changes; nothing opens when the desktop asks for reduced motion.
void SwitchboardTests::browserClickOnPageAndLog() {
    const double now = double(QDateTime::currentMSecsSinceEpoch());
    ScreenServer srv;
    srv.onOpen = [&](QTcpSocket *s) {
        ScreenServer::send(s, browserMeta("http://localhost:3000/trips", "Trips", 2, 1, 1280, 800)
                                  + browserAction({{"t", now - 3000}, {"kind", "navigate"}, {"text", "went to http://localhost:3000/trips"}})
                                  + screenFrameAt(Qt::white, 1280, 800, qint64(now)));
    };
    QmlHarness h(200, 200, srv.url());
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Check tour availability"}, {"status", "running"}});
    h.backend.handleEvent(resourceEv(browserRes("th", "running", qint64(now), 1)));
    h.backend.setEngine(h.view.engine());
    QVERIFY(h.load("import QtQuick\nItem {}"));
    QQmlComponent c(h.view.engine(), QUrl("qrc:/DeviceViewer.qml"));
    std::unique_ptr<QObject> o(c.createWithInitialProperties({{"threadId", "th"}, {"kind", "browser"}}, h.view.rootContext()));
    QVERIFY2(o, qPrintable(c.errorString()));
    auto *w = qobject_cast<QQuickWindow *>(o.get());
    auto *dev = qobject_cast<DeviceScreen *>(w->findChild<QObject *>("deviceScreen"));
    QQuickItem *marker = itemsNamed(w->contentItem(), "browserClickRing").value(0);
    QVERIFY(dev && marker);
    dev->clickHoldMs = 600000; // (shown until the test is done with it)
    marker->setProperty("nameMs", 600000);
    w->show();
    QVERIFY(QTest::qWaitForWindowExposed(w));
    QTRY_COMPARE(dev->frames(), 1);
    QVERIFY(!marker->isVisible());
    auto rows = [&] { return itemsNamed(w->contentItem(), "browserAction"); };
    auto lit = [&] {
        QStringList out;
        for (QQuickItem *r : rows())
            if (r->property("lit").toBool()) out << r->property("text").toString();
        return out.join("|");
    };
    auto click = [&](const char *what, double x, double y, const QString &by = {}) {
        QJsonObject a{{"t", now}, {"kind", "click"}, {"text", what}, {"x", x}, {"y", y}};
        if (!by.isEmpty()) a["by"] = by;
        ScreenServer::send(srv.last(), browserAction(a));
    };
    QSignalSpy landings(marker, SIGNAL(landingChanged()));
    click("clicked 'Italy'", 200, 300);
    QTRY_COMPARE(lit(), QString("clicked 'Italy'"));
    QVERIFY(marker->isVisible() && marker->property("named").toBool() && !marker->property("mine").toBool());
    QTRY_COMPARE(landings.size(), 2); // (opened, done)
    QQuickItem *name = itemsNamed(marker, "clickMarkerName").value(0);
    QVERIFY(name->x() > 0);
    // a screenshot after it: the newest row, the click's still lit
    ScreenServer::send(srv.last(), browserAction({{"t", now}, {"kind", "shot"}}));
    QTRY_COMPARE(rows().size(), 3);
    QCOMPARE(lit(), QString("clicked 'Italy'"));
    for (QQuickItem *r : rows())
        QCOMPARE(r->property("newest").toBool(), r->property("kind").toString() == "shot");
    // the same place again is another click; near the right edge the name turns inwards
    click("clicked 'Italy'", 200, 300);
    QTRY_COMPARE(landings.size(), 4);
    click("clicked 'Menu'", 1270, 790);
    QTRY_COMPARE(lit(), QString("clicked 'Menu'"));
    QVERIFY(name->x() < 0 && name->y() < 0);
    // the desktop asks for reduced motion: there at once, nothing opens
    QTRY_COMPARE(landings.size(), 6);
    h.theme.setReducedMotion(true);
    click("clicked 'Dates'", 640, 400);
    QTRY_COMPARE(lit(), QString("clicked 'Dates'"));
    QVERIFY(marker->isVisible() && marker->property("named").toBool());
    QCOMPARE(landings.size(), 6);
    // another viewer's click: a ring, no name
    click("clicked 'Book'", 640, 500, "user");
    QTRY_COMPARE(lit(), QString("clicked 'Book'"));
    QTRY_VERIFY(!marker->property("named").toBool()); // (landed)
    QCOMPARE(landings.size(), 6);
    QVERIFY(marker->isVisible() && !marker->property("named").toBool() && !itemsNamed(marker, "clickMarkerTip").value(0)->isVisible());
    // another page: gone from both
    ScreenServer::send(srv.last(), browserMeta("http://localhost:3000/booked", "Booked", 2, 1, 1280, 800, 2));
    QTRY_VERIFY(!marker->isVisible());
    QCOMPARE(lit(), QString());
    w->close();
    o.reset();
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The desktop's reduced motion, from the settings portal: read once, then followed; another
// setting's change is nothing to it, and without a portal or the key there's no preference.
void SwitchboardTests::reducedMotionFollowsTheDesktop() {
    PrivateBus bus;
    if (!bus.start()) {
        if (qEnvironmentVariableIsSet("CI"))
            QFAIL("dbus-daemon didn't start: the desktop's reduced motion isn't tested");
        QSKIP("no working dbus session bus here");
    }
    qDBusRegisterMetaType<PortalSettings>();
    QDBusConnection svc = QDBusConnection::connectToBus(bus.address, "sb-test-service");
    QDBusConnection app = QDBusConnection::connectToBus(bus.address, "sb-test-app");
    QVERIFY(svc.isConnected() && app.isConnected());
    auto settled = [](MotionPreference &m) { return m.findChildren<QDBusPendingCallWatcher *>().isEmpty(); };
    MotionPreference none(app);
    QTRY_VERIFY(settled(none));
    QVERIFY(!none.reduced());
    FakeSettingsPortal portal;
    const QString group = "org.freedesktop.appearance";
    portal.all = {{group, {{"color-scheme", 1u}}}};
    QVERIFY(svc.registerObject("/org/freedesktop/portal/desktop", &portal, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    QVERIFY(svc.registerService("org.freedesktop.portal.Desktop"));
    QTRY_COMPARE(portal.reads, 1); // (`none` hears the portal start)
    MotionPreference unset(app);
    QTRY_VERIFY(settled(unset));
    QCOMPARE(portal.reads, 2);
    QVERIFY(!unset.reduced());
    portal.all[group]["reduced-motion"] = 1u;
    MotionPreference on(app);
    Theme theme(m_data.path());
    connect(&on, &MotionPreference::changed, &theme, &Theme::setReducedMotion);
    QTRY_VERIFY(theme.reducedMotion());
    emit portal.SettingChanged(group, "contrast", QDBusVariant(0u));
    emit portal.SettingChanged(group, "reduced-motion", QDBusVariant(0u));
    QTRY_VERIFY(!theme.reducedMotion());
    // a portal that starts after the app
    QVERIFY(!none.reduced());
    QVERIFY(svc.unregisterService("org.freedesktop.portal.Desktop") && svc.registerService("org.freedesktop.portal.Desktop"));
    QTRY_VERIFY(none.reduced());
}

void SwitchboardTests::browserEgressBlocked() {
    ChatModel m;
    m.apply(QVariantMap{{"id", 1}, {"type", "egress_blocked"}, {"ts", 1}, {"payload", QVariantMap{{"host", "fonts.example-cdn.com"}, {"reason", "not allowed"}, {"via", "browser"}}}});
    QCOMPARE(m.data(m.index(0), ChatModel::TextRole).toString(), QString("Network blocked for the browser: fonts.example-cdn.com (not allowed)"));
}

// Android devices against a real server (switchboard-core's swbctl serve, scratch data):
// Settings' Android card as the server describes it, the project's switch, version and shape
// and the licence's line; with SB_E2E_ANDROID_SETUP=1, Set up through the card (accepts the
// licence, downloads the emulator and the default version, boots its first device once),
// its progress live until ready (SB_E2E_ANDROID_WAIT seconds, 1800 by default), and the
// project's readiness after it. Skipped without SB_E2E_SERVER and SB_E2E_PROJECT.
// The browser's settings against a real server (SB_E2E_SERVER, SB_E2E_PROJECT; a scratch one:
// it changes the project's browser options and puts them back): the Settings card from the
// server's setup, the project's row, its shape, WebGL, off and the default, each PATCH read back.
void SwitchboardTests::browserReachesAServer() {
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
    w->resize(1440, 960);
    b.loadMachines();
    QTRY_VERIFY_WITH_TIMEOUT(b.resourcesSupported(), 10000);
    auto visibleTexts = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(w->contentItem(), name))
            if (t->isVisible()) out << t->property("text").toString();
        return out;
    };
    auto shown = [&](const char *name) {
        for (QQuickItem *t : itemsNamed(w->contentItem(), name))
            if (t->isVisible()) return t;
        return static_cast<QQuickItem *>(nullptr);
    };
    auto click = [&](QQuickItem *i) { QTest::mouseClick(w, Qt::LeftButton, {}, i->mapToScene({i->width() / 2, i->height() / 2}).toPoint()); };
    QNetworkAccessManager nam;
    auto send = [&](const QByteArray &method, const QString &path, const QByteArray &body = {}) {
        QNetworkRequest rq(QUrl(server + "/api/v1" + path));
        rq.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        rq.setRawHeader("Switchboard-Client-Api", QByteArray::number(Backend::clientApi));
        QNetworkReply *reply = nam.sendCustomRequest(rq, method, body);
        (void)QTest::qWaitFor([&] { return reply->isFinished(); }, 10000);
        const QVariantMap out = QJsonDocument::fromJson(reply->readAll()).object().toVariantMap();
        reply->deleteLater();
        return out;
    };
    auto project = [&] { return send("GET", "/projects/" + pid).value("project").toMap(); };
    send("PATCH", "/projects/" + pid, R"({"browser":"","browser_shape":"","browser_webgl":false})");
    const QVariantMap setup = send("GET", "/resources/setup").value("browser").toMap();
    if (setup.isEmpty())
        QSKIP("the server has no browser");

    // Settings → Docker & devices: the Browser card, from the server's setup
    QObject *settings = w->findChild<QObject *>("settings");
    QVERIFY(settings);
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 10));
    QTRY_VERIFY_WITH_TIMEOUT(!visibleTexts("browserMachineState").isEmpty(), 10000);
    QCOMPARE(visibleTexts("browserChromeText"), QStringList{QString("Chrome %1 · pinned with this server").arg(setup.value("chrome").toString())});
    QCOMPARE(shown("browserOn")->property("checked").toBool(), setup.value("on").toBool());
    QTRY_COMPARE_WITH_TIMEOUT(visibleTexts("browserSetting:browser_memory_gb"), QStringList{setup.value("memory_gb").toString()}, 10000);
    QCOMPARE(visibleTexts("browserSetting:browser_idle_quiet_min"), QStringList{setup.value("idle_quiet_min").toString()});
    qInfo() << "browser machines:" << visibleTexts("browserMachineState");
    mw.shot(w, "e2e-settings-browser");
    QMetaObject::invokeMethod(settings, "close");

    // the project: on by default, its shapes from the server, WebGL, off, the default again
    b.openProjectSettings(pid, "resources");
    QTRY_VERIFY_WITH_TIMEOUT(shown("projectBrowserSwitch"), 10000);
    QTest::qWait(500); // (the dialog's entrance)
    QCOMPARE(shown("projectBrowserSwitch")->property("checked").toBool(), setup.value("on").toBool());
    QVERIFY(!shown("projectBrowserDefault"));
    const auto shapeWord = [](const QString &id) { return id == "desktop" ? QString("Desktop") : id == "laptop" ? QString("Laptop") : id == "tablet" ? QString("Tablet") : id; };
    QStringList want;
    for (const QVariant &v : setup.value("shapes").toList()) {
        const QVariantMap m = v.toMap();
        const QString t = QString("%1 · %2×%3").arg(shapeWord(m.value("id").toString())).arg(m.value("width").toInt()).arg(m.value("height").toInt());
        want << (want.isEmpty() ? t + " (default)" : t);
    }
    QTRY_COMPARE_WITH_TIMEOUT(shown("projectBrowserShape")->property("model").toStringList(), want, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!visibleTexts("browserReadinessLine").isEmpty(), 10000);
    qInfo() << "project readiness:" << visibleTexts("browserReadinessLine");
    mw.shot(w, "e2e-project-browser");
    QMetaObject::invokeMethod(shown("projectBrowserShape"), "activated", Q_ARG(int, 2));
    QTRY_COMPARE_WITH_TIMEOUT(project().value("browser_shape").toString(), setup.value("shapes").toList().value(2).toMap().value("id").toString(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(shown("projectBrowserShape")->isEnabled(), 10000);
    QMetaObject::invokeMethod(shown("projectBrowserShape"), "activated", Q_ARG(int, 0));
    QTRY_COMPARE_WITH_TIMEOUT(project().value("browser_shape").toString(), setup.value("shapes").toList().value(0).toMap().value("id").toString(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(shown("projectBrowserWebgl")->isEnabled(), 10000);
    click(shown("projectBrowserWebgl"));
    QTRY_VERIFY_WITH_TIMEOUT(project().value("browser_webgl").toBool(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(shown("projectBrowserSwitch")->isEnabled(), 10000);
    click(shown("projectBrowserSwitch"));
    QTRY_COMPARE_WITH_TIMEOUT(project().value("browser").toString(), QString("off"), 10000);
    QVERIFY(!project().value("browser_default").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(shown("projectBrowserDefault"), 10000);
    click(shown("projectBrowserDefault"));
    QTRY_VERIFY_WITH_TIMEOUT(project().value("browser_default").toBool(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!shown("projectBrowserDefault"), 10000);
    send("PATCH", "/projects/" + pid, R"({"browser":"","browser_shape":"","browser_webgl":false})");
    QMetaObject::invokeMethod(w->findChild<QObject *>("projectDlg"), "close");

    // take control: the server's own machine offers it; its routes take the app's header (a
    // chat without a browser: the server's refusal, in its words; input without control: 409, the end)
    bool offered = false;
    for (const QVariant &m : b.machines())
        if (m.toMap().value("id") == "local")
            offered = m.toMap().value("capability").toMap().value("browser").toMap().value("control").toBool();
    QVERIFY2(offered, "capability.browser.control on the server's own machine");
    BrowserControl ctl;
    ctl.setSender([&b](const QString &route, const QByteArray &body, BrowserControl::Answer answer) { b.postBrowser("th_no_such_chat", route, body, answer); });
    ctl.setViewer("v-e2e");
    ctl.take();
    QTRY_COMPARE_WITH_TIMEOUT(ctl.state(), QString("off"), 10000);
    qInfo() << "take, no browser:" << ctl.error();
    QVERIFY2(!ctl.error().isEmpty() && !ctl.error().contains("header"), qPrintable(ctl.error()));
    int status = -1;
    QByteArray answer;
    b.postBrowser("th_no_such_chat", "input", R"({"control":"x","seq":1,"m":1,"events":[{"type":"move","x":1,"y":1}]})", [&](int st, const QByteArray &body) { status = st; answer = body; });
    QTRY_VERIFY_WITH_TIMEOUT(status != -1, 10000);
    qInfo() << "input without control:" << status << answer;
    QCOMPARE(status, 409);
}
