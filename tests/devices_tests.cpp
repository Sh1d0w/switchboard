#include "switchboard_tests.h"

// ---- Android devices (switchboard-core: docs/site/reference/client-contract.md, "Android devices", "The live screen") ----

// The live screen's records, from a stream cut at every possible place: each cut gives the
// same records, whole; a record longer than any frame breaks the stream instead of being waited for.
void SwitchboardTests::deviceScreenRecords() {
    const QByteArray meta = screenMeta(72, 160, 2), frame = screenFrame(Qt::red), keep = screenRecord('K', {}),
                     end = screenRecord('E', R"({"reason":"the device stopped","by":"agent"})"), later = screenRecord('X', "a later kind");
    const QByteArray all = meta + frame + keep + later + end;
    for (int cut = 0; cut <= all.size(); ++cut) {
        for (int cut2 = cut; cut2 <= all.size(); cut2 += 97) {
            ScreenRecords rs;
            QList<ScreenRecords::Record> got;
            QVERIFY(rs.feed(all.left(cut), &got));
            QVERIFY(rs.feed(all.mid(cut, cut2 - cut), &got));
            QVERIFY(rs.feed(all.mid(cut2), &got));
            QCOMPARE(got.size(), 5);
            QCOMPARE(got[0].type, 'M');
            QCOMPARE(QJsonDocument::fromJson(got[0].payload).object().value("viewers").toInt(), 2);
            QCOMPARE(got[1].type, 'F');
            QCOMPARE(got[1].payload, frame.mid(5));
            QCOMPARE(got[2].type, 'K');
            QVERIFY(got[2].payload.isEmpty());
            QCOMPARE(got[3].type, 'X');
            QCOMPARE(got[4].type, 'E');
            QCOMPARE(rs.pending(), 0);
        }
    }
    // one byte at a time
    ScreenRecords rs;
    QList<ScreenRecords::Record> got;
    for (char c : all)
        QVERIFY(rs.feed(QByteArray(1, c), &got));
    QCOMPARE(got.size(), 5);
    // a length past any frame: broken, and stays so
    ScreenRecords bad;
    QByteArray huge(1, 'F');
    char len[4];
    qToBigEndian<quint32>(quint32(ScreenRecords::maxRecord + 1), len);
    huge.append(len, 4);
    QVERIFY(!bad.feed(huge, &got));
    QVERIFY(!bad.feed(keep, &got));
}

// A frame's JPEG: decoded; garbage or a cut one gives nothing; one whose header says it is
// larger than any screen is refused by its size, before any of its pixels are made. And a
// picture still being decoded when the view's chat changes never shows in the new chat.
void SwitchboardTests::deviceScreenFrames() {
    const QByteArray jpeg = jpegOf(Qt::red, 72, 160);
    QCOMPARE(DeviceScreen::decodeFrame(jpeg).size(), QSize(72, 160));
    QVERIFY(DeviceScreen::decodeFrame("not a picture at all").isNull());
    QVERIFY(DeviceScreen::decodeFrame({}).isNull());
    QVERIFY(DeviceScreen::decodeFrame(jpeg.left(40)).isNull());
    // the same picture, its header saying 5000 x 5000 (SOF0: FF C0, length, precision, height, width)
    QByteArray big = jpeg;
    const qsizetype sof = big.indexOf(QByteArray("\xff\xc0", 2));
    QVERIFY(sof > 0);
    qToBigEndian<quint16>(5000, big.data() + sof + 5);
    qToBigEndian<quint16>(5000, big.data() + sof + 7);
    QVERIFY(5000 > DeviceScreen::maxFrameSide);
    QVERIFY(DeviceScreen::decodeFrame(big).isNull());

    DeviceScreen dev;
    dev.setThreadId("one");
    dev.decode(jpeg);          // (on its way, off this thread)
    dev.decode(jpeg);          // (and one waiting behind it)
    dev.setThreadId("two");
    QTest::qWait(300);
    QVERIFY(!dev.hasFrame());
    QCOMPARE(dev.frames(), 0);
    dev.decode(jpeg);          // the new chat's own shows
    QTRY_COMPARE(dev.frames(), 1);
}

// The live screen from a server: the request carries the client header and nothing else; the
// first M and frame make it live, the newest frame shows fitted (never past 2x), a new size
// (the device turned) refits it, records cut at odd places change nothing, E ends it with its
// reason and the connection; a connection lost without E is tried again and then reads the
// device's state (409); a fifth viewer is told so (429); inactive, it holds no connection.
void SwitchboardTests::deviceScreenStream() {
    ScreenServer srv;
    srv.onOpen = [](QTcpSocket *s) { ScreenServer::send(s, screenMeta(72, 160, 1) + screenFrame(Qt::red), 7); };
    LightTheme light;
    QmlHarness h(400, 400, srv.url());
    h.view.rootContext()->setContextProperty("theme", light.theme.get());
    QVERIFY2(h.load("import QtQuick\nimport Switchboard\nRectangle { color: Ui.bg;"
                    " property bool on: true;"
                    " DeviceScreen { objectName: \"dev\"; anchors.fill: parent; server: backend; threadId: \"th\"; active: parent.on } }"),
             qPrintable(h.warnings.join("\n")));
    auto *dev = qobject_cast<DeviceScreen *>(h.find("dev"));
    QVERIFY(dev);
    dev->retryDelays = {50, 50, 50};
    QTRY_COMPARE(dev->state(), QString("live"));
    QTRY_COMPARE(dev->frames(), 1);
    QCOMPARE(srv.open(), 1);
    QCOMPARE(srv.heads.size(), 1);
    const QByteArray head = srv.heads[0];
    QVERIFY2(head.startsWith("GET /api/v1/threads/th/resources/android/screen HTTP/1.1"), head.constData());
    QVERIFY2(head.contains("Switchboard-Client-Api: " + QByteArray::number(Backend::clientApi)), head.constData());
    QCOMPARE(dev->viewers(), 1);
    QCOMPARE(dev->meta().value("max_fps").toInt(), 5);
    // fitted: 72x160 in 400x400 would be 2.5x; never past 2x, centred
    QCOMPARE(dev->picture(), QRectF(128, 40, 144, 320));
    auto colourAt = [&](QPointF p) { return h.view.grabWindow().pixelColor(p.toPoint()); };
    QTRY_VERIFY(colourAt(dev->picture().center()).red() > 200 && colourAt(dev->picture().center()).green() < 60);

    // a newer frame, cut into 3-byte pieces, and two at once: the newest shows
    QTcpSocket *s = srv.last();
    ScreenServer::send(s, screenFrame(Qt::green) + screenRecord('K', {}) + screenFrame(Qt::blue), 3);
    QTRY_VERIFY(colourAt(dev->picture().center()).blue() > 200 && colourAt(dev->picture().center()).red() < 60);
    // turned: a new M and frames of the new size; refitted, a second viewer counted
    ScreenServer::send(s, screenMeta(160, 72, 2, 1) + screenFrame(Qt::red, 160, 72), 11);
    QTRY_COMPARE(dev->frameSize(), QSize(160, 72));
    QCOMPARE(dev->viewers(), 2);
    QCOMPARE(dev->meta().value("rotation").toInt(), 1);
    QCOMPARE(dev->picture(), QRectF(40, 128, 320, 144));
    h.shot("device-screen-stream");

    // E: the end, its reason; the app closes its side
    ScreenServer::send(s, screenRecord('E', R"({"reason":"the device stopped","by":"agent"})"), 4);
    QTRY_COMPARE(dev->state(), QString("ended"));
    QCOMPARE(dev->message(), QString("the device stopped"));
    QCOMPARE(dev->endedBy(), QString("agent"));
    QTRY_COMPARE(srv.open(), 0);
    QTest::qWait(200);
    QCOMPARE(srv.heads.size(), 1); // (no retry after an end)

    // watched again; then the connection goes without E: tried again, and the device has stopped
    dev->restart();
    QTRY_COMPARE(dev->state(), QString("live"));
    QCOMPARE(srv.heads.size(), 2);
    srv.status = 409;
    srv.last()->disconnectFromHost();
    QTRY_COMPARE(dev->state(), QString("error"));
    QCOMPARE(dev->status(), 409);
    QCOMPARE(dev->message(), QString("The device isn't running. The agent starts it when it needs it."));
    QCOMPARE(srv.heads.size(), 3);

    // a fifth viewer
    srv.status = 429;
    dev->restart();
    QTRY_COMPARE(dev->status(), 429);
    QCOMPARE(dev->state(), QString("error"));
    QCOMPARE(dev->message(), QString("4 are watching already.")); // (the server's words, as a sentence: as Android)
    srv.status = 503;
    dev->restart();
    QTRY_COMPARE(dev->status(), 503);
    QCOMPARE(dev->message(), QString("The device's machine isn't answering."));
    QCOMPARE(DeviceScreen::words(404, "this chat has no such resource"), QString("This chat has no Android device now."));
    QCOMPARE(DeviceScreen::words(429, ""), QString("4 are watching already."));
    QCOMPARE(DeviceScreen::words(500, ""), QString("Couldn't open the screen (HTTP 500)."));
    QCOMPARE(DeviceScreen::words(500, "not today!"), QString("Not today!"));

    // inactive (the window hidden): no connection; active again: watched again
    srv.status = 200;
    dev->restart();
    QTRY_COMPARE(srv.open(), 1);
    QVERIFY(h.view.rootObject()->setProperty("on", false));
    QTRY_COMPARE(srv.open(), 0);
    QCOMPARE(dev->state(), QString("idle"));
    QVERIFY(!dev->streaming());
    QVERIFY(h.view.rootObject()->setProperty("on", true));
    QTRY_COMPARE(srv.open(), 1);
    QTRY_COMPARE(dev->state(), QString("live"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The viewer's window: whose device (the chat's title, the version and shape, the machine),
// how many watch, the stream's words; minimised it lets go of the stream and takes it again
// when shown; closed, it ends it. Nothing in it sends anything to the device.
void SwitchboardTests::deviceViewerWindow() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    ScreenServer srv;
    srv.onOpen = [](QTcpSocket *s) { ScreenServer::send(s, screenMeta(72, 160, 2) + screenFrame(QColor("#3ddc84")), 9); };
    LightTheme light;
    QmlHarness h(200, 200, srv.url());
    h.view.rootContext()->setContextProperty("theme", light.theme.get());
    h.backend.m_threads.insert("th", QVariantMap{{"id", "th"}, {"project_id", "pj"}, {"title", "Fix checkout flow"}, {"status", "running"}});
    h.backend.m_machines = {QVariantMap{{"id", "m1"}, {"name", "gmktec"}, {"capability", QVariantMap{{"android", QVariantMap{{"tier", "device"}, {"limit", 0}}}}}}};
    h.backend.handleEvent(resourceEv(device("th", "running", now, 1)));
    h.backend.setEngine(h.view.engine());
    QVERIFY(h.load("import QtQuick\nItem {}"));
    QQmlComponent c(h.view.engine(), QUrl("qrc:/DeviceViewer.qml"));
    std::unique_ptr<QObject> o(c.createWithInitialProperties({{"threadId", "th"}}, h.view.rootContext()));
    QVERIFY2(o, qPrintable(c.errorString()));
    auto *w = qobject_cast<QQuickWindow *>(o.get());
    QVERIFY(w);
    w->resize(420, 760);
    w->show();
    QVERIFY(QTest::qWaitForWindowExposed(w));
    auto shown = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(w->contentItem(), name))
            if (t->isVisible()) out << t->property("text").toString();
        return out.join("|");
    };
    QTRY_COMPARE(srv.open(), 1);
    QCOMPARE(w->title(), QString("Android device · Fix checkout flow"));
    QCOMPARE(shown("deviceViewerTitle"), QString("Fix checkout flow"));
    QCOMPARE(shown("deviceViewerWhat"), QString("Android 15 · Phone · on gmktec"));
    QTRY_COMPARE(shown("deviceViewerState"), QString("Live · view only"));
    QCOMPARE(shown("deviceViewerViewersText"), QString("2 watching")); // (the stream's count, the newest)
    auto *dev = qobject_cast<DeviceScreen *>(w->findChild<QObject *>("deviceScreen"));
    QVERIFY(dev);
    QTRY_COMPARE(dev->frames(), 1);
    QVERIFY(w->height() != 760); // (fitted to the phone's shape at its first size, within the screen)
    if (!qEnvironmentVariableIsEmpty("SB_SHOTS")) {
        QTest::qWait(400);
        w->grabWindow().save(qEnvironmentVariable("SB_SHOTS") + "/device-viewer.png");
    }
    // minimised: the stream goes; shown again: it comes back
    w->showMinimized();
    QTRY_COMPARE(srv.open(), 0);
    w->showNormal();
    QTRY_COMPARE(srv.open(), 1);
    QTRY_COMPARE(shown("deviceViewerState"), QString("Live · view only"));
    // the device stops while watched: its reason; no Watch again while it doesn't run
    ScreenServer::send(srv.last(), screenRecord('E', R"({"reason":"no adb use for 20 min","by":"idle"})"));
    h.backend.handleEvent(resourceEv(device("th", "stopped", now)));
    QTRY_COMPARE(shown("deviceViewerState"), QString("Ended")); // (the foot's short word: the notice says why)
    QCOMPARE(shown("deviceViewerNoticeText"), QString("The device stopped: no adb use for 20 min."));
    QTRY_COMPARE(srv.open(), 0);
    QVERIFY(itemsNamed(w->contentItem(), "deviceViewerStop").value(0) && !itemsNamed(w->contentItem(), "deviceViewerStop").value(0)->isVisible());
    // it runs again (the agent started it): watched by itself
    const int asked = int(srv.heads.size());
    h.backend.handleEvent(resourceEv(device("th", "running", now, 0)));
    QTRY_COMPARE(srv.open(), 1);
    QCOMPARE(int(srv.heads.size()), asked + 1);
    // an end that isn't the device stopping says what the server says, not "The device stopped: …"
    QTRY_COMPARE(shown("deviceViewerState"), QString("Live · view only"));
    ScreenServer::send(srv.last(), screenRecord('E', R"({"reason":"can't read the device's screen","by":"error"})"));
    QTRY_COMPARE(shown("deviceViewerNoticeText"), QString("Can't read the device's screen."));
    QCOMPARE(shown("deviceViewerState"), QString("Ended"));
    QVERIFY(itemsNamed(w->contentItem(), "deviceViewerAgain").value(0)->isVisible()); // (it still runs: Watch again)
    QTRY_COMPARE(srv.open(), 0);
    QVERIFY(QMetaObject::invokeMethod(dev, "restart")); // (Watch again's click)
    QTRY_COMPARE(srv.open(), 1);
    ScreenServer::send(srv.last(), screenRecord('E', R"({"reason":"4 are watching already","by":"limit"})"));
    QTRY_COMPARE(shown("deviceViewerNoticeText"), QString("4 are watching already."));
    QTRY_COMPARE(srv.open(), 0);
    QVERIFY(QMetaObject::invokeMethod(dev, "restart"));
    QTRY_COMPARE(srv.open(), 1);
    ScreenServer::send(srv.last(), screenRecord('E', "{}")); // (an end without a reason)
    QTRY_COMPARE(shown("deviceViewerNoticeText"), QString("The screen's stream ended."));
    // the rule itself: a stop said once, a later server's reason and who as they come
    auto endWords = [&](const QString &reason, const QString &by) {
        QQmlExpression ex(qmlContext(dev), dev, QString("Res.screenEndWords(%1, %2)").arg(QString::fromUtf8(QJsonDocument(QJsonArray{reason}).toJson(QJsonDocument::Compact)).mid(1).chopped(1),
                                                                                                     QString::fromUtf8(QJsonDocument(QJsonArray{by}).toJson(QJsonDocument::Compact)).mid(1).chopped(1)));
        return ex.evaluate().toString();
    };
    QCOMPARE(endWords("the device stopped", "user"), QString("The device stopped."));
    QCOMPARE(endWords("", "agent"), QString("The device stopped."));
    QCOMPARE(endWords("you stopped it", "user"), QString("The device stopped: you stopped it."));
    QCOMPARE(endWords("the machine's agent went away", "machine"), QString("The device stopped: the machine's agent went away."));
    QCOMPARE(endWords("the screen's stream was cut", "error"), QString("The screen's stream was cut."));
    QCOMPARE(endWords("the emulator ran out of the device's 8 GB of memory", "error"), QString("The emulator ran out of the device's 8 GB of memory."));
    QCOMPARE(endWords("the project's Android devices were turned off", "project"), QString("The project's Android devices were turned off."));
    // the foot once it's over, as Android's: "Ended" (above), "Not watching" for a refusal,
    // "Disconnected" for a lost or broken stream; the notice says why, and the button is Watch again
    srv.status = 429;
    QVERIFY(QMetaObject::invokeMethod(dev, "restart"));
    QTRY_COMPARE(shown("deviceViewerNoticeText"), QString("4 are watching already."));
    QCOMPARE(shown("deviceViewerState"), QString("Not watching"));
    QCOMPARE(itemsNamed(w->contentItem(), "deviceViewerAgain").value(0)->property("text").toString(), QString("Watch again"));
    srv.status = 200;
    QVERIFY(QMetaObject::invokeMethod(dev, "restart"));
    QTRY_COMPARE(srv.open(), 1);
    QTRY_COMPARE(shown("deviceViewerState"), QString("Live · view only"));
    ScreenServer::send(srv.last(), QByteArray("F\x7f\xff\xff\xff", 5)); // (a record longer than any)
    QTRY_COMPARE(shown("deviceViewerNoticeText"), QString("The screen's stream was broken."));
    QCOMPARE(shown("deviceViewerState"), QString("Disconnected"));
    QTRY_COMPARE(srv.open(), 0);
    // Stop device is sent once: a second one before its answer asks nothing
    const int screens = int(srv.heads.size());
    QVERIFY(QMetaObject::invokeMethod(w, "stopDevice"));
    QVERIFY(w->property("stopping").toBool());
    QVERIFY(!itemsNamed(w->contentItem(), "deviceViewerStop").value(0)->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(w, "stopDevice"));
    QTRY_VERIFY(!w->property("stopping").toBool());
    QTest::qWait(150);
    int stops = 0;
    for (const QByteArray &hd : srv.heads)
        stops += hd.startsWith("POST /api/v1/threads/th/resources/android/stop ");
    QCOMPARE(stops, 1);
    QCOMPARE(int(srv.heads.size()), screens + 1);
    // the window closes: the stream ends
    w->close();
    QTRY_COMPARE(srv.open(), 0);
    o.reset();
    // and the screen's request had no body: a GET of the screen, nothing else
    for (const QByteArray &hd : srv.heads)
        QVERIFY2(hd.startsWith("POST ") || (hd.startsWith("GET /api/v1/threads/th/resources/android/screen ") && !hd.contains("Content-Length")), hd.constData());
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Storage's Docker for agents and Android devices segments stay apart from the others,
// whatever the accent (Images): CIEDE2000 15 at least. The Android app's StorageTintsTest has
// the same palettes, accents and picks: keep them in step.
void SwitchboardTests::storageTintsStayApart() {
    using HexColors::Palette;
    const auto pal = [](const char *red, const char *green, const char *yellow, const char *cyan, const char *magenta, const char *muted) {
        return Palette{{}, QColor(red), QColor(green), QColor(yellow), QColor(cyan), QColor(magenta), QColor(muted)};
    };
    const QList<std::pair<const char *, Palette>> palettes{
        {"tokyo night", pal("#f7768e", "#9ece6a", "#e0af68", "#7dcfff", "#bb9af7", "#565f89")},
        {"latte", pal("#d20f39", "#40a02b", "#df8e1d", "#179299", "#ea76cb", "#9ca0b0")},
        {"android dark", pal("#F87171", "#4ADE80", "#FACC15", "#22D3EE", "#E879F9", "#9AA1AD")},
        {"android light", pal("#DC2626", "#16A34A", "#CA8A04", "#0891B2", "#C026D3", "#5B6472")},
        {"desktop default", pal("#f7768e", "#9ece6a", "#e0af68", "#449dab", "#ad8ee6", "#565f89")},
    };
    // Tokyo Night's accent, Android's default, then accents near the cyan, the magenta, the
    // orange, the dusty rose and a dark rose: which candidate each segment took (0: the usual)
    const QStringList accents{"#7aa2f7", "#8B9CFF", "#38bdf8", "#d946ef", "#fb923c", "#c28a90", "#a33051"};
    const QStringList picks[4]{{"00", "00", "00", "00", "01", "12", "00"}, {"00", "00", "00", "00", "00", "00", "10"},
                               {"00", "00", "00", "00", "01", "10", "00"}, {"00", "00", "00", "00", "00", "00", "10"}};
    // the browser's pick by palette (the same for every accent here)
    const QString browserPicks[5]{"0", "2", "1", "1", "2"};
    const auto apart = [](Palette p, const HexColors::StorageTints &t) {
        double d = 1e9;
        for (const QColor &x : {p.accent, p.magenta, p.cyan, p.green, p.yellow, p.muted})
            d = std::min({d, HexColors::deltaE2000(t.docker, x), HexColors::deltaE2000(t.android, x), HexColors::deltaE2000(t.browser, x)});
        return std::min({d, HexColors::deltaE2000(t.docker, t.android), HexColors::deltaE2000(t.browser, t.docker), HexColors::deltaE2000(t.browser, t.android)});
    };
    for (int i = 0; i < palettes.size(); ++i) {
        for (int j = 0; j < accents.size(); ++j) {
            Palette p = palettes[i].second;
            p.accent = QColor(accents[j]);
            const auto t = HexColors::storageTints(p);
            if (i < 4)
                QCOMPARE(QString::number(t.dockerPick) + QString::number(t.androidPick), picks[i][j]);
            QCOMPARE(QString::number(t.browserPick), browserPicks[i]);
            QVERIFY2(apart(p, t) >= 15, qPrintable(QString("%1, accent %2: %3").arg(palettes[i].first, accents[j]).arg(apart(p, t))));
        }
        // and a sweep of accents round the hue circle
        for (int h = 0; h < 360; h += 10)
            for (const auto &[sat, val] : {std::pair{0.5, 0.7}, {0.8, 0.9}, {1.0, 1.0}}) {
                Palette p = palettes[i].second;
                p.accent = QColor::fromHsvF(h / 360.0, sat, val);
                const auto t = HexColors::storageTints(p);
                QVERIFY2(apart(p, t) >= 15, qPrintable(QString("%1, accent %2: %3").arg(palettes[i].first, p.accent.name()).arg(apart(p, t))));
            }
    }
    // the usual ones, by name: a dusty rose and an orange (Tokyo Night)
    Palette tokyo = palettes[0].second;
    tokyo.accent = QColor("#7aa2f7");
    const auto near = [](const QColor &a, const char *b) { return HexColors::deltaE2000(a, QColor(b)) < 0.5; }; // (a half-way channel rounds either way)
    QVERIFY(near(HexColors::storageTints(tokyo).docker, "#d88caa"));
    QVERIFY(near(HexColors::storageTints(tokyo).android, "#ec927b"));
    QVERIFY(near(HexColors::storageTints(tokyo).browser, "#8ecfb5"));
    // the measure itself: Sharma, Wu and Dalal's CIEDE2000 test data (pairs 1, 7, 17 and 25),
    // equal colours 0, black and white 100, and Tokyo Night's cyan and magenta (as Android's test)
    QVERIFY(qAbs(HexColors::deltaE2000Lab(50, 2.6772, -79.7751, 50, 0, -82.7485) - 2.0425) < 0.0001);
    QVERIFY(qAbs(HexColors::deltaE2000Lab(50, 0, 0, 50, -1, 2) - 2.3669) < 0.0001);
    QVERIFY(qAbs(HexColors::deltaE2000Lab(50, 2.5, 0, 73, 25, -18) - 27.1492) < 0.0001);
    QVERIFY(qAbs(HexColors::deltaE2000Lab(60.2574, -34.0099, 36.2677, 60.4626, -34.1751, 39.4387) - 1.2644) < 0.0001);
    QCOMPARE(HexColors::deltaE2000(QColor("#336699"), QColor("#336699")), 0.0);
    QVERIFY(qAbs(HexColors::deltaE2000(QColor("#000000"), QColor("#ffffff")) - 100.0) < 0.01);
    QVERIFY(qAbs(HexColors::deltaE2000(QColor("#7dcfff"), QColor("#bb9af7")) - 26.2854) < 0.01);
    // QML's way in: colours as they come from Ui
    HexColorTools tools;
    const QVariantMap q = tools.storageTints({{"accent", QColor("#7aa2f7")}, {"red", QColor("#f7768e")}, {"green", QColor("#9ece6a")}, {"yellow", QColor("#e0af68")},
                                              {"cyan", QColor("#7dcfff")}, {"magenta", QColor("#bb9af7")}, {"muted", QColor("#565f89")}});
    QVERIFY(near(q.value("docker").value<QColor>(), "#d88caa"));
    QVERIFY(near(q.value("android").value<QColor>(), "#ec927b"));
    QVERIFY(near(q.value("browser").value<QColor>(), "#8ecfb5"));
}

// A device in the chat's list: its version and shape as its title, what it holds, when it
// stops, who watches, Watch only while it runs (which asks the app for the viewer); getting
// ready, its download with its bar; failed, the reason; the first use's card in Android's steps.
void SwitchboardTests::androidResourceRows() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    LightTheme light;
    QmlHarness h(560, 900);
    h.view.rootContext()->setContextProperty("theme", light.theme.get());
    h.backend.m_machines = {QVariantMap{{"id", "m1"}, {"name", "gmktec"}, {"capability", QVariantMap{{"android", QVariantMap{{"tier", "device"}, {"limit", 0}}}}}}};
    h.backend.m_threadId = "th";
    for (const char *t : {"th", "t2", "t3", "t4"})
        h.backend.m_threads.insert(t, QVariantMap{{"id", t}, {"project_id", "pj"}, {"title", QString("Chat ") + t}, {"status", "running"}});
    h.backend.handleEvent(resourceEv(device("th", "running", now, 2)));
    h.backend.handleEvent(resourceEv(device("t2", "preparing", now)));
    h.backend.handleEvent(resourceEv(device("t3", "stopped", now)));
    h.backend.handleEvent(resourceEv(device("t4", "failed", now)));
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Layouts\nimport Switchboard\nRectangle { color: Ui.bg;"
                    " ColumnLayout { x: 20; y: 12; width: parent.width - 40; spacing: 6;"
                    "  Repeater { model: backend.resources.slice().sort((a, b) => a.thread_id < b.thread_id ? -1 : 1);"
                    "   ResourceRow { required property var modelData; objectName: \"row-\" + modelData.thread_id; Layout.fillWidth: true; r: modelData } }"
                    "  ResourceCard { objectName: \"card\"; Layout.fillWidth: true; Layout.preferredHeight: height; threadId: \"t2\"; animated: false } } }"),
             qPrintable(h.warnings.join("\n")));
    auto rowText = [&](const char *row, const char *name) {
        QQuickItem *r = itemsNamed(h.view.contentItem(), row).value(0);
        QStringList out;
        for (QQuickItem *t : itemsNamed(r, name))
            if (t->isVisible()) out << t->property("text").toString();
        return out.join("|");
    };
    // running
    QCOMPARE(rowText("row-th", "resourceTitle"), QString("Android 15 · Phone"));
    QVERIFY2(rowText("row-th", "resourceState").startsWith("Running · 4:0"), qPrintable(rowText("row-th", "resourceState")));
    QCOMPARE(rowText("row-th", "resourceHolds"), QString("API 35 · Phone · 720×1600 · 2.6 of 8.0 GB · 4 CPUs"));
    QCOMPARE(rowText("row-th", "resourceDisk"), QString("Disk 1.5 GB · shares 4.6 GB"));
    QVERIFY2(rowText("row-th", "resourceStops").startsWith("Stops in 6:"), qPrintable(rowText("row-th", "resourceStops")));
    QVERIFY2(rowText("row-th", "resourceStops").endsWith(" without adb use, or with its chat"), qPrintable(rowText("row-th", "resourceStops")));
    QCOMPARE(rowText("row-th", "resourceViewersText"), QString("2 watching"));
    auto watchOf = [&](const char *row) { return itemsNamed(itemsNamed(h.view.contentItem(), row).value(0), "resourceWatch").value(0); };
    QVERIFY(watchOf("row-th") && watchOf("row-th")->isVisible());
    QSignalSpy watch(&h.backend, &Backend::deviceWatchRequested);
    h.click(watchOf("row-th"));
    QTRY_COMPARE(watch.size(), 1);
    QCOMPARE(watch[0][0].toString(), QString("th"));
    // getting ready: its download and bar, no Watch
    QVERIFY2(rowText("row-t2", "resourcePrep").startsWith("Downloading Android 15 (API 35) · 1.1 of 1.6 GB"), qPrintable(rowText("row-t2", "resourcePrep")));
    QVERIFY(!watchOf("row-t2")->isVisible());
    // stopped, failed
    QCOMPARE(rowText("row-t3", "resourceState"), QString("Stopped"));
    QCOMPARE(rowText("row-t3", "resourceStops"), QString("Stopped 14 min ago: not used for a while. Disk kept: 1.5 GB"));
    QVERIFY(!watchOf("row-t3")->isVisible());
    QCOMPARE(rowText("row-t4", "resourceState"), QString("Couldn't start"));
    QCOMPARE(rowText("row-t4", "resourceStops"), QString("The emulator ran out of the device's 8 GB of memory"));
    QVERIFY(!watchOf("row-t4")->isVisible());
    QCOMPARE(rowText("row-t3", "resourceViewersText"), QString());
    // the first use's card: Android's steps, the download's bytes
    QTRY_VERIFY(itemsNamed(h.view.contentItem(), "card").value(0)->property("shown").toBool());
    QCOMPARE(rowText("card", "resourceCardTitle"), QString("Getting Android ready on gmktec"));
    QCOMPARE(rowText("card", "resourceCardStep"), QString("Android emulator|Android 15 (API 35)|First boot (once)"));
    QVERIFY2(rowText("card", "resourceCardTime").contains("1.1 of 1.6 GB"), qPrintable(rowText("card", "resourceCardTime")));
    h.shot("android-resource-rows");
    // the chip counts it
    QCOMPARE(h.eval(h.view.rootObject(), "Res.chipTip(backend.chatResources(\"th\", false))").toString(),
             QString("1 running · 2.6 GB memory"));
    QCOMPARE(h.eval(h.view.rootObject(), "Res.countsLine(backend.resources)").toString(), QString("3 devices"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Project settings → Docker & devices: the Android devices switch (off by default; PATCH at
// once), its version and shape from the server's lists, the licence's line with the way to
// Settings while it isn't accepted (Prepare now waits for it), then Prepare now, and each
// machine's readiness for the project's version, live, or why it can't run devices.
void SwitchboardTests::androidProjectSection() {
    bool accepted = false;
    QJsonObject project{{"id", "pj"}, {"name", "Portal"}, {"docker", "on"}, {"android", ""}, {"android_api", 0}, {"android_profile", ""}};
    QJsonObject patched;
    QJsonArray machines{QJsonObject{{"machine_id", "m1"}, {"machine", "gmktec"}, {"online", true},
                                    {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}}}, {"android", QJsonObject{{"tier", "device"}, {"limit", 0}}}}},
                                    {"prepared", QJsonObject{{"docker", "ready"}, {"android", "missing"}}}},
                        QJsonObject{{"machine_id", "m2"}, {"machine", "pi"}, {"online", true},
                                    {"capability", QJsonObject{{"docker", QJsonObject{{"tier", "vm"}}},
                                                               {"android", QJsonObject{{"tier", "none"}, {"reason", "the Android emulator needs libpulse0, libxi6"}, {"fix", "packages"},
                                                                                       {"packages", QJsonArray{"libpulse0", "libxi6"}}, {"limit", 0}}}}},
                                    {"prepared", QJsonObject{{"docker", "ready"}}}}};
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.method == "GET" && r.path == "/projects/pj/resources") {
            out = QJsonDocument(QJsonObject{{"resources", QJsonArray{}}, {"shared", QJsonArray{}}, {"machines", machines}}).toJson(QJsonDocument::Compact);
            return true;
        }
        if (r.method == "GET" && r.path == "/resources/setup") {
            out = QJsonDocument(QJsonObject{{"android", QJsonObject{
                {"keep", QJsonArray{}}, {"license_accepted", accepted},
                {"license", QJsonObject{{"text", "Setting up Android devices downloads Google's Android emulator."}, {"url", "https://developer.android.com/studio/terms"}}},
                {"versions", QJsonArray{QJsonObject{{"api", 34}, {"name", "Android 14"}, {"download", 1563721130.0}},
                                        QJsonObject{{"api", 35}, {"name", "Android 15"}, {"download", 1738815903.0}, {"default", true}},
                                        QJsonObject{{"api", 36}, {"name", "Android 16"}, {"download", 1895447397.0}}}},
                {"profiles", QJsonArray{QJsonObject{{"id", "phone"}, {"name", "Phone"}, {"width", 720}, {"height", 1600}, {"density", 320}},
                                        QJsonObject{{"id", "phone_hd"}, {"name", "Phone, full HD"}, {"width", 1080}, {"height", 2400}, {"density", 420}},
                                        QJsonObject{{"id", "tablet"}, {"name", "Tablet"}, {"width", 1200}, {"height", 1920}, {"density", 240}}}},
                {"machines", QJsonArray{}}}}}).toJson(QJsonDocument::Compact);
            return true;
        }
        if (r.method == "PATCH" && r.path == "/projects/pj") {
            patched = r.body;
            for (auto it = r.body.begin(); it != r.body.end(); ++it) project[it.key()] = it.value();
            out = "{}";
            return true;
        }
        if (r.method == "GET" && r.path == "/projects/pj") { out = QJsonDocument(QJsonObject{{"project", project}}).toJson(QJsonDocument::Compact); return true; }
        if (r.method == "POST" && r.path == "/projects/pj/resources/android/prepare") {
            if (!accepted) { status = 409; out = R"({"error":"the Android SDK licence is not accepted on this server yet"})"; return true; }
            out = R"({"machines":["m1"]})";
            return true;
        }
        if (r.method == "POST") { out = R"({"ok":true})"; return true; }
        return false;
    };
    LightTheme light;
    QmlHarness h(860, 1000, host.url());
    h.view.rootContext()->setContextProperty("theme", light.theme.get());
    h.backend.m_machines = {QVariantMap{{"id", "m1"}, {"name", "gmktec"}, {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}, {"android", QVariantMap{{"tier", "device"}}}}}}};
    h.backend.m_project = {{"id", "pj"}, {"name", "Portal"}, {"docker", "on"}, {"android", ""}, {"android_api", 0}, {"android_profile", ""}};
    h.backend.m_projectId = "pj";
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nimport Switchboard\nRectangle { width: 860; height: 1000; color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " ProjectResources { objectName: \"sec\"; x: 32; y: 14; width: parent.width - 64; active: true } }"),
             qPrintable(h.warnings.join("\n")));
    auto lines = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(h.view.contentItem(), name))
            if (t->isVisible()) out << t->property("text").toString();
        return out;
    };
    auto item = [&](const char *name) { return itemsNamed(h.view.contentItem(), name).value(0); };
    QTRY_VERIFY(item("projectAndroidRow") && item("projectAndroidRow")->isVisible());
    QVERIFY(!item("projectAndroidSwitch")->property("checked").toBool()); // (off by default)
    QVERIFY(!item("projectAndroidVersion")->isVisible());
    QVERIFY(lines("androidReadinessLine").isEmpty());
    h.click(item("projectAndroidSwitch"));
    QTRY_COMPARE(patched.value("android").toString(), QString("on"));
    QTRY_VERIFY(item("projectAndroidVersion")->isVisible());
    QTRY_COMPARE(item("projectAndroidVersion")->property("model").toStringList(),
                 (QStringList{"Android 14 (API 34)", "Android 15 (API 35) (default)", "Android 16 (API 36)"}));
    QCOMPARE(item("projectAndroidVersion")->property("currentIndex").toInt(), 1);
    QCOMPARE(item("projectAndroidShape")->property("model").toStringList(), (QStringList{"Phone · 720×1600", "Phone HD · 1080×2400", "Tablet · 1200×1920"}));
    QCOMPARE(item("projectAndroidShape")->property("currentIndex").toInt(), 0);
    // not set up on the server yet: the line to Settings, and Prepare now waits for it
    QTRY_VERIFY(item("projectAndroidLicense")->isVisible());
    QVERIFY(!item("prepareAndroid")->isEnabled());
    QSignalSpy settingsAsked(&h.backend, &Backend::settingsRequested);
    h.click(item("projectAndroidOpenSettings"));
    QTRY_COMPARE(settingsAsked.size(), 1);
    QCOMPARE(settingsAsked[0][0].toInt(), 10);
    // each machine for the project's version
    QTRY_COMPARE(lines("androidReadinessLine"), (QStringList{"Android 15 (API 35): not prepared (the first agent to ask for a device here prepares it)",
                                                             "Android devices can't run here: the Android emulator needs libpulse0, libxi6"}));
    openFixes();
    QVERIFY2(lines("fixCommand").contains("sudo apt install --no-install-recommends libpulse0 libxi6"), qPrintable(lines("fixCommand").join("|")));
    QVERIFY2(lines("fixDocs").contains("How to fix"), qPrintable(lines("fixDocs").join("|"))); // (the how-to, beside the packages)
    h.shot("android-project-licence");
    QList<QQuickItem *> acts;
    for (auto *a : itemsNamed(h.view.contentItem(), "readinessAndroidAct")) if (a->isVisible()) acts << a;
    QCOMPARE(acts.size(), 1);
    QCOMPARE(acts[0]->property("text").toString(), QString("Check again"));
    h.click(acts[0]);
    QTRY_COMPARE(host.count("POST", "/machines/m2/resources/setup"), 1);
    QCOMPARE(host.changes().last().body.value("kind").toString(), QString("android"));

    // the version and the shape: PATCH at once (the default version is 0: the server's own)
    QMetaObject::invokeMethod(item("projectAndroidVersion"), "activated", Q_ARG(int, 2));
    QTRY_COMPARE(patched.value("android_api").toInt(), 36);
    QTRY_VERIFY(item("projectAndroidVersion")->isEnabled()); // (its answer first: one PATCH at a time)
    QMetaObject::invokeMethod(item("projectAndroidShape"), "activated", Q_ARG(int, 2));
    QTRY_COMPARE(patched.value("android_profile").toString(), QString("tablet"));
    QTRY_VERIFY(item("projectAndroidVersion")->isEnabled()); // (its answer first: one PATCH at a time)
    QTRY_COMPARE(item("projectAndroidVersion")->property("currentIndex").toInt(), 2);
    QMetaObject::invokeMethod(item("projectAndroidVersion"), "activated", Q_ARG(int, 1));
    QTRY_COMPARE(patched.value("android_api").toInt(), 0);
    QTRY_VERIFY(item("projectAndroidVersion")->isEnabled()); // (its answer first: one PATCH at a time)
    QMetaObject::invokeMethod(item("projectAndroidShape"), "activated", Q_ARG(int, 0));
    QTRY_COMPARE(patched.value("android_profile").toString(), QString("phone"));
    QTRY_VERIFY(item("projectAndroidVersion")->isEnabled()); // (its answer first: one PATCH at a time)
    QTRY_COMPARE(item("projectAndroidShape")->property("currentIndex").toInt(), 0);

    // accepted (Set up in Settings): Prepare now, and its progress live
    accepted = true;
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "android-emulator"}, {"kind", "android-emulator"}, {"machine_id", "m1"}, {"state", "ready"}, {"disk", 380000000}}}});
    QTRY_VERIFY(!item("projectAndroidLicense")->isVisible());
    QTRY_VERIFY(item("prepareAndroid")->isEnabled());
    h.click(item("prepareAndroid"));
    QTRY_COMPARE(host.count("POST", "/projects/pj/resources/android/prepare"), 1);
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "android-35"}, {"kind", "android-system"}, {"api", 35}, {"machine_id", "m1"}, {"state", "preparing"},
                                                                                 {"progress", QVariantMap{{"step", "image"}, {"text", "Downloading Android 15 (API 35)"}, {"done", 1181116006.0}, {"total", 1738815903.0}, {"unit", "bytes"}}}}}});
    QTRY_COMPARE(lines("androidReadinessLine").value(0), QString("Android 15 (API 35): Downloading Android 15 (API 35) · 1.1 of 1.6 GB"));
    QTRY_VERIFY(!item("prepareAndroid")->isEnabled()); // (one at a time)
    h.shot("android-project-preparing");
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "android-35"}, {"kind", "android-system"}, {"api", 35}, {"machine_id", "m1"}, {"state", "ready"},
                                                                                 {"profiles", QVariantList{"phone"}}, {"disk", 3650722201.0}}}});
    QTRY_COMPARE(lines("androidReadinessLine").value(0), QString("Android 15 (API 35) ready · 3.4 GB"));
    // it failed there: Try again prepares the project's version on that machine (the machine's
    // own Set up again would only set up the versions Settings keeps ready), once
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "android-35"}, {"kind", "android-system"}, {"api", 35}, {"machine_id", "m1"}, {"state", "failed"},
                                                                                 {"reason", "the download's checksum didn't match"}}}});
    QTRY_COMPARE(lines("androidReadinessLine").value(0), QString("Android 15 (API 35) couldn't be prepared here: the download's checksum didn't match"));
    acts.clear();
    for (auto *a : itemsNamed(h.view.contentItem(), "readinessAndroidAct")) if (a->isVisible() && a->property("text").toString() == "Try again") acts << a;
    QCOMPARE(acts.size(), 1);
    const int setups = host.count("POST", "/machines/m1/resources/setup");
    QVERIFY(QMetaObject::invokeMethod(h.find("sec"), "retryAndroid", Q_ARG(QVariant, (QVariantMap{{"machine_id", "m1"}})))); // (Try again's click)
    QVERIFY(acts[0]->property("busy").toBool());
    QVERIFY(!acts[0]->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(h.find("sec"), "retryAndroid", Q_ARG(QVariant, (QVariantMap{{"machine_id", "m1"}})))); // (a second one before its answer asks nothing)
    QTRY_COMPARE(host.count("POST", "/projects/pj/resources/android/prepare"), 2);
    QCOMPARE(host.changes().last().body.value("machines").toArray(), QJsonArray{"m1"});
    QTest::qWait(150);
    QCOMPARE(host.count("POST", "/projects/pj/resources/android/prepare"), 2);
    QCOMPARE(host.count("POST", "/machines/m1/resources/setup"), setups);
    // off again: PATCH ""
    h.click(item("projectAndroidSwitch"));
    QTRY_COMPARE(patched.value("android").toString(), QString(""));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Settings → Docker & devices, Android's card: the licence's words and link (Set up accepts
// it), the versions kept ready with their downloads (the default ticked until one is kept),
// Set up keeping the ticked and sending them, each machine's versions (ready with its size and
// Remove asking once more, setting up live with its bar, failed with Try again) and a machine
// that can't run devices with its packages to install and Check again.
void SwitchboardTests::androidSettingsCard() {
    bool accepted = false;
    QJsonArray keep;
    int quiet = 5;
    QList<QJsonObject> puts, posts;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/resources/setup") {
            const QJsonObject dev{{"tier", "device"}, {"limit", 0}};
            const QJsonObject emu{{"id", "android-emulator"}, {"kind", "android-emulator"}, {"machine_id", "local"}, {"machine", "atlas"}, {"state", "ready"}, {"disk", 950000000.0}, {"used_by", 0}};
            const QJsonObject a35{{"id", "android-35"}, {"kind", "android-system"}, {"api", 35}, {"machine_id", "local"}, {"machine", "atlas"}, {"state", "ready"},
                                  {"profiles", QJsonArray{"phone"}}, {"disk", 3650722201.0}, {"used_by", 0}, {"disks", 2}};
            const QJsonObject a34{{"id", "android-34"}, {"kind", "android-system"}, {"api", 34}, {"machine_id", "m3"}, {"machine", "nuc"}, {"state", "failed"},
                                  {"reason", "the download's checksum didn't match"}, {"disk", 0}, {"used_by", 0}};
            QJsonArray ms{QJsonObject{{"machine_id", "local"}, {"machine", "atlas"}, {"online", true}, {"capability", dev}, {"bytes", 4600722201.0},
                                      {"items", QJsonArray{emu, a35}}, {"versions", QJsonObject{{"34", "missing"}, {"35", "ready"}, {"36", "missing"}}}},
                          QJsonObject{{"machine_id", "m1"}, {"machine", "gmktec"}, {"online", true}, {"capability", dev}, {"bytes", 0},
                                      {"items", QJsonArray{}}, {"versions", QJsonObject{{"34", "missing"}, {"35", "missing"}, {"36", "missing"}}}},
                          QJsonObject{{"machine_id", "m2"}, {"machine", "pi"}, {"online", true}, // (nested, as core a8eae9f5 sends it; the others flat, as before it)
                                      {"capability", QJsonObject{{"android", QJsonObject{{"tier", "none"}, {"reason", "the Android emulator needs libpulse0, libxi6"}, {"fix", "packages"},
                                                                 {"packages", QJsonArray{"libpulse0", "libxi6"}}, {"limit", 0}}}}},
                                      {"bytes", 0}, {"items", QJsonArray{}}, {"versions", QJsonObject{{"34", "cant"}, {"35", "cant"}, {"36", "cant"}}}},
                          QJsonObject{{"machine_id", "m3"}, {"machine", "nuc"}, {"online", true}, {"capability", dev}, {"bytes", 0},
                                      {"items", QJsonArray{a34}}, {"versions", QJsonObject{{"34", "failed"}, {"35", "missing"}, {"36", "missing"}}}}};
            out = QJsonDocument(QJsonObject{{"docker", QJsonObject{{"keep", false}, {"machines", QJsonArray{}}}},
                                            {"android", QJsonObject{
                {"keep", keep}, {"license_accepted", accepted},
                {"license", QJsonObject{{"text", "Setting up Android devices downloads Google's Android emulator and Google APIs system images to your machines. Doing so accepts the Android Software Development Kit License Agreement for this server."},
                                        {"url", "https://developer.android.com/studio/terms"}}},
                {"versions", QJsonArray{QJsonObject{{"api", 34}, {"name", "Android 14"}, {"download", 1563721130.0}},
                                        QJsonObject{{"api", 35}, {"name", "Android 15"}, {"download", 1738815903.0}, {"default", true}},
                                        QJsonObject{{"api", 36}, {"name", "Android 16"}, {"download", 1895447397.0}}}},
                {"profiles", QJsonArray{}}, {"machines", ms}}}}).toJson(QJsonDocument::Compact);
            return true;
        }
        if (r.method == "GET" && r.path == "/settings/resources") {
            out = QJsonDocument(QJsonObject{{"docker_keep", false}, {"android_keep", keep}, {"android_idle_quiet_min", quiet}}).toJson();
            return true;
        }
        if (r.method == "PUT" && r.path == "/settings/resources") {
            puts << r.body;
            if (r.body.contains("android_keep")) keep = r.body.value("android_keep").toArray();
            if (r.body.contains("android_idle_quiet_min")) quiet = r.body.value("android_idle_quiet_min").toInt();
            out = QJsonDocument(QJsonObject{{"docker_keep", false}, {"android_keep", keep}, {"android_idle_quiet_min", quiet}}).toJson();
            return true;
        }
        if (r.method == "POST" && r.path == "/resources/setup") {
            posts << r.body;
            if (r.body.value("accept_license").toBool()) accepted = true;
            out = R"({"machines":["local","m1"]})";
            return true;
        }
        if (r.method == "DELETE" || r.method == "POST") { out = R"({"ok":true})"; return true; }
        return false;
    };
    LightTheme light;
    QmlHarness h(860, 1100, host.url());
    h.view.rootContext()->setContextProperty("theme", light.theme.get());
    h.backend.m_machines = {QVariantMap{{"id", "local"}, {"name", "atlas"}, {"capability", QVariantMap{{"android", QVariantMap{{"tier", "device"}}}}}}};
    h.backend.setEngine(h.view.engine());
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nimport Switchboard\nRectangle { width: 860; height: 1100; color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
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
    QTRY_COMPARE(lines("androidMachineState"), (QStringList{"Ready · 4.3 GB", "Not set up", "Can't run Android devices: the Android emulator needs libpulse0, libxi6",
                                                            "A version couldn't be set up"}));
    QVERIFY2(lines("androidLicenseText").value(0).startsWith("Setting up Android devices downloads Google's"), qPrintable(lines("androidLicenseText").join("|")));
    QCOMPARE(lines("androidLicenseState"), QStringList{"Set up accepts it for this server."});
    // until it is accepted only the card's own Set up, beside the licence, can set anything up:
    // no machine's Set up, no version's Try again (neither would show the licence it accepts)
    QVERIFY(shownItems("androidVersionAgain").isEmpty());
    for (auto *a : shownItems("androidMachineAct"))
        QCOMPARE(a->property("text").toString(), QString("Check again"));
    QVERIFY(QMetaObject::invokeMethod(h.find("pane"), "setUpAndroid", Q_ARG(QVariant, "m1"), Q_ARG(QVariant, QVariant())));
    QVERIFY(QMetaObject::invokeMethod(h.find("pane"), "setUpAndroid", Q_ARG(QVariant, "m3"), Q_ARG(QVariant, QVariantList{34})));
    QTest::qWait(150);
    QVERIFY(posts.isEmpty());
    QCOMPARE(lines("androidKeepText"), (QStringList{"Android 14 (API 34)", "Android 15 (API 35), the default", "Android 16 (API 36)"}));
    QCOMPARE(lines("androidKeepSize"), (QStringList{"1.5 GB download", "1.6 GB download", "1.8 GB download"}));
    auto boxes = shownItems("androidKeep");
    QCOMPARE(boxes.size(), 3);
    QVERIFY(!boxes[0]->property("checked").toBool() && boxes[1]->property("checked").toBool() && !boxes[2]->property("checked").toBool()); // (none kept: the default)
    QVERIFY2(h.texts().contains("8.6 GB on 1 machine") || h.texts().contains("on 1 machine"), qPrintable(h.texts()));
    // the machines' versions: atlas has 15 ready; nuc's 14 failed; pi can't, with its packages
    QVERIFY2(lines("androidVersionLine").contains("ready · 3.4 GB · Phone · 2 chats' devices on it"), qPrintable(lines("androidVersionLine").join("|")));
    QVERIFY2(lines("androidVersionLine").contains("couldn't be set up: the download's checksum didn't match"), qPrintable(lines("androidVersionLine").join("|")));
    openFixes();
    QCOMPARE(lines("fixCommand"), QStringList{"sudo apt install --no-install-recommends libpulse0 libxi6"});
    // an idle device's stop: its minutes, saved when edited (out of range: back to the saved)
    QTRY_COMPARE(lines("androidQuiet"), QStringList{"5"});
    QVERIFY2(h.texts().contains("Stop an idle device after") && h.texts().contains("minutes (while its chat isn't working)"), qPrintable(h.texts()));
    auto *quietField = shownItems("androidQuiet").value(0);
    h.click(quietField);
    QTest::keyClick(&h.view, Qt::Key_A, Qt::ControlModifier);
    h.type("10");
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE(quiet, 10);
    QCOMPARE(puts.last(), (QJsonObject{{"android_idle_quiet_min", 10}}));
    puts.clear();
    h.click(shownItems("androidLicenseLink").value(0));
    QTRY_COMPARE(m_opened.value(m_opened.size() - 1), QUrl("https://developer.android.com/studio/terms"));
    // the machine that can't: the how-to beside its packages (the server sends no link for Android: the app's own)
    openFixes();
    QCOMPARE(shownItems("fixDocs").size(), 1);
    h.click(shownItems("fixDocs").value(0));
    QTRY_COMPARE(m_opened.value(m_opened.size() - 1), QUrl("https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/android-devices.md#what-a-machine-needs"));
    h.shot("android-settings-card");

    // tick 16 too: kept at once
    h.click(boxes[2]);
    QTRY_COMPARE(puts.size(), 1);
    QCOMPARE(puts[0].value("android_keep").toArray(), (QJsonArray{35, 36}));
    // its key is the check box to a screen reader too, and does what one asks of it
    QQuickItem *key = nullptr;
    for (QQuickItem *c : boxes[2]->childItems())
        if (c->property("beside").isValid()) key = c;
    QVERIFY(key);
    QAccessibleInterface *ax = QAccessible::queryAccessibleInterface(key);
    QVERIFY(ax && ax->actionInterface());
    QCOMPARE(ax->role(), QAccessible::CheckBox);
    QCOMPARE(ax->text(QAccessible::Name), QString("Android 16 (API 36)"));
    QTRY_VERIFY(ax->state().checked && key->isEnabled());
    for (const QJsonArray &kept : {QJsonArray{35}, QJsonArray{35, 36}}) {
        const auto before = puts.size();
        ax->actionInterface()->doAction(QAccessibleActionInterface::toggleAction());
        QVERIFY(!key->isEnabled()); // (until it is saved)
        QTRY_COMPARE(puts.size(), before + 1);
        QCOMPARE(puts.last().value("android_keep").toArray(), kept);
        QTRY_VERIFY(ax->state().checked == kept.contains(36) && key->isEnabled());
    }
    // Set up: accepts the licence and sets the kept versions up
    h.click(shownItems("androidSetupAll").value(0));
    QTRY_COMPARE(posts.size(), 1);
    QCOMPARE(posts[0], (QJsonObject{{"kind", "android"}, {"accept_license", true}, {"apis", QJsonArray{35, 36}}}));
    QTRY_COMPARE(lines("androidLicenseState"), QStringList{"Accepted for this server."});
    // live: gmktec downloads 15
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "android-35"}, {"kind", "android-system"}, {"api", 35}, {"machine_id", "m1"}, {"machine", "gmktec"},
                                                                                 {"state", "preparing"}, {"disk", 0},
                                                                                 {"progress", QVariantMap{{"step", "image"}, {"text", "Downloading Android 15 (API 35)"}, {"done", 1181116006.0}, {"total", 1738815903.0},
                                                                                                          {"unit", "bytes"}, {"steps", QVariantList{"emulator", "image", "base"}}}}}}});
    QTRY_COMPARE(lines("androidMachineState").value(1), QString("Setting up · step 2 of 3"));
    QTRY_VERIFY2(lines("androidVersionLine").contains("Downloading Android 15 (API 35) · 1.1 of 1.6 GB"), qPrintable(lines("androidVersionLine").join("|")));
    h.shot("android-settings-setting-up");

    // a failed version: Try again sets that one up there
    auto again = shownItems("androidVersionAgain");
    QCOMPARE(again.size(), 1);
    h.click(again[0]);
    QVERIFY(again[0]->property("busy").toBool()); // (its own button spins, and every Set up waits for the answer)
    QVERIFY(!shownItems("androidVersionAgain").value(0)->isEnabled());
    QTRY_COMPARE(posts.size(), 2);
    QCOMPARE(posts[1], (QJsonObject{{"kind", "android"}, {"apis", QJsonArray{34}}, {"machines", QJsonArray{"m3"}}})); // (it accepts nothing: that is Set up's)
    // the machine that can't: Check again
    QList<QQuickItem *> acts = shownItems("androidMachineAct");
    QQuickItem *check = nullptr;
    for (auto *a : acts) if (a->property("text").toString() == "Check again") check = a;
    QVERIFY(check);
    h.click(check);
    QTRY_COMPARE(host.count("POST", "/machines/m2/resources/setup"), 1);
    // Remove asks once more
    auto rm = shownItems("androidRemove");
    QVERIFY(!rm.isEmpty());
    h.click(rm[0]);
    QTRY_COMPARE(rm[0]->property("text").toString(), QString("Remove? 2 chats' devices go too")); // (the stopped devices on it are freed with it)
    // a live update of the line keeps the row (keyed): the armed Remove stays armed
    QPointer<QQuickItem> armed = rm[0];
    h.backend.handleEvent({{"type", "resource_shared"}, {"payload", QVariantMap{{"id", "android-35"}, {"kind", "android-system"}, {"api", 35}, {"machine_id", "local"}, {"machine", "atlas"},
                                                                                 {"state", "ready"}, {"profiles", QVariantList{"phone"}}, {"disk", 3650722201.0}, {"used_by", 0}, {"disks", 3}}}});
    QTRY_VERIFY(lines("androidVersionLine").join("|").contains("3 chats' devices on it"));
    QVERIFY(!armed.isNull());
    QCOMPARE(armed->property("text").toString(), QString("Remove? 3 chats' devices go too")); // (the question follows the count)
    QTest::qWait(550);
    h.click(armed);
    QVERIFY(armed->property("busy").toBool()); // (waits for its answer: a second click asks nothing)
    QVERIFY(!armed->isEnabled());
    h.click(armed);
    QTRY_COMPARE(host.count("DELETE", "/machines/local/resources/shared/android-35"), 1);
    QTest::qWait(300);
    QCOMPARE(host.count("DELETE", "/machines/local/resources/shared/android-35"), 1);
    // the emulator goes with every version
    auto emu = shownItems("androidRemoveEmulator");
    QCOMPARE(emu.size(), 1);
    h.click(emu[0]);
    QTRY_COMPARE(emu[0]->property("text").toString(), QString("Remove? Every version and its devices go too"));
    QTest::qWait(550);
    h.click(emu[0]);
    QTRY_COMPARE(host.count("DELETE", "/machines/local/resources/shared/android-emulator"), 1);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Adding a machine waits for a confirmation, and one given up adds nothing and keeps the form.
void SwitchboardTests::addingAMachineIsConfirmed() {
    int added = 0;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.method == "GET" && r.path == "/machines") { out = "[]"; return true; }
        if (r.method == "POST" && r.path == "/auth/confirm") {
            status = 201;
            out = R"({"confirmation_id":"cf1","token":"sbd_ok","expires_at":1893456000000})";
            return true;
        }
        if (r.method == "POST" && r.path == "/machines") {
            const bool ok = r.headers.value("X-Switchboard-Confirm") == "sbd_ok";
            added += ok;
            status = ok ? 201 : 409;
            out = ok ? R"({"machine":{"id":"m1","name":"atlas"},"token":"sbm_x","install":"curl -fsSL http://pier:7777/machine/install.sh | sh","server":"http://pier:7777"})" : R"({"error":"confirm_required"})";
            return true;
        }
        return false;
    };
    HostSetup hostSetup;
    AppHarness h(host.url(), "dark", 940, 900);
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    QVERIFY2(h.load("Rectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " MachinesPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
    QObject *pane = h.find("pane");
    QObject *name = h.find("machineName");
    QVERIFY(pane && name);
    auto create = [&] {
        QQmlExpression e(qmlContext(pane), pane, "create(r => { added = r })");
        e.evaluate();
    };
    name->setProperty("text", "atlas");
    create();
    QTRY_VERIFY(h.backend.confirmWaiting());
    h.backend.cancelConfirmWait();
    QTRY_VERIFY(!h.backend.confirmWaiting());
    QCOMPARE(name->property("text").toString(), QString("atlas"));
    QCOMPARE(pane->property("err").toString(), QString());
    QCOMPARE(added, 0);
    create();
    QTRY_VERIFY(h.backend.confirmWaiting());
    h.backend.confirmWithSecret("SBO-TEST");
    QTRY_COMPARE(added, 1);
    QTRY_COMPARE(name->property("text").toString(), QString());
    QVERIFY(!asVariant(pane->property("added")).isNull());
}

// Settings → Machines, Add a machine: what a new computer needs, per network, and the card with
// the command and token, in the words of the command the server gives.
void SwitchboardTests::addMachineWords() {
    HostSetup hostSetup;
    LightTheme light;
    QmlHarness h(940, 500);
    h.view.rootContext()->setContextProperty("theme", light.theme.get());
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    h.backend.setEngine(h.view.engine());
    h.backend.m_machines = {
        QVariantMap{{"id", "local"}, {"name", "This machine"}, {"online", true}, {"state", "active"}, {"running", 2}, {"capacity", 4}, {"labels", QVariantList{}},
                    {"info", QVariantMap{{"cpus", 16}, {"memory_mb", 65536}, {"tailscale_version", "1.90.2"}}}},
        QVariantMap{{"id", "m_2"}, {"name", "gpu-box"}, {"online", true}, {"state", "active"}, {"running", 3}, {"capacity", 8}, {"labels", QVariantList{"gpu"}},
                    {"info", QVariantMap{{"cpus", 32}, {"memory_mb", 131072}, {"tailscale_version", "1.90.2"}}}}};
    auto network = [&](const char *kind) {
        h.backend.m_server = QVariantMap{{"network", QVariantMap{{"kind", kind}, {"machines", true}}}};
        emit h.backend.serverChanged();
    };
    network("tailscale");
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " MachinesPane { objectName: \"pane\"; anchors { left: parent.left; right: parent.right; top: parent.top; margins: 24 } } }"),
             qPrintable(h.warnings.join("\n")));
    QTRY_VERIFY(shownTexts(h.view).contains("Any Linux computer, x86-64 or arm64. The setup installs Docker and Tailscale if they're missing."));
    h.shot("add-machine");
    network("wireguard");
    QTRY_VERIFY(shownTexts(h.view).contains("Any Linux computer, x86-64 or arm64, on the server's network (WireGuard). The setup installs Docker if it's missing."));
    network("tailscale");
    auto added = [&](const QString &install) {
        h.find("pane")->setProperty("added", QVariantMap{{"machine", QVariantMap{{"id", "m_3"}, {"name", "macbook"}}}, {"install", install},
                                                         {"token", "sbm_3f9c1d7ab24e6058c1f0"}, {"server", "https://box.tail1234.ts.net"}});
    };
    added("curl -fsSL https://box.tail1234.ts.net/machine/install.sh | sh -s -- https://box.tail1234.ts.net");
    QTRY_VERIFY(shownTexts(h.view).contains("On “macbook” (Linux with Docker, on the server's network), run this and paste the token when it asks:"));
    const QString url = "https://raw.githubusercontent.com/Sh1d0w/switchboard-core/v1.28.0/scripts/add-machine.sh";
    added("if command -v curl >/dev/null; then curl -fsSL " + url + "; else wget -nv -O- " + url + "; fi | sh -s -- 1.28.0 https://box.tail1234.ts.net");
    QTRY_VERIFY(shownTexts(h.view).contains("Paste this into a terminal on “macbook”, and the token when it asks. It installs what's missing and joins the pool. If it stops, run it again."));
    h.shot("add-machine-command");
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Settings → Machines, a machine's edit: whether it can run Android devices (why not, when
// it can't) and how many at once (0: no limit), saved by its own PUT only when it changed.
void SwitchboardTests::androidMachineLimit() {
    QVariantList machines;
    QJsonObject limitPut;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "PUT") limitPut = r.body;
        if (r.method == "PUT" || r.method == "PATCH") { out = QJsonDocument(r.body).toJson(); return true; }
        if (r.method == "GET" && r.path == "/machines") { out = QJsonDocument::fromVariant(machines).toJson(QJsonDocument::Compact); return true; }
        return false;
    };
    HostSetup hostSetup;
    LightTheme light;
    QmlHarness h(940, 700, host.url());
    h.view.rootContext()->setContextProperty("theme", light.theme.get());
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    h.backend.setEngine(h.view.engine());
    const QVariantMap base{{"online", true}, {"state", "active"}, {"running", 0}, {"capacity", 4}, {"labels", QVariantList{}}, {"info", QVariantMap{}}};
    QVariantMap local = base, pi = base;
    local.insert({{"id", "local"}, {"name", "This machine"}, {"capability", QVariantMap{{"android", QVariantMap{{"tier", "device"}, {"limit", 0}}}}}});
    pi.insert({{"id", "m2"}, {"name", "pi"}, {"capability", QVariantMap{{"android", QVariantMap{{"tier", "none"}, {"reason", "no /dev/kvm"}, {"fix", "kvm"}, {"limit", 0}}}}}});
    machines = {local, pi};
    h.backend.m_machines = machines;
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " MachinesPane { objectName: \"pane\"; anchors.fill: parent } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *pane = h.find("pane");
    auto open = [&](const char *id, const char *limit) {
        pane->setProperty("edit", QVariantMap{{"labels", ""}, {"capacity", "4"}, {"price", ""}, {"androidLimit", limit}});
        pane->setProperty("editing", id);
    };
    auto lines = [&](const char *name) {
        QStringList out;
        for (QQuickItem *t : itemsNamed(h.view.contentItem(), name))
            if (t->isVisible()) out << t->property("text").toString();
        return out;
    };
    open("m2", "0");
    QTRY_COMPARE(lines("machineAndroidCap"), QStringList{"Can't run Android devices: no /dev/kvm"});
    QVERIFY(lines("machineAndroidLimit").isEmpty());
    open("local", "0");
    QTRY_COMPARE(lines("machineAndroidCap"), QStringList{"Can run Android devices."});
    QCOMPARE(lines("machineAndroidLimit"), QStringList{"0"});
    QQuickItem *field = nullptr;
    for (auto *f : itemsNamed(h.view.contentItem(), "machineAndroidLimit")) if (f->isVisible()) field = f;
    QVERIFY(field);
    h.click(field);
    QTest::keyClick(&h.view, Qt::Key_A, Qt::ControlModifier);
    h.type("2");
    QVERIFY(shownTexts(h.view).contains("Any Linux computer, x86-64 or arm64, on the server's network. The setup installs Docker if it's missing.")); // (no empty brackets when the server doesn't say its network)
    h.shot("android-machine-limit");
    QQuickItem *save = nullptr;
    std::function<void(QQuickItem *)> find = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (c->isVisible() && c->property("text").toString() == "Save" && c->inherits("QQuickItem") && c->property("busy").isValid()) save = c;
            find(c);
        }
    };
    find(h.view.contentItem());
    QVERIFY(save);
    h.click(save);
    QTRY_COMPARE(host.count("PUT", "/machines/local/resources/android-limit"), 1);
    QCOMPARE(limitPut, (QJsonObject{{"limit", 2}}));
    QCOMPARE(host.count("PATCH", "/machines/local"), 1);
    // unchanged: no PUT
    open("local", "0");
    find(h.view.contentItem());
    h.click(save);
    QTRY_COMPARE(host.count("PATCH", "/machines/local"), 2);
    QTest::qWait(100);
    QCOMPARE(host.count("PUT", "/machines/local/resources/android-limit"), 1);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A machine's Resources tab with Android: its devices with Watch, what it can run (the devices
// at once), why another can't with the packages to install and Check again for that kind; its
// Storage names the emulator, the versions and the chats' devices with their own Free / Remove words.
void SwitchboardTests::androidMachineView() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/machines/m1/resources") {
            out = QJsonDocument(QJsonObject{{"resources", QJsonArray{device("th", "running", now, 1), resource("t2", "running", now)}}, {"shared", QJsonArray{}}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path == "/machines/m2/resources") { out = R"({"resources":[],"shared":[]})"; return true; }
        if (r.method == "GET" && r.path == "/machines/m1/storage") {
            out = QJsonDocument(QJsonObject{{"taken", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"disk", QJsonObject{{"total", 500e9}, {"free", 300e9}, {"used", 200e9}, {"path", "/"}}},
                {"totals", QJsonObject{{"images", 0}, {"build_cache", 0}, {"projects", 0}, {"chats", 0}, {"other", 0}, {"reclaimable", 0}, {"resources", 7714573490.0}}},
                {"images", QJsonArray{}}, {"build_cache", QJsonObject{}}, {"projects", QJsonArray{}}, {"chats", QJsonArray{}}, {"other", QJsonArray{}}, {"foreign_images", QJsonArray{}},
                {"resources", QJsonArray{QJsonObject{{"id", "t2/docker"}, {"clean", "resource_disk"}, {"kind", "docker"}, {"thread_id", "t2"}, {"title", "Migrate CI"}, {"project", "pj"},
                                                     {"state", "running"}, {"size", 1503238553.0}, {"clean_option", QJsonObject{{"why_not", "its Docker runs: stop it first"}}}},
                                         QJsonObject{{"id", "t3/android"}, {"clean", "resource_disk"}, {"kind", "android"}, {"thread_id", "t3"}, {"title", "Onboarding screens"}, {"project", "pj"},
                                                     {"state", "stopped"}, {"size", 1610612736.0}, {"clean_option", QJsonObject{{"ok", true}, {"note", "Free its disk"}}}},
                                         QJsonObject{{"id", "android-emulator"}, {"clean", "resource_shared"}, {"kind", "android-emulator"}, {"title", "The Android emulator"},
                                                     {"state", "ready"}, {"size", 950000000.0}, {"clean_option", QJsonObject{{"why_not", "a chat's device runs from it"}}}},
                                         QJsonObject{{"id", "android-35"}, {"clean", "resource_shared"}, {"kind", "android-system"}, {"title", "Android 15 (API 35)"},
                                                     {"state", "ready"}, {"size", 3650722201.0}, {"clean_option", QJsonObject{{"ok", true}, {"note", "Remove it"}}}}}}}).toJson();
            return true;
        }
        if (r.method == "POST") { out = R"({"ok":true,"freed":0,"done":"freed"})"; return true; }
        return false;
    };
    LightTheme light;
    QmlHarness h(700, 880, host.url());
    h.view.rootContext()->setContextProperty("theme", light.theme.get());
    const QVariantMap m1{{"id", "m1"}, {"name", "gmktec"}, {"online", true},
                         {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}, {"android", QVariantMap{{"tier", "device"}, {"limit", 2}}}}}};
    const QVariantMap m2{{"id", "m2"}, {"name", "pi"}, {"online", true},
                         {"capability", QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}},
                                                    {"android", QVariantMap{{"tier", "none"}, {"reason", "the Android emulator needs libpulse0, libxi6"}, {"fix", "packages"},
                                                                            {"packages", QVariantList{"libpulse0", "libxi6"}}, {"limit", 0}}}}}};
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
    QTRY_COMPARE(lines("resourceTitle"), (QStringList{"Chat th · Portal", "Chat t2 · Portal"})); // (the chats, by their device's icon and line)
    qInfo() << "head:" << lines("machineResourcesHead") << lines("resourceHolds");
    QCOMPARE(lines("machineCanRun"), QStringList{"Can run: Docker (VM) · Android devices, 2 at once"});
    QVERIFY2(lines("resourceHolds").value(0).startsWith("API 35 · Phone · 720×1600"), qPrintable(lines("resourceHolds").join("|")));
    QCOMPARE(lines("resourceViewersText"), QStringList{"1 watching"});
    QCOMPARE(lines("resourceWatch"), QStringList{"Watch"});
    h.shot("android-machine-resources");

    QCOMPARE(lines("machineResourcesHead"), QStringList{"1 Docker · 1 device"});
    // Storage: the device's disk, the emulator, the version, in their own section and segment
    // (Docker's beside them), as on Android
    QMetaObject::invokeMethod(sheet, "pick", Q_ARG(QVariant, "storage"));
    QTRY_COMPARE(sheet->property("tab").toString(), QString("storage"));
    QTRY_VERIFY(itemsNamed(h.view.contentItem(), "storageAndroid").value(0) && itemsNamed(h.view.contentItem(), "storageAndroid").value(0)->isVisible());
    QVERIFY(itemsNamed(h.view.contentItem(), "storageResources").value(0)->isVisible());
    const QString texts = h.texts();
    for (const char *want : {"Docker for agents", "Android devices", "Migrate CI", "Onboarding screens", "Android emulator", "Android 15 (API 35)", "The emulator and adb, for every version",
                             "What devices of this version start from"})
        QVERIFY2(texts.contains(QString::fromUtf8(want)), qPrintable(QString::fromUtf8(want) + " in " + texts));
    QVERIFY2(!texts.contains("Docker & devices") && !texts.contains("Android device · "), qPrintable(texts));
    QObject *asec = itemsNamed(h.view.contentItem(), "storageAndroid").value(0);
    QCOMPARE(h.eval(asec, "view.segBytes('android')").toDouble(), 1610612736.0 + 950000000.0 + 3650722201.0);
    QCOMPARE(h.eval(asec, "view.segBytes('resources')").toDouble(), 1503238553.0); // (the report's total less Android's)
    QCOMPARE(h.eval(asec, "view.taken").toDouble(), 7714573490.0); // (counted once)
    QCOMPARE(asec->property("total").toDouble(), 1610612736.0 + 950000000.0 + 3650722201.0);
    for (const QString &seg : {QString("Docker for agents  %1").arg(h.eval(asec, "view.bytes(1503238553)").toString()),
                               QString("Android devices  %1").arg(h.eval(asec, "view.bytes(6211334937)").toString())})
        QVERIFY2(texts.contains(seg), qPrintable(seg + " in " + texts));
    QVERIFY(h.eval(asec, "view.segShown('android') && view.segShown('resources')").toBool());
    auto *freeBtn = itemsNamed(h.view.contentItem(), "clean:resource_disk:t3/android").value(0);
    auto *emu = itemsNamed(h.view.contentItem(), "clean:resource_shared:android-emulator").value(0);
    auto *sys = itemsNamed(h.view.contentItem(), "clean:resource_shared:android-35").value(0);
    QVERIFY(freeBtn && emu && sys);
    QVERIFY(!emu->childItems().value(0)->isEnabled()); // (in use)
    h.shot("android-machine-storage");
    h.click(freeBtn);
    QTRY_VERIFY2(h.texts().contains("Free? Installed apps go"), qPrintable(h.texts()));
    QTest::qWait(550);
    h.click(freeBtn);
    QTRY_COMPARE(host.count("POST", "/machines/m1/storage/clean"), 1);
    // (off until that one is done and the storage read again, which may make it anew)
    QTRY_VERIFY((sys = itemsNamed(h.view.contentItem(), "clean:resource_shared:android-35").value(0)) && sys->childItems().value(0)->isEnabled());
    h.click(sys);
    QTRY_VERIFY2(h.texts().contains("Remove? Chats' devices on it go too"), qPrintable(h.texts()));

    // a machine that can't run devices: why, the packages' command, Check again for Android
    QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, m2), Q_ARG(QVariant, "resources"));
    QTRY_COMPARE(lines("machineCanRun"), QStringList{"Can run: Docker (VM)\nAndroid devices can't run here: the Android emulator needs libpulse0, libxi6"});
    openFixes();
    QCOMPARE(lines("fixCommand"), QStringList{"sudo apt install --no-install-recommends libpulse0 libxi6"});
    QQuickItem *again = nullptr;
    for (QQuickItem *d : itemsNamed(h.view.contentItem(), "machineCheckAgain")) if (d->isVisible()) again = d;
    QVERIFY(again);
    h.shot("android-machine-cant-run");
    h.click(again);
    QTRY_COMPARE(host.count("POST", "/machines/m2/resources/setup"), 1);
    QJsonObject setupBody;
    for (const auto &q : host.log) if (q.method == "POST" && q.path == "/machines/m2/resources/setup") setupBody = q.body;
    QCOMPARE(setupBody, (QJsonObject{{"kind", "android"}}));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Watch in the window (Main.qml): a device's Watch opens its viewer, one window per chat
// (Watch again raises the same one), it reads the screen; closed, it goes, and the next
// Watch opens a fresh one; Open chat in it selects the chat.
void SwitchboardTests::deviceWatchInTheWindow() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    int screens = 0;
    auto base = mw.custom;
    mw.custom = [&, base](const MockGitHost::Req &r, int &st, QByteArray &out) {
        if (r.method == "GET" && r.path == "/threads/h1/resources/android/screen") {
            ++screens;
            out = screenMeta(72, 160, 1) + screenFrame(Qt::green) + screenRecord('E', R"({"reason":"the device stopped","by":"agent"})");
            return true;
        }
        return base ? base(r, st, out) : false;
    };
    b.m_machines = {QVariantMap{{"id", "m1"}, {"name", "gmktec"}, {"online", true}, {"capability", QVariantMap{{"android", QVariantMap{{"tier", "device"}, {"limit", 0}}}}}}};
    b.handleEvent(resourceEv(device("h1", "running", now, 1)));
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    auto viewers = [] {
        QList<QQuickWindow *> out;
        for (QWindow *t : QGuiApplication::topLevelWindows())
            if (t->objectName() == "deviceViewer" && t->isVisible()) out << qobject_cast<QQuickWindow *>(t);
        return out;
    };
    QVERIFY(viewers().isEmpty());
    b.watchDevice("h1");
    QTRY_COMPARE(viewers().size(), 1);
    QQuickWindow *v = viewers().first();
    QCOMPARE(v->title(), QString("Android device · Fix the login form"));
    auto *dev = qobject_cast<DeviceScreen *>(v->findChild<QObject *>("deviceScreen"));
    QVERIFY(dev);
    QTRY_COMPARE(dev->frames(), 1);
    QTRY_COMPARE(dev->state(), QString("ended"));
    QCOMPARE(screens, 1);
    // Watch again: the same window
    b.watchDevice("h1");
    QTest::qWait(200);
    QCOMPARE(viewers().size(), 1);
    QCOMPARE(viewers().first(), v);
    // Open chat: the chat is selected
    b.m_threadId = "main";
    QMetaObject::invokeMethod(v, "openChat", Q_ARG(QString, QString("h1")));
    QTRY_COMPARE(b.threadId(), QString("h1"));
    // closed: gone; the next Watch opens a fresh window and reads the screen again
    QPointer<QQuickWindow> was = v;
    v->close();
    QTRY_VERIFY(was.isNull());
    QVERIFY(viewers().isEmpty());
    b.watchDevice("h1");
    QTRY_COMPARE(viewers().size(), 1);
    QTRY_COMPARE(screens, 2);
    viewers().first()->close();
    QTRY_VERIFY(viewers().isEmpty());
    // the app's window closing takes an open viewer along: none is left alone, keeping the app open
    b.watchDevice("h1");
    QTRY_COMPARE(viewers().size(), 1);
    w->close();
    QTRY_VERIFY(viewers().isEmpty());
}

// A refusal the chat's Android device met says so (its network is the chat's).
void SwitchboardTests::androidEgressBlocked() {
    ChatModel m;
    m.apply(QVariantMap{{"id", 1}, {"type", "egress_blocked"}, {"ts", 1}, {"payload", QVariantMap{{"host", "ads.example.com"}, {"reason", "not allowed"}, {"via", "device"}}}});
    m.apply(QVariantMap{{"id", 2}, {"type", "egress_blocked"}, {"ts", 2}, {"payload", QVariantMap{{"host", "pypi.org"}, {"reason", "not allowed"}}}});
    QStringList texts;
    for (int i = 0; i < m.rowCount(); ++i) texts << m.data(m.index(i), ChatModel::TextRole).toString();
    QVERIFY2(texts.contains("Network blocked for the Android device: ads.example.com (not allowed)"), qPrintable(texts.join("|")));
    QVERIFY2(texts.contains("Network blocked: pypi.org (not allowed)"), qPrintable(texts.join("|")));
}

void SwitchboardTests::androidReachesAServer() {
    const QString server = qEnvironmentVariable("SB_E2E_SERVER"), pid = qEnvironmentVariable("SB_E2E_PROJECT");
    if (server.isEmpty() || pid.isEmpty())
        QSKIP("set SB_E2E_SERVER and SB_E2E_PROJECT to run it against a server");
    LightTheme light;
    const QByteArray themeWas = qgetenv("SB_TEST_THEME");
    if (themeWas.isEmpty()) qputenv("SB_TEST_THEME", light.dir.path().toUtf8());
    auto themeBack = qScopeGuard([&] { if (themeWas.isEmpty()) qunsetenv("SB_TEST_THEME"); });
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
        QTest::qWaitFor([&] { return reply->isFinished(); }, 10000);
        const QVariantMap out = QJsonDocument::fromJson(reply->readAll()).object().toVariantMap();
        reply->deleteLater();
        return out;
    };
    auto get = [&](const QString &path) { return send("GET", path); };
    send("PATCH", "/projects/" + pid, R"({"android":"","android_api":0,"android_profile":""})");
    const QVariantMap setup = get("/resources/setup").value("android").toMap();
    QVERIFY2(!setup.isEmpty(), "the server has no Android setup");
    const bool accepted = setup.value("license_accepted").toBool();

    // Settings → Docker & devices: the Android card
    QObject *settings = w->findChild<QObject *>("settings");
    QVERIFY(settings);
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 10));
    QTRY_VERIFY_WITH_TIMEOUT(!visibleTexts("androidMachineState").isEmpty(), 10000);
    QCOMPARE(visibleTexts("androidLicenseText").value(0), setup.value("license").toMap().value("text").toString());
    QCOMPARE(visibleTexts("androidLicenseState"), QStringList{accepted ? "Accepted for this server." : "Set up accepts it for this server."});
    QStringList names;
    for (const QVariant &v : setup.value("versions").toList())
        names << QString("Android %1 (API %2)").arg(v.toMap().value("name").toString().section(' ', 1)).arg(v.toMap().value("api").toInt())
                 + (v.toMap().value("default").toBool() ? ", the default" : "");
    QCOMPARE(visibleTexts("androidKeepText"), names);
    qInfo() << "android machines:" << visibleTexts("androidMachineState") << visibleTexts("androidVersionLine");
    mw.shot(w, "e2e-settings-android");
    QMetaObject::invokeMethod(settings, "close");

    // the project: the switch, version and shape; the licence's line until it's accepted
    b.openProjectSettings(pid, "resources");
    QTRY_VERIFY_WITH_TIMEOUT(shown("projectAndroidSwitch"), 10000);
    QTest::qWait(500); // (the dialog's entrance)
    QQuickItem *sw = shown("projectAndroidSwitch");
    QVERIFY(!sw->property("checked").toBool());
    click(sw);
    QTRY_COMPARE_WITH_TIMEOUT(get("/projects/" + pid).value("project").toMap().value("android").toString(), QString("on"), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(shown("projectAndroidVersion"), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(shown("projectAndroidVersion")->property("model").toStringList().contains("Android 15 (API 35) (default)"), 10000);
    QCOMPARE(shown("projectAndroidShape")->property("model").toStringList().value(0), QString("Phone · 720×1600"));
    QTRY_COMPARE_WITH_TIMEOUT(!!shown("projectAndroidLicense"), !accepted, 10000);
    if (!accepted) QTRY_VERIFY_WITH_TIMEOUT(!shown("prepareAndroid")->isEnabled(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!visibleTexts("androidReadinessLine").isEmpty(), 10000);
    qInfo() << "project readiness:" << visibleTexts("androidReadinessLine");
    mw.shot(w, "e2e-project-android");
    // the shape: PATCH at once
    QMetaObject::invokeMethod(shown("projectAndroidShape"), "activated", Q_ARG(int, 2));
    QTRY_COMPARE_WITH_TIMEOUT(get("/projects/" + pid).value("project").toMap().value("android_profile").toString(), QString("tablet"), 10000);
    QMetaObject::invokeMethod(shown("projectAndroidShape"), "activated", Q_ARG(int, 0));
    QTRY_COMPARE_WITH_TIMEOUT(get("/projects/" + pid).value("project").toMap().value("android_profile").toString(), QString("phone"), 10000);
    if (!accepted) { // the Settings line's button takes the user there
        click(shown("projectAndroidOpenSettings"));
        QTRY_VERIFY_WITH_TIMEOUT(settings->property("visible").toBool() && !visibleTexts("androidMachineState").isEmpty(), 10000);
        QMetaObject::invokeMethod(settings, "close");
    }
    QMetaObject::invokeMethod(w->findChild<QObject *>("projectDlg"), "close");

    if (qEnvironmentVariable("SB_E2E_ANDROID_SETUP") == "1") {
        // Set up through the card: the licence accepted, the default version downloaded and its first boot, live
        QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 10));
        QTRY_VERIFY_WITH_TIMEOUT(shown("androidSetupAll"), 10000);
        QTest::qWait(500);
        const bool toDo = shown("androidSetupAll")->isEnabled(); // (nothing left to set up: a fresh -data runs it all)
        if (!toDo) qInfo() << "nothing left to set up here: the card and the project's readiness only";
        if (toDo) {
            click(shown("androidSetupAll"));
            QTRY_VERIFY_WITH_TIMEOUT(get("/resources/setup").value("android").toMap().value("license_accepted").toBool(), 15000);
            QTRY_COMPARE_WITH_TIMEOUT(visibleTexts("androidLicenseState"), QStringList{"Accepted for this server."}, 10000);
            QTRY_VERIFY2_WITH_TIMEOUT(visibleTexts("androidMachineState").value(0).startsWith("Setting up"), qPrintable(visibleTexts("androidMachineState").join("|")), 60000);
            QTest::qWait(3000); // (its first progress)
            qInfo() << "setting up:" << visibleTexts("androidMachineState") << visibleTexts("androidVersionLine");
            mw.shot(w, "e2e-settings-android-setting-up");
        }
        const int wait = qEnvironmentVariableIntValue("SB_E2E_ANDROID_WAIT") > 0 ? qEnvironmentVariableIntValue("SB_E2E_ANDROID_WAIT") : 1800;
        QString last;
        QTRY_VERIFY2_WITH_TIMEOUT((last = visibleTexts("androidMachineState").value(0) + " / " + visibleTexts("androidVersionLine").join("|"), last.startsWith("Ready")),
                                  qPrintable(last), wait * 1000);
        qInfo() << "ready:" << last;
        mw.shot(w, "e2e-settings-android-ready");
        QMetaObject::invokeMethod(settings, "close");
        b.openProjectSettings(pid, "resources");
        QTRY_VERIFY_WITH_TIMEOUT(shown("prepareAndroid"), 10000);
        QVERIFY(!shown("projectAndroidLicense"));
        QTRY_VERIFY2_WITH_TIMEOUT(visibleTexts("androidReadinessLine").value(0).startsWith("Android 15 (API 35) ready · "), qPrintable(visibleTexts("androidReadinessLine").join("|")), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!shown("prepareAndroid")->isEnabled(), 10000); // (every machine ready: nothing to prepare)
        mw.shot(w, "e2e-project-android-ready");
        QMetaObject::invokeMethod(w->findChild<QObject *>("projectDlg"), "close");
    }
    send("PATCH", "/projects/" + pid, R"({"android":""})");
}

// Watch against a real server (switchboard-core's swbctl serve) and a chat whose Android
// device runs (SB_E2E_SERVER, SB_E2E_CHAT; skipped otherwise): the viewer opens from the
// backend, reads real frames (portrait, as the device stands); with SB_E2E_WATCH_TURN=1 it
// then waits (up to 3 min) while the device is turned by someone else: the frames come
// upright in landscape and back in portrait, the window refitting itself (switchboard-core
// turns them: client-contract.md, "The live screen"). Closed, the stream goes.
void SwitchboardTests::deviceWatchReachesAServer() {
    const QString server = qEnvironmentVariable("SB_E2E_SERVER"), chat = qEnvironmentVariable("SB_E2E_CHAT");
    if (server.isEmpty() || chat.isEmpty())
        QSKIP("set SB_E2E_SERVER and SB_E2E_CHAT (a chat whose device runs) to run it against a server");
    MainWindowHarness mw(server);
    QVERIFY(mw.ready);
    Backend &b = mw.backend;
    b.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(b.connected(), 15000);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    b.loadMachines();
    QTRY_VERIFY_WITH_TIMEOUT(b.resourcesSupported(), 10000);
    auto viewer = []() -> QQuickWindow * {
        for (QWindow *t : QGuiApplication::topLevelWindows())
            if (t->objectName() == "deviceViewer" && t->isVisible()) return qobject_cast<QQuickWindow *>(t);
        return nullptr;
    };
    b.watchDevice(chat);
    QTRY_VERIFY_WITH_TIMEOUT(viewer(), 10000);
    QQuickWindow *v = viewer();
    auto *dev = qobject_cast<DeviceScreen *>(v->findChild<QObject *>("deviceScreen"));
    QVERIFY(dev);
    QTRY_VERIFY_WITH_TIMEOUT(dev->frames() >= 1, 20000);
    QVERIFY2(dev->state() != "ended", qPrintable(dev->message()));
    QVERIFY2(dev->frameSize().height() > dev->frameSize().width(), qPrintable(QString("%1x%2").arg(dev->frameSize().width()).arg(dev->frameSize().height())));
    QCOMPARE(dev->meta().value("device_width").toInt(), 720);
    QVERIFY(dev->viewers() >= 1);
    mw.shot(v, "device-watch-real-portrait");
    if (qEnvironmentVariable("SB_E2E_WATCH_TURN") == "1") {
        QTRY_VERIFY_WITH_TIMEOUT(dev->frameSize().width() > dev->frameSize().height(), 180000);
        QVERIFY(dev->meta().value("rotation").toInt() == 1 || dev->meta().value("rotation").toInt() == 3);
        QTest::qWait(3000); // (past the poll's lag: the settled picture)
        mw.shot(v, "device-watch-real-landscape");
        QTRY_VERIFY_WITH_TIMEOUT(dev->frameSize().height() > dev->frameSize().width(), 180000);
        QCOMPARE(dev->meta().value("rotation").toInt(), 0);
        QTest::qWait(3000);
        mw.shot(v, "device-watch-real-portrait-again");
    }
    QPointer<QQuickWindow> was = v;
    v->close();
    QTRY_VERIFY(was.isNull());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}
