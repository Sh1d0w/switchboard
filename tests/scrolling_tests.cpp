#include "switchboard_tests.h"

// At the end of a chat, the view follows what comes: after a send, the agent starting, its
// steps and the working dots below them, every frame at the bottom and no "Latest" pill.
// Opening a chat shows its end from the first frame, never its top.
void SwitchboardTests::chatFollowsItsEnd() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Backend backend("http://127.0.0.1:1");
    backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"title", "One"}});
    backend.m_threads.insert("t2", QVariantMap{{"id", "t2"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "running"}, {"title", "Two"}});
    QVariantList history;
    for (int i = 0; i < 40; ++i) {
        history << ev(2 * i + 1, "user_message", {{"text", QString("question %1").arg(i)}});
        history << ev(2 * i + 2, "assistant_text", {{"message_id", QString("m%1").arg(i)}, {"text", QString("answer %1\n\n").arg(i).repeated(3)}});
    }
    QQuickView view;
    view.engine()->addImageProvider("icon", new IconProvider);
    for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
             {"theme", &theme}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", &md}, {"preview", &preview}, {"clipboard", &clipboard}})
        view.rootContext()->setContextProperty(name, obj);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/ChatPane.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(900, 700);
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
    QQmlContext *ctx = qmlContext(view.rootObject());
    auto js = [&](const QString &code) { return QQmlExpression(ctx, view.rootObject(), code).evaluate(); };
    QStringList bad;
    auto check = [&](const QString &when, int frames) {
        for (int f = 0; f < frames; ++f) {
            QTest::qWait(16);
            (void)view.grabWindow(); // (a frame: what the user would see)
            const double y = list->property("contentY").toDouble(), h = list->property("height").toDouble(),
                         ch = list->property("contentHeight").toDouble(), oy = list->property("originY").toDouble();
            const double gap = ch + oy - (y + h);
            const bool pill = !js("list.atEnd || list.latestPinned").toBool();
            if (list->opacity() > 0 && (gap > 2 || pill)) {
                bad << QString("%1, frame %2: %3 px above the end%4").arg(when).arg(f).arg(gap).arg(pill ? ", the Latest pill" : "");
                return;
            }
        }
    };
    // opening a chat (its history arrives as a whole: a reset)
    backend.selectThread("t1");
    backend.m_chat.load(history);
    backend.setHistoryLoading(false);
    check("opened", 30);
    // a send: the text goes, the message comes back, the agent starts and works
    js("input.text = 'line one\\nline two\\nline three'");
    QTest::qWait(50);
    js("send()");
    backend.m_chat.apply(ev(1000, "user_message", {{"text", "please fix it"}}));
    check("sent", 10);
    QVariantMap t = backend.m_threads.value("t1").toMap();
    t.insert("status", "running");
    backend.m_threads.insert("t1", t);
    emit backend.threadChanged();
    backend.m_chat.apply(ev(1001, "run_started", {}));
    check("started", 30);
    for (int i = 0; i < 4; ++i) {
        backend.m_chat.apply(ev(1002 + i, "tool_call", {{"id", QString("c%1").arg(i)}, {"title", QString("grep %1").arg(i)}, {"status", "completed"}, {"output", "x"}}));
        check(QString("step %1").arg(i), 8);
    }
    backend.m_chat.apply(ev(1010, "assistant_delta", {{"message_id", "z"}, {"text", "Found it.\n\nThe fix is "}}));
    check("streaming", 20);
    // the view springing back into bounds (it grew) isn't the user scrolling away
    js("list.contentY = list.contentY + 300");
    backend.m_chat.apply(ev(1011, "tool_call", {{"id", "c9"}, {"title", "make"}, {"status", "completed"}, {"output", "ok"}}));
    QTest::qWait(400);
    check("sprang back", 10);
    // the user scrolling up with the wheel leaves the end: the view stays put, the pill shows
    const QPointF mid(450, 300);
    const double before = list->property("contentY").toDouble();
    auto wheel = [&](QPoint pixels, QPoint angle, Qt::ScrollPhase phase) {
        const QPointF at = list->mapFromScene(mid);
        QWheelEvent e(at, view.mapToGlobal(mid), pixels, angle, Qt::NoButton, Qt::NoModifier, phase, false);
        QCoreApplication::sendEvent(list, &e); // (straight to the view: the window's delivery needs a real pointer)
        QTest::qWait(16);
    };
    // a touchpad: pixel deltas in phases (neither a drag nor a flick)
    wheel({}, {}, Qt::ScrollBegin);
    for (int i = 0; i < 12; ++i)
        wheel(QPoint(0, 40), QPoint(0, 120), Qt::ScrollUpdate);
    wheel({}, {}, Qt::ScrollEnd);
    QTest::qWait(600);
    const double scrolled = list->property("contentY").toDouble();
    QVERIFY2(scrolled < before - 100, qPrintable(QString("the wheel didn't scroll: %1 -> %2").arg(before).arg(scrolled)));
    QVERIFY2(!js("list.atEnd || list.latestPinned").toBool(), "scrolling up didn't leave the end");
    backend.m_chat.apply(ev(1012, "tool_call", {{"id", "c10"}, {"title", "ls"}, {"status", "completed"}, {"output", "ok"}}));
    QTest::qWait(100);
    QCOMPARE(list->property("contentY").toDouble(), scrolled);
    js("list.atEnd = true; list.latestPinned = true; list.positionViewAtEnd()"); // (the pill)
    QTest::qWait(50);
    // one flick up from the very end (its first step counts: the end's margin isn't "past the end")
    js("list.flick(0, 1500)");
    QTest::qWait(600);
    QVERIFY2(!js("list.atEnd || list.latestPinned").toBool(), "a flick up from the end didn't leave it");
    js("list.atEnd = true; list.latestPinned = true; list.positionViewAtEnd()");
    QTest::qWait(50);
    // one click on the scrollbar's track, above the handle: a single jump up from the end
    QQuickItem *bar = qvariant_cast<QQuickItem *>(js("vbar"));
    QVERIFY(bar);
    const QPointF track = bar->mapToScene(QPointF(bar->width() / 2, 30));
    QTest::mouseMove(&view, track.toPoint());
    QTest::qWait(100);
    QTest::mouseClick(&view, Qt::LeftButton, {}, track.toPoint());
    QTest::qWait(300);
    QVERIFY2(!js("list.atEnd || list.latestPinned").toBool(), qPrintable(QString("a click on the scrollbar's track didn't leave the end (y %1)").arg(list->property("contentY").toDouble())));
    js("list.atEnd = true; list.latestPinned = true; list.positionViewAtEnd()");
    // a chat whose history is still loading, then arrives (no working dots meanwhile)
    backend.selectThread("t2");
    QVERIFY(!js("list.footerItem.active").toBool());
    backend.m_chat.load(history);
    backend.setHistoryLoading(false);
    check("opened while it works", 30);
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// A mouse wheel's notch from the very end must scroll up at once (the report: the first
// 2–4 notches did nothing — the chat only "unlocked" after several). The notch here is
// angleDelta only, no phase, no pixel delta: a clicky wheel on X11/Windows, which Qt's
// Flickable handles with movementStarting() plus a one-step timeline.
void SwitchboardTests::wheelNotchLeavesTheEndAtOnce() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Backend backend("http://127.0.0.1:1");
    backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"title", "One"}});
    QVariantList history;
    for (int i = 0; i < 40; ++i) {
        history << ev(2 * i + 1, "user_message", {{"text", QString("question %1").arg(i)}});
        history << ev(2 * i + 2, "assistant_text", {{"message_id", QString("m%1").arg(i)}, {"text", QString("answer %1\n\n").arg(i).repeated(3)}});
    }
    QQuickView view;
    view.engine()->addImageProvider("icon", new IconProvider);
    for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
             {"theme", &theme}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", &md}, {"preview", &preview}, {"clipboard", &clipboard}})
        view.rootContext()->setContextProperty(name, obj);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/ChatPane.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(900, 700);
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
    QQmlContext *ctx = qmlContext(view.rootObject());
    auto js = [&](const QString &code) { return QQmlExpression(ctx, view.rootObject(), code).evaluate(); };
    // Open the chat and let it settle at its end
    backend.selectThread("t1");
    backend.m_chat.load(history);
    backend.setHistoryLoading(false);
    for (int f = 0; f < 30; ++f) {
        QTest::qWait(16);
        (void)view.grabWindow();
    }
    const double ch = list->property("contentHeight").toDouble(), oy = list->property("originY").toDouble(),
                 h = list->property("height").toDouble(), y0 = list->property("contentY").toDouble();
    QVERIFY2(ch + oy - (y0 + h) <= 2, qPrintable(QString("the chat did not settle at its end (%1 px above)").arg(ch + oy - (y0 + h))));
    QVERIFY2(js("list.atEnd").toBool(), "the chat did not settle at its end");
    // One notch from the very end, then consecutive ones (realistic fast scrolling)
    QElapsedTimer clock;
    clock.start();
    const QPointF mid(450, 300); // (over the transcript: a wheel event's scene position is its first argument)
    auto notch = [&]() {
        QWheelEvent e(mid, view.mapToGlobal(mid), QPoint(), QPoint(0, 120),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        e.setTimestamp(100 + clock.elapsed()); // (real events carry a timestamp; 0 is discarded as "insufficient elapsed time")
        // To the window, as a real wheel event arrives: QWindow::event dispatches it into the
        // scene graph, where pointer handlers (the list's WheelHandler) see it first. An item
        // target skips the handlers and reaches only the flickable's native wheel handling.
        QCoreApplication::sendEvent(&view, &e);
    };
    // One notch from the very end must leave the end by a full notch (>100 px), not stall.
    // Poll contentY while forcing a frame each step (grabWindow renders one frame per step,
    // the same way the settle loop above settles the view), so a snap-back after the write —
    // stickToEnd re-sticking, a fixup — has time to land and the checks below catch it.
    // Track the furthest point reached: scrolling up from the end never overshoots back, so
    // it is also the net scroll.
    notch();
    double minSeen = y0;
    for (int f = 0; f < 40; ++f) { // ~640 ms: well past anything the write could set in motion
        QTest::qWait(16);
        (void)view.grabWindow();
        const double y = list->property("contentY").toDouble();
        minSeen = qMin(minSeen, y);
    }
    QVERIFY2(y0 - minSeen > 100, qPrintable(QString("one notch didn't scroll up: %1 -> %2").arg(y0).arg(minSeen)));
    // And no more than two notches' worth: a notch is 120 px (Scrolling::WheelLines 5 × 24),
    // so more than that means the step was applied twice or the view moved by itself.
    QVERIFY2(y0 - minSeen <= 240, qPrintable(QString("one notch scrolled more than two notches' worth: %1 -> %2").arg(y0).arg(minSeen)));
    QVERIFY2(!js("list.atEnd || list.latestPinned").toBool(), "scrolling up didn't leave the end (the pill stayed hidden)");
    for (int i = 0; i < 3; ++i) {
        notch();
        QTest::qWait(150);
    }
    QTest::qWait(400);
    const double y1 = list->property("contentY").toDouble();
    QVERIFY2(y0 - y1 > 300, qPrintable(QString("consecutive notches didn't add up: %1 -> %2").arg(y0).arg(y1)));
    QVERIFY2(!js("list.atEnd || list.latestPinned").toBool(), "consecutive notches re-attached to the end");
    // Scrolling back down re-attaches: the handler's downward write carries no marker, and a
    // write landing inside atBottom()'s 40 px margin re-pins (onContentYChanged's else branch).
    // The count is not fixed — rows realizing as the view moves grow contentHeight — so scroll
    // down until the end is reached, within a bound (12 notches = 1440 px, well past the trip
    // up above; the failure names the position so a stall is diagnosable).
    bool reattached = false;
    int notches = 0;
    for (; notches < 12; ++notches) {
        QWheelEvent down(mid, view.mapToGlobal(mid), QPoint(), QPoint(0, -120),
                         Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        down.setTimestamp(100 + clock.elapsed());
        QCoreApplication::sendEvent(&view, &down);
        QTest::qWait(150);
        reattached = js("list.atEnd").toBool();
        if (reattached)
            break;
    }
    QVERIFY2(reattached, qPrintable(QString("scrolling back down never re-attached to the end (%1 notches of 120 px, y %2)")
                                        .arg(notches).arg(list->property("contentY").toDouble())));
    // One more notch: the re-pin can stop up to atBottom()'s 40 px margin short of the end, and
    // nothing guarantees a snap; this one is clamped to it (a no-op when already exactly there).
    QWheelEvent clamp(mid, view.mapToGlobal(mid), QPoint(), QPoint(0, -120),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    clamp.setTimestamp(100 + clock.elapsed());
    QCoreApplication::sendEvent(&view, &clamp);
    for (int f = 0; f < 25; ++f) { // ~400 ms, a frame forced each step: any snap lands before the geometry is read
        QTest::qWait(16);
        (void)view.grabWindow();
    }
    QVERIFY2(js("list.atEnd && list.latestPinned").toBool(), "back at the end but not re-attached (the pill would stay hidden)");
    const double ch2 = list->property("contentHeight").toDouble(), oy2 = list->property("originY").toDouble(),
                 yEnd = list->property("contentY").toDouble(), h2 = list->property("height").toDouble();
    QVERIFY2(ch2 + oy2 - (yEnd + h2) <= 2, qPrintable(QString("re-attached but not at the end (%1 px above)").arg(ch2 + oy2 - (yEnd + h2))));
}

// A two-finger swipe as QtWayland delivers it on Omarchy (Hyprland's scroll_factor 0.4: 4 px
// a frame for a 10 px finger step), in a native ListView and in the transcript's
// TranscriptWheel: the view moves 1.5× the pixels during the swipe and glides on after the
// lift (the report: "very slow" — 0.4× the finger, dead stop at the lift). Fingers resting
// before the lift don't glide; a wheel notch or a click stops a glide; a mouse wheel's notch
// is unchanged.
void SwitchboardTests::touchpadSwipeGlides() {
    QmlHarness h(400, 600);
    QVERIFY2(h.load("import QtQuick\nItem {\n"
                    "  ListView { objectName: \"native\"; x: 0; width: 200; height: 600; model: 400; delegate: Text { height: 30; text: index } }\n"
                    "  ListView { id: t; objectName: \"transcript\"; x: 200; width: 200; height: 600; model: 400; contentY: 6000; delegate: Text { height: 30; text: index }\n"
                    "    TranscriptWheel { view: t } }\n}"),
             qPrintable(h.warnings.join("\n")));
    QQuickItem *native = qobject_cast<QQuickItem *>(h.find("native")), *transcript = qobject_cast<QQuickItem *>(h.find("transcript"));
    QVERIFY(native && transcript);
    QPointingDevice pad("touchpad", 8589934593, QInputDevice::DeviceType::TouchPad, QPointingDevice::PointerType::Finger,
                        QInputDevice::Capability::Position | QInputDevice::Capability::Scroll | QInputDevice::Capability::PixelScroll,
                        10, 0, "Hyprland");
    qint64 stamp = 100; // (the compositor's timestamps: frames 8 ms apart however busy the machine is)
    Qt::KeyboardModifiers mods;
    QQuickWindow *window = &h.view;
    auto send = [&](QPointF at, Qt::ScrollPhase phase, QPoint px, QPoint angle, Qt::MouseEventSource src) {
        QWheelEvent e(at, window->mapToGlobal(at), px, angle, Qt::NoButton, mods, phase, false, src, &pad);
        e.setTimestamp(stamp);
        QCoreApplication::sendEvent(window, &e);
    };
    auto settle = [&](int ms) {
        for (QElapsedTimer t; !t.isValid() || t.elapsed() < ms;) {
            if (!t.isValid())
                t.start();
            QTest::qWait(16);
            (void)h.view.grabWindow();
        }
    };
    struct Travel { double during, after; };
    // 12 frames of 4 px, 8 ms apart (a quick swipe: 500 px/s of pixels), down the content
    auto swipe = [&](QQuickItem *list, int restMs) {
        const QPointF at = list->mapToScene(QPointF(100, 300));
        const double y0 = list->property("contentY").toDouble();
        send(at, Qt::ScrollBegin, {}, {}, Qt::MouseEventNotSynthesized);
        for (int i = 0; i < 12; ++i) {
            stamp += 8;
            if (qEnvironmentVariableIsSet("SB_RECORDING")) // (the swipe at its own pace on screen)
                QTest::qWait(8);
            send(at, Qt::ScrollUpdate, {0, -4}, {0, -48}, Qt::MouseEventSynthesizedBySystem);
        }
        stamp += 8 + restMs;
        const double y1 = list->property("contentY").toDouble();
        send(at, Qt::ScrollEnd, {}, {}, Qt::MouseEventSynthesizedBySystem);
        settle(1600);
        stamp += 2000;
        return Travel{y1 - y0, list->property("contentY").toDouble() - y1};
    };
    // before: Qt's own path, as the app was
    const Travel nativeBefore = swipe(native, 0), transcriptBefore = swipe(transcript, 0);
    qInfo("before: native %.0f px during + %.0f after; transcript %.0f + %.0f", nativeBefore.during, nativeBefore.after,
          transcriptBefore.during, transcriptBefore.after);
    Scrolling::TouchpadMomentum momentum;
    qApp->installEventFilter(&momentum);
    for (QQuickItem *list : {native, transcript}) {
        const Travel t = swipe(list, 0);
        const double before = list == native ? nativeBefore.during : transcriptBefore.during; // (Flickable's drag start takes a frame)
        qInfo("after: %s %.0f px during + %.0f after", list->objectName().toLatin1().constData(), t.during, t.after);
        QVERIFY2(qAbs(t.during - 1.5 * before) <= 6, qPrintable(QString("%1: the swipe moved %2, not 1.5 × %3").arg(list->objectName()).arg(t.during).arg(before)));
        QVERIFY2(t.after >= 150, qPrintable(QString("%1: no glide after the lift (%2 px)").arg(list->objectName()).arg(t.after)));
        QVERIFY(!momentum.gliding());
        const Travel rest = swipe(list, 80);
        QVERIFY2(qAbs(rest.after) <= 1, qPrintable(QString("%1: glided %2 px after the fingers rested").arg(list->objectName()).arg(rest.after)));
    }
    auto lift = [&](QQuickItem *list) {
        const QPointF at = list->mapToScene(QPointF(100, 300));
        send(at, Qt::ScrollBegin, {}, {}, Qt::MouseEventNotSynthesized);
        for (int i = 0; i < 12; ++i) {
            stamp += 8;
            send(at, Qt::ScrollUpdate, {0, -4}, {0, -48}, Qt::MouseEventSynthesizedBySystem);
        }
        stamp += 8;
        send(at, Qt::ScrollEnd, {}, {}, Qt::MouseEventSynthesizedBySystem);
        return at;
    };
    // a click stops the glide where it is
    for (QQuickItem *list : {native, transcript}) {
        const QPointF at = lift(list);
        QVERIFY(momentum.gliding());
        QTest::qWait(60);
        QTest::mousePress(&h.view, Qt::LeftButton, {}, at.toPoint());
        QTest::mouseRelease(&h.view, Qt::LeftButton, {}, at.toPoint());
        QVERIFY(!momentum.gliding());
        settle(50); // (a Flickable settles its drag's last frame)
        const double stopped = list->property("contentY").toDouble();
        settle(300);
        QCOMPARE(list->property("contentY").toDouble(), stopped);
        stamp += 2000;
    }
    // Ctrl held at the lift (a zoom): no glide
    mods = Qt::ControlModifier;
    lift(native);
    QVERIFY(!momentum.gliding());
    mods = {};
    stamp += 2000;
    const QPointF at = transcript->mapToScene(QPointF(100, 300));
    const double y = transcript->property("contentY").toDouble();
    // a mouse wheel's notch: untouched (120 px at once in the transcript)
    send(at, Qt::NoScrollPhase, {}, {0, 120}, Qt::MouseEventNotSynthesized);
    QCOMPARE(transcript->property("contentY").toDouble(), y - 120);
    // in a swipe, a sub-pixel frame (its angle < 12) moves nothing; a notch then (angle 120,
    // no pixels, as QtWayland sends one mid-swipe) still scrolls
    send(at, Qt::ScrollBegin, {}, {}, Qt::MouseEventNotSynthesized);
    stamp += 8;
    send(at, Qt::ScrollUpdate, {}, {0, -6}, Qt::MouseEventSynthesizedBySystem);
    QCOMPARE(transcript->property("contentY").toDouble(), y - 120);
    stamp += 8;
    send(at, Qt::ScrollUpdate, {}, {0, -120}, Qt::MouseEventSynthesizedBySystem);
    QVERIFY(transcript->property("contentY").toDouble() > y - 120);
    stamp += 8;
    send(at, Qt::ScrollEnd, {}, {}, Qt::MouseEventSynthesizedBySystem);
    QVERIFY(!momentum.gliding());
    // the window closes mid-glide: the glide ends with it
    {
        auto *other = new QQuickView;
        other->setResizeMode(QQuickView::SizeRootObjectToView);
        other->setSource(QUrl("data:text/plain,import QtQuick\nListView { width: 200; height: 600; model: 400; delegate: Text { height: 30; text: index } }"));
        other->resize(200, 600);
        other->show();
        QVERIFY(QTest::qWaitForWindowExposed(other));
        window = other;
        stamp += 2000;
        lift(other->rootObject());
        QVERIFY(momentum.gliding());
        QTest::qWait(40);
        delete other;
        window = &h.view;
        QTRY_VERIFY(!momentum.gliding());
    }
    qApp->removeEventFilter(&momentum);
}

// A description taller than the view's cap: the wheel over it scrolls the page to its end,
// then the request; a line under it says there's more.
void SwitchboardTests::pullDetailTallDescriptionScrolls() {
    MockGitHost host;
    QString html;
    for (int i = 0; i < 300; ++i)
        html += QString("<p style=\"margin:0;height:30px\">Step %1: move the %2 table to the new schema and check its row count.</p>")
                    .arg(i + 1).arg(QStringList{"accounts", "sessions", "invoices", "audit_log", "webhooks"}.at(i % 5));
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path != "/projects/pj/pulls/portal/42/preview" || r.method != "GET")
            return false;
        body = QJsonDocument(QJsonObject{{"repo", "portal"}, {"number", 42}, {"kind", "pull_request"}, {"title", "Migrate the billing tables"}, {"state", "open"},
                                         {"draft", false}, {"branch", "sb/billing-schema"}, {"base", "main"}, {"head_sha", "7be0d13f42"}, {"description_html", html},
                                         {"additions", 412}, {"deletions", 88}, {"changed_files", 1}, {"files_truncated", false}, {"url", "https://example.invalid/portal/pull/42"},
                                         {"commits", QJsonArray{QJsonObject{{"sha", "7be0d13f42"}, {"title", "Move the billing tables"}, {"author", "sb-agent"}}}},
                                         {"files", QJsonArray{QJsonObject{{"path", "db/migrations/0042_billing.sql"}, {"additions", 412}, {"deletions", 88}}}},
                                         {"checks", QJsonObject{{"state", "passing"}, {"runs", QJsonArray{QJsonObject{{"name", "build"}, {"status", "passing"}, {"seconds", 61}}}}}},
                                         {"reviews", QJsonArray{}}, {"threads", QJsonArray{}}, {"unresolved", 0}, {"related", QJsonArray{}},
                                         {"agent", QJsonObject{{"thread_id", "th_a"}, {"title", "Billing schema"}, {"status", "idle"}, {"advisor", "none"}}},
                                         {"gates", QJsonArray{QJsonObject{{"key", "open"}, {"ok", true}, {"label", "Open"}},
                                                              QJsonObject{{"key", "checks"}, {"ok", true}, {"label", "Checks passing"}}}},
                                         {"mergeable", true}, {"blocked", ""}}).toJson();
        return true;
    };
    AppHarness h(host.url(), "dark", 900, 760);
    h.backend.m_projectId = "pj";
    QVERIFY2(h.load(R"(Rectangle { color: Ui.sidebar
            PullDetail { objectName: "pd"; anchors.fill: parent; repo: "portal"; number: 42 } })"), qPrintable(h.warnings.join("\n")));
    QObject *pd = h.find("pd");
    QMetaObject::invokeMethod(pd, "load", Q_ARG(QVariant, false));
    auto desc = qobject_cast<QQuickItem *>(h.find("pullDescription"));
    QVERIFY(desc);
    QTRY_VERIFY_WITH_TIMEOUT(desc->property("pageHeight").toDouble() > 8000, 20000);
    QTRY_COMPARE(desc->height(), 4000.0);
    QTRY_VERIFY_WITH_TIMEOUT(!desc->property("covered").toBool(), 5000);
    QQuickItem *flick = desc;
    while (flick && !flick->inherits("QQuickFlickable"))
        flick = flick->parentItem();
    QVERIFY(flick);
    const QPointF at = desc->mapToScene(QPointF(desc->width() / 2, 0)) + QPointF(0, 60);
    QVERIFY(at.y() < 700);
    auto wheel = [&](int angle) {
        QWheelEvent e(at, h.view.mapToGlobal(at), {}, {0, angle}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&h.view, &e);
    };
    auto pageY = [&] { return desc->property("scrollPosition").toPointF().y(); };
    // down: the page first, 120 px a notch as in the chat, fast ones too; the request stays
    wheel(-120);
    QTRY_COMPARE(pageY(), 120.0);
    for (int i = 0; i < 5; ++i)
        wheel(-120);
    QTRY_COMPARE(pageY(), 720.0);
    wheel(120);
    QTRY_COMPARE(pageY(), 600.0);
    QCOMPARE(flick->property("contentY").toDouble(), 0.0);
    auto hint = qobject_cast<QQuickItem *>(h.find("descContinues"));
    QVERIFY(hint && hint->isVisible());
    h.shot("pull-detail-tall-description");
    // to the page's end, then the request moves
    const double over = desc->property("pageHeight").toDouble() - desc->height();
    for (int i = 0; i < 200 && pageY() < over - 1; ++i) {
        wheel(-1200);
        QTest::qWait(20);
    }
    QTRY_VERIFY2(pageY() >= over - 1, qPrintable(QString::number(pageY())));
    wheel(-120);
    QTRY_VERIFY(flick->property("contentY").toDouble() > 0);
    for (int i = 0; i < 100 && hint->mapToScene(QPointF(0, hint->height())).y() > 560; ++i) {
        wheel(-120);
        QTest::qWait(5);
    }
    h.shot("pull-detail-tall-description-end");
    // up over the page: the page scrolls back, the request stays
    QTRY_VERIFY(!flick->property("moving").toBool());
    const double flickY = flick->property("contentY").toDouble();
    wheel(120);
    QTRY_VERIFY2(qAbs(pageY() - (over - 120)) <= 1, qPrintable(QString::number(pageY())));
    QCOMPARE(flick->property("contentY").toDouble(), flickY);
    // the page ends just short of its height (it does at a fractional scale): the request still takes over
    wheel(-1200);
    QTRY_VERIFY(pageY() >= over - 1);
    desc->setProperty("pageHeight", desc->height() + pageY() + 1.5);
    wheel(-120);
    QTRY_VERIFY(flick->property("contentY").toDouble() > flickY);
    desc->setProperty("pageHeight", desc->height() + 1.5); // (nothing to scroll to: nothing said)
    QVERIFY(!hint->isVisible());
}

// The Overview to its very end, with the pointer still: a swipe that starts over the description
// goes on over what comes up under it (a check's log, the cards), and never back.
void SwitchboardTests::pullOverviewScrollsToItsEnd_data() {
    QTest::addColumn<bool>("touchpad");
    QTest::newRow("touchpad") << true;
    QTest::newRow("wayland wheel") << false; // (a notch: 15 px beside its angle, and no phase)
}

void SwitchboardTests::pullOverviewScrollsToItsEnd() {
    QFETCH(bool, touchpad);
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedDock(mw);
    mw.backend.m_server.insert("pull_preview", true);
    mw.backend.m_server.insert("pull_review", true);
    QString html = "<h2>Summary</h2><p>Signing in from a deep link returns to that link, and an expired session renews once instead of looping.</p><h2>Changes</h2><ul>";
    for (const char *file : {"src/auth/session.ts", "src/auth/LoginForm.tsx", "src/auth/redirect.ts", "src/api/client.ts", "src/routes/guard.ts"})
        for (const char *what : {"keeps the target through the provider's redirect", "renews an expired token once, then asks to sign in", "drops the retry that caused the loop", "has tests for a slow and a refused renewal"})
            html += QString("<li><code>%1</code> %2</li>").arg(file, what);
    html += "</ul><h2>Testing</h2><ul>";
    for (const char *t : {"Sign in from a shared link", "Sign in with an expired session", "Sign out in one tab, act in another", "Refresh during the provider's redirect", "Sign in on a slow connection"})
        html += QString("<li>%1: passed in Firefox and Chromium</li>").arg(t);
    html += "</ul>";
    const QString head = "7be0d13f42";
    QJsonArray runs, commits;
    QString log;
    for (int i = 1; i <= 40; ++i)
        log += QString("  ok %1 - session renewal, case %1\n").arg(i);
    runs.append(QJsonObject{{"name", "ui-tests"}, {"status", "failing"}, {"seconds", 372}, {"log_tail", log + "  not ok 41 - renews once on a slow connection"}});
    for (const char *n : {"build", "lint", "unit-tests", "api-tests", "types", "licences", "docs"})
        runs.append(QJsonObject{{"name", n}, {"status", "passing"}, {"seconds", 61}});
    for (const char *t : {"Renew an expired session once", "Keep the target through the redirect", "Drop the login retry", "Guard the routes by session", "Test the slow renewal", "Move the session into its own file",
                          "Name the redirect's errors", "Read the token's expiry"})
        commits.append(QJsonObject{{"sha", commits.size() == 7 ? head : QString("%1c41e88").arg(commits.size() + 1)}, {"title", t}, {"author", "sb-agent"}});
    const auto seeded = mw.custom;
    mw.custom = [&, seeded](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.method == "GET" && r.path == "/projects/" + mw.pid + "/pulls/portal/42/diff") {
            out = QJsonDocument(QJsonObject{{"head_sha", head}, {"files_truncated", false}, {"files", QJsonArray{}}}).toJson();
            return true;
        }
        if (r.method != "GET" || r.path != "/projects/" + mw.pid + "/pulls/portal/42/preview")
            return seeded(r, status, out);
        out = QJsonDocument(QJsonObject{{"repo", "portal"}, {"number", 42}, {"kind", "pull_request"}, {"title", "Fix the login form"}, {"state", "open"},
                  {"draft", false}, {"branch", "sb/fix-login"}, {"base", "main"}, {"head_sha", head}, {"description_html", html}, {"additions", 96}, {"deletions", 41},
                  {"changed_files", 5}, {"url", "https://example.invalid/portal/pull/42"}, {"commits", commits}, {"files", QJsonArray{}},
                  {"checks", QJsonObject{{"state", "failing"}, {"runs", runs}}}, {"reviews", QJsonArray{}}, {"threads", QJsonArray{}}, {"unresolved", 0},
                  {"related", QJsonArray{}}, {"agent", QJsonObject{{"thread_id", "h1"}, {"title", "Fix the login form"}, {"status", "idle"}, {"advisor", "none"}}},
                  {"gates", QJsonArray{QJsonObject{{"key", "checks"}, {"ok", false}, {"label", "Checks passing"}}, QJsonObject{{"key", "conflict"}, {"ok", true}, {"label", "No conflicts"}},
                                       QJsonObject{{"key", "changes"}, {"ok", true}, {"label", "No changes requested"}}}},
                  {"mergeable", false}, {"blocked", "Checks passing"}}).toJson();
        return true;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    mw.backend.selectThread("h1");
    QTRY_COMPARE(mw.backend.threadId(), QString("h1"));
    auto named = [&](const char *name) { return itemsNamed(w->contentItem(), name).value(0); };
    winDo(w, "win.inspect('pulls')");
    QTRY_VERIFY(named("pullRow") && named("pullRow")->isVisible());
    QVERIFY(settledOn(*w, named("pullRow")));
    QTest::mouseClick(w, Qt::LeftButton, {}, named("pullRow")->mapToScene(QPointF(60, 20)).toPoint());
    QTRY_VERIFY(named("pullDescription") && named("pullDescription")->isVisible());
    QQuickItem *desc = named("pullDescription"), *flick = named("pullOverview");
    QTRY_VERIFY_WITH_TIMEOUT(desc->height() > 500 && !desc->property("covered").toBool(), 20000);
    QVERIFY(settledOn(*w, desc));
    mw.shot(w, "pull-overview-top");
    stepPause();
    const QPointF at = desc->mapToScene(QPointF(desc->width() / 2, 0)) + QPointF(0, 200);
    const double end = flick->property("contentHeight").toDouble() - flick->height();
    QVERIFY(end > desc->height());
    auto y = [&] { return flick->property("contentY").toDouble(); };
    QPointingDevice pad("touchpad", 8589934596, QInputDevice::DeviceType::TouchPad, QPointingDevice::PointerType::Finger,
                        QInputDevice::Capability::Position | QInputDevice::Capability::Scroll | QInputDevice::Capability::PixelScroll,
                        10, 0, "Hyprland");
    qint64 stamp = 1000;
    double last = 0;
    QString back; // the first step that went up
    auto post = [&](QPointF at, Qt::ScrollPhase phase, QPoint px, QPoint angle) {
        QWheelEvent e(at, w->mapToGlobal(at), px, angle, Qt::NoButton, Qt::NoModifier, phase, false, phase == Qt::NoScrollPhase ? Qt::MouseEventNotSynthesized : Qt::MouseEventSynthesizedBySystem, &pad);
        e.setTimestamp(stamp += 8);
        QCoreApplication::sendEvent(w, &e);
    };
    auto notch = [&](QPointF at, int dir) { post(at, Qt::NoScrollPhase, {0, 15 * dir}, {0, 120 * dir}); };
    auto send = [&](Qt::ScrollPhase phase, QPoint px, QPoint angle) {
        post(at, phase, px, angle);
        QTest::qWait(8);
        if (y() < last - 0.5 && back.isEmpty())
            back = QString("%1 → %2").arg(last).arg(y());
        last = y();
    };
    Scrolling::TouchpadMomentum momentum;
    qApp->installEventFilter(&momentum);
    const auto unfilter = qScopeGuard([&] { qApp->removeEventFilter(&momentum); });
    if (touchpad) {
        for (int swipe = 0, more = 1; swipe < 12 && more >= 0; ++swipe) { // (one more at the end: it stays)
            more -= y() >= end;
            send(Qt::ScrollBegin, {}, {});
            for (int i = 0; i < 40; ++i)
                send(Qt::ScrollUpdate, {0, -14}, {0, -168});
            QVERIFY(QQmlExpression(qmlContext(flick), flick, "ScrollBar.vertical.active").evaluate().toBool());
            send(Qt::ScrollEnd, {}, {});
            while (momentum.gliding() && back.isEmpty()) {
                QTest::qWait(8);
                if (y() < last - 0.5)
                    back = QString("%1 → %2, gliding").arg(last).arg(y());
                last = y();
            }
        }
    } else {
        // 120 px a notch as in the chat, there when the event returns, and fast ones don't add up
        for (int i = 1; i <= 3; ++i) {
            notch(at, -1);
            QCOMPARE(y(), 120.0 * i);
        }
        QVERIFY(QQmlExpression(qmlContext(flick), flick, "ScrollBar.vertical.active").evaluate().toBool());
        QTest::qWait(100);
        QCOMPARE(y(), 360.0); // (nothing goes on after the last one)
        for (int i = 0; i < 80 && y() < end; ++i) {
            const double from = y();
            send(Qt::NoScrollPhase, {0, -15}, {0, -120});
            QCOMPARE(y(), qMin(from + 120, end));
        }
    }
    QVERIFY2(back.isEmpty(), qPrintable("the page went back up: " + back));
    QVERIFY(named("pullCheckLog")->property("atYEnd").toBool()); // (it came by under the pointer, at its end: it stays there)
    QTRY_VERIFY(!flick->property("moving").toBool());
    QCOMPARE(y(), end);
    QMetaObject::invokeMethod(w->findChild<QObject *>("pullDetail"), "load", Q_ARG(QVariant, true)); // (a poll leaves it there)
    QTRY_VERIFY(!w->findChild<QObject *>("pullDetail")->property("loading").toBool());
    QVERIFY(settledOn(*w, desc));
    QCOMPARE(y(), end);
    mw.shot(w, "pull-overview-end");
    stepPause();
    if (touchpad) { // and back to the top: the log by the way, then the page again
        for (int swipe = 0; swipe < 16 && y() > 0; ++swipe) {
            send(Qt::ScrollBegin, {}, {});
            for (int i = 0; i < 40; ++i)
                send(Qt::ScrollUpdate, {0, 14}, {0, 168});
            send(Qt::ScrollEnd, {}, {});
            QTRY_VERIFY(!momentum.gliding());
        }
        QCOMPARE(y(), 0.0);
        QVERIFY(named("pullCheckLog")->property("atYBeginning").toBool());
    } else { // up over the log: the same step, and the page stays
        QQuickItem *log = named("pullCheckLog");
        flick->setProperty("contentY", qMin(end, y() + log->mapToItem(flick, QPointF()).y()));
        QVERIFY(settledOn(*w, log));
        const double pageY = y(), logY = log->property("contentY").toDouble();
        QVERIFY(logY > 240);
        const QPointF over = log->mapToScene(QPointF(log->width() / 2, log->height() / 2));
        for (int i = 1; i <= 2; ++i) {
            notch(over, 1);
            QCOMPARE(log->property("contentY").toDouble(), logY - 120 * i);
        }
        QTest::qWait(100);
        QCOMPARE(log->property("contentY").toDouble(), logY - 240);
        QCOMPARE(y(), pageY);
    }
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The same swipe in an HTML artifact (WebEngine scrolls by the angle, never the pixels):
// the page moves as far as a native list, during the swipe and in the glide.
void SwitchboardTests::touchpadSwipeInWebView() {
    PreviewSandbox preview;
    QmlHarness h(400, 600);
    h.view.rootContext()->setContextProperty("preview", &preview);
    QVERIFY2(h.load("import QtQuick\nItem { property var result; property bool done\n"
                    " function js(code) { done = false; sv.runJavaScript(code, function(r) { result = r; done = true }) }\n"
                    " SandboxView { id: sv; objectName: \"sv\"; anchors.fill: parent } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *root = h.view.rootObject(), *sv = h.find("sv");
    auto js = [&](const QString &code) -> QVariant {
        QMetaObject::invokeMethod(root, "js", Q_ARG(QVariant, code));
        if (!QTest::qWaitFor([&] { return root->property("done").toBool(); }, 10000))
            return QVariant("(no answer)");
        return root->property("result");
    };
    sv->setProperty("source", QString("<!doctype html><style>body{margin:0;font:15px sans-serif}p{margin:0;height:30px}</style>"
                                      "<script>for(let i=0;i<600;i++)document.write('<p>Line '+i+'</p>');window.__ready=true</script>"));
    QTRY_VERIFY_WITH_TIMEOUT(js("window.__ready === true").toBool(), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool(), 5000);
    QPointingDevice pad("touchpad", 8589934595, QInputDevice::DeviceType::TouchPad, QPointingDevice::PointerType::Finger,
                        QInputDevice::Capability::Position | QInputDevice::Capability::Scroll | QInputDevice::Capability::PixelScroll,
                        10, 0, "Hyprland");
    qint64 stamp = 100;
    const QPointF at(200, 300);
    auto send = [&](Qt::ScrollPhase phase, QPoint px, QPoint angle, Qt::MouseEventSource src) {
        QWheelEvent e(at, h.view.mapToGlobal(at), px, angle, Qt::NoButton, Qt::NoModifier, phase, false, src, &pad);
        e.setTimestamp(stamp);
        QCoreApplication::sendEvent(&h.view, &e);
    };
    Scrolling::TouchpadMomentum momentum;
    qApp->installEventFilter(&momentum);
    send(Qt::ScrollBegin, {}, {}, Qt::MouseEventNotSynthesized);
    for (int i = 0; i < 12; ++i) {
        stamp += 8;
        QTest::qWait(8);
        send(Qt::ScrollUpdate, {0, -4}, {0, -48}, Qt::MouseEventSynthesizedBySystem);
    }
    QTest::qWait(300);
    const double during = js("window.scrollY").toDouble();
    stamp += 8;
    send(Qt::ScrollEnd, {}, {}, Qt::MouseEventSynthesizedBySystem);
    QTRY_VERIFY_WITH_TIMEOUT(!momentum.gliding(), 3000);
    QTest::qWait(500);
    const double after = js("window.scrollY").toDouble() - during;
    qApp->removeEventFilter(&momentum);
    qInfo("web view: %.0f px during + %.0f after", during, after);
    QVERIFY2(qAbs(during - 72) <= 8, qPrintable(QString("the swipe scrolled the page %1 px, not 72").arg(during)));
    QVERIFY2(after >= 150 && after <= 300, qPrintable(QString("the glide scrolled the page %1 px").arg(after)));
}

// A wheel step smaller than atBottom()'s 40 px margin, from the very end, must land: the
// report was "2–4 scrolls until it unlocks", and small steps (a high-resolution wheel, a
// trackpad whose events Qt does not synthesize) come in exactly this size.
// The bug (review M1): the handler pre-clears the pin, then writes contentY directly — a
// direct write never sets `moving`, so onContentYChanged's "scrolled up" branch could not
// run, and a step landing inside the margin fell into atBottom()'s re-pin: moved 0 px,
// stickToEnd snapped it back, the chat felt dead. The fix flags the handler's own write
// (wheelStep) so the up-branch clears the pin for steps of any size.
void SwitchboardTests::smallWheelStepAtEndLands() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    PreviewSandbox preview;
    Clipboard clipboard;
    Backend backend("http://127.0.0.1:1");
    backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"title", "One"}});
    QVariantList history;
    for (int i = 0; i < 40; ++i) {
        history << ev(2 * i + 1, "user_message", {{"text", QString("question %1").arg(i)}});
        history << ev(2 * i + 2, "assistant_text", {{"message_id", QString("m%1").arg(i)}, {"text", QString("answer %1\n\n").arg(i).repeated(3)}});
    }
    QQuickView view;
    view.engine()->addImageProvider("icon", new IconProvider);
    for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
             {"theme", &theme}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", &md}, {"preview", &preview}, {"clipboard", &clipboard}})
        view.rootContext()->setContextProperty(name, obj);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/ChatPane.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(900, 700);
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
    QQmlContext *ctx = qmlContext(view.rootObject());
    auto js = [&](const QString &code) { return QQmlExpression(ctx, view.rootObject(), code).evaluate(); };
    // Open the chat and let it settle at its end
    backend.selectThread("t1");
    backend.m_chat.load(history);
    backend.setHistoryLoading(false);
    for (int f = 0; f < 30; ++f) {
        QTest::qWait(16);
        (void)view.grabWindow();
    }
    const double y0 = list->property("contentY").toDouble();
    QVERIFY2(js("list.atEnd").toBool(), "the chat did not settle at its end");
    // One step of 24 px — well inside atBottom()'s 40 px margin from the very end.
    QElapsedTimer clock;
    clock.start();
    const QPointF mid(450, 300); // (over the transcript)
    QWheelEvent e(mid, view.mapToGlobal(mid), QPoint(), QPoint(0, 24),
                  Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    e.setTimestamp(100 + clock.elapsed()); // (a real timestamp; 0 is discarded)
    QCoreApplication::sendEvent(&view, &e); // (through the window: the handler must see it)
    double finalY = y0;
    for (int f = 0; f < 40; ++f) { // ~640 ms: a snap-back would have landed by now
        QTest::qWait(16);
        (void)view.grabWindow();
        finalY = list->property("contentY").toDouble();
    }
    // The FINAL position, not the furthest seen: the bug is the snap-back, and minSeen would
    // hide it (the step lands, then stickToEnd undoes it).
    QVERIFY2(y0 - finalY >= 20, qPrintable(QString("a 24 px step from the end was swallowed: %1 -> %2").arg(y0).arg(finalY)));
    QVERIFY2(!js("list.atEnd || list.latestPinned").toBool(), "the small step left the end still attached");
    // A row arriving afterwards must not snap the view back: contentHeight grows, and
    // stickToEnd()'s !atEnd guard holds while the user is away from the end.
    QVERIFY(backend.m_chat.apply(ev(1012, "assistant_text", {{"message_id", "m-late"}, {"text", "a late answer\n\n"}})));
    double y2 = finalY;
    for (int f = 0; f < 30; ++f) { // ~480 ms: the row's layout and any fixup land
        QTest::qWait(16);
        (void)view.grabWindow();
        y2 = list->property("contentY").toDouble();
    }
    QVERIFY2(y0 - y2 >= 20, qPrintable(QString("a row arriving after the step snapped the view back: %1 -> %2").arg(finalY).arg(y2)));
    QVERIFY2(!js("list.atEnd || list.latestPinned").toBool(), "the arriving row re-attached the view to the end");
    // A touchpad step as QtWayland sends it: the finger's 30 px as the pixel delta, and an
    // angle delta of pixels × 12. The view follows the finger, not twelve times it.
    for (Qt::ScrollPhase phase : {Qt::ScrollBegin, Qt::ScrollUpdate}) {
        const bool begin = phase == Qt::ScrollBegin;
        QWheelEvent pad(mid, view.mapToGlobal(mid), begin ? QPoint() : QPoint(0, 30), begin ? QPoint() : QPoint(0, 360),
                        Qt::NoButton, Qt::NoModifier, phase, false);
        pad.setTimestamp(100 + clock.elapsed());
        QCoreApplication::sendEvent(&view, &pad);
    }
    double y3 = y2;
    for (int f = 0; f < 20; ++f) {
        QTest::qWait(16);
        (void)view.grabWindow();
        y3 = list->property("contentY").toDouble();
    }
    QVERIFY2(y2 - y3 >= 20 && y2 - y3 <= 60,
             qPrintable(QString("a 30 px touchpad step scrolled %1 px").arg(y2 - y3)));
    // A mouse-wheel notch as Hyprland delivers it (captured live): from a device Qt calls
    // a TouchPad, with no phase, a 15 px pixel delta and the notch's 120 as its angle. The
    // handler must take it (a Mouse-only handler declined it and Flickable's animated
    // wheel ran instead) and scroll the notch — 120 px, at once — not the 15 px.
    QPointingDevice seat("touchpad", 8589934592, QInputDevice::DeviceType::TouchPad, QPointingDevice::PointerType::Finger,
                         QInputDevice::Capability::Position | QInputDevice::Capability::Scroll | QInputDevice::Capability::PixelScroll,
                         10, 0, "Hyprland");
    QWheelEvent notch(mid, view.mapToGlobal(mid), QPoint(0, 15), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized, &seat);
    notch.setTimestamp(100 + clock.elapsed());
    QCoreApplication::sendEvent(&view, &notch);
    const double y4 = list->property("contentY").toDouble(); // (at once: the handler writes contentY itself)
    QVERIFY2(y3 - y4 >= 100 && y3 - y4 <= 140,
             qPrintable(QString("a wheel notch from Hyprland's seat moved %1 px at once").arg(y3 - y4)));
}

// A memory file opens large over the window, over the Memory view (a dialog over a dialog):
// it scrolls (also with a wheel notch as Hyprland sends it, from a TouchPad-typed device),
// it edits and saves, Esc closes it; "New note" writes one there.
void SwitchboardTests::memoryOpensLargeAndScrolls() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    QString longNote = "# Testing notes\n\n";
    for (int i = 0; i < 120; ++i)
        longNote += QString("- fact %1: the flaky test needs the fixture reset before the run\n").arg(i);
    const QString memRoot = "/projects/" + mw.pid + "/memory";
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == memRoot) {
            out = R"(["work/2026-11.md","notes/testing.md","archive/2026.md","MEMORY.md","RULES.md","work/2026-12.md"])";
            return true;
        }
        if (r.method == "GET" && r.path == memRoot + "/RULES.md") {
            out = R"({"content":"# Rules\n\n- Never use emoji as icons (2026-11-01)\n"})";
            return true;
        }
        if (r.method == "GET" && r.path == memRoot + "/notes/testing.md") {
            out = QJsonDocument(QJsonObject{{"content", longNote}}).toJson(QJsonDocument::Compact);
            return true;
        }
        if (r.method == "PUT" && r.path.startsWith(memRoot + "/")) {
            out = "{}";
            return true;
        }
        return false;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    auto findText = [&](const QString &text) -> QQuickItem * {
        QQuickItem *found = nullptr;
        std::function<void(QQuickItem *)> go = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems()) {
                if (!found && c->isVisible() && c->inherits("QQuickText") && c->property("text").toString() == text)
                    found = c;
                go(c);
            }
        };
        go(w->contentItem()); // (the window's overlay, where popups show, is in there too)
        return found;
    };
    auto centre = [](QQuickItem *i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); };
    auto *popup = w->findChild<QObject *>("memoryViewerPopup");
    QVERIFY(popup);

    auto *popupBody = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(popupBody);
    auto *read = popup->findChild<QQuickItem *>("memoryRead");
    QVERIFY(read);
    QObject *flick = read->property("contentItem").value<QObject *>();
    QVERIFY(flick);
    // a text that wraps again as the view gets its width (here at the first layout; a resize
    // does it too): the read view follows its height (Qt's ScrollView kept the old one for good)
    QMetaObject::invokeMethod(popup, "openFile", Q_ARG(QVariant, "RULES.md"));
    popup->setProperty("content", "# Rules\n\n- Never use emoji as icons (2026-11-01)\n");
    QTRY_VERIFY(popup->property("opened").toBool());
    QTRY_VERIFY2(flick->property("contentHeight").toDouble() < 200, qPrintable(QString("a short file is %1 tall").arg(flick->property("contentHeight").toDouble())));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!popup->property("visible").toBool());

    winDo(w, "win.inspect('memory')"); // the Memory view
    QTRY_VERIFY(findText("notes/testing.md"));
    // the user's rules first, then the facts, notes, the work log (newest first), the archive
    const QStringList order{"RULES.md", "MEMORY.md", "notes/testing.md", "work/2026-12.md", "work/2026-11.md", "archive/2026.md"};
    for (int i = 1; i < order.size(); ++i)
        QVERIFY2(findText(order[i - 1])->mapToScene(QPointF()).y() < findText(order[i])->mapToScene(QPointF()).y(),
                 qPrintable(order[i - 1] + " isn't above " + order[i]));
    mw.shot(w, "memory-list");
    // the rules open like any file, and can't be deleted
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(findText("RULES.md")));
    QTRY_VERIFY(popup->property("content").toString().startsWith("# Rules"));
    QTRY_VERIFY(findText("Edit") || itemsNamed(w->contentItem(), "memoryEdit").value(0));
    QVERIFY2(!findText("Delete"), "RULES.md offers Delete");
    mw.shot(w, "memory-rules");
    QTest::keyClick(w, Qt::Key_Escape); // the file closes; the Memory view under it stays
    QTRY_VERIFY(!popup->property("visible").toBool());
    QCOMPARE(w->property("openView").toString(), QString("memory"));
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(findText("notes/testing.md")));
    QTRY_VERIFY(popup->property("opened").toBool());
    QTRY_VERIFY(popup->property("content").toString().startsWith("# Testing notes"));
    QTRY_VERIFY2(flick->property("contentHeight").toDouble() > read->height() + 500,
                 qPrintable(QString("the note doesn't overflow: %1 in %2").arg(flick->property("contentHeight").toDouble()).arg(read->height())));
    // the modal is large
    QVERIFY2(read->width() > 900, qPrintable(QString("read view is %1 wide").arg(read->width())));
    // a wheel notch as Hyprland delivers it scrolls the note
    QPointingDevice seat("touchpad", 8589934592, QInputDevice::DeviceType::TouchPad, QPointingDevice::PointerType::Finger,
                         QInputDevice::Capability::Position | QInputDevice::Capability::Scroll | QInputDevice::Capability::PixelScroll,
                         10, 0, "Hyprland");
    const QPointF mid = read->mapToScene(QPointF(read->width() / 2, read->height() / 2));
    QTest::mouseMove(w, mid.toPoint());
    QElapsedTimer clock;
    clock.start();
    for (int i = 0; i < 3; ++i) {
        QWheelEvent notch(mid, w->mapToGlobal(mid), QPoint(0, -15), QPoint(0, -120), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized, &seat);
        notch.setTimestamp(100 + clock.elapsed());
        QCoreApplication::sendEvent(w, &notch);
        QTest::qWait(120);
    }
    QTRY_VERIFY2(flick->property("contentY").toDouble() > 100,
                 qPrintable(QString("three notches down scrolled the note to %1").arg(flick->property("contentY").toDouble())));
    mw.shot(w, "memory-read");
    // edit and save
    QQuickItem *edit = itemsNamed(w->contentItem(), "memoryEdit").value(0);
    QVERIFY(edit);
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(edit));
    QTRY_VERIFY(popup->property("editing").toBool());
    QTest::keyClick(w, Qt::Key_End, Qt::ControlModifier);
    mw.type(w, "one more");
    QTest::keyClick(w, Qt::Key_S, Qt::ControlModifier);
    QTRY_VERIFY(!popup->property("editing").toBool());
    bool put = false;
    for (const auto &r : mw.host.log)
        if (r.method == "PUT" && r.path == memRoot + "/notes/testing.md" && r.body.value("content").toString().endsWith("one more"))
            put = true;
    QVERIFY2(put, "the edit wasn't saved to notes/testing.md");
    // Esc closes it
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!popup->property("visible").toBool());
    // "New note" opens it to write one
    QQuickItem *newNote = findText("New note");
    QVERIFY(newNote);
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(newNote));
    QTRY_VERIFY(popup->property("opened").toBool());
    QVERIFY(popup->property("editing").toBool());
    QVERIFY(popup->property("isNew").toBool());
    mw.shot(w, "memory-large");
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// A chat opened before shows at once from its copy, which the live stream kept current;
// only what's newer than the copy is asked for, and the copy keeps no tool output.
// The Latest pill hides at the bottom: scrolled to the bottom, it hides; scrolled away
// (atEnd cleared by the demote path), it shows again.
void SwitchboardTests::latestPillHidesAtBottom() {
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QmlHarness h(900, 700);
    QVariantList evs;
    for (int i = 1; i <= 60; ++i)
        evs << ev(i, "assistant_text", {{"message_id", "m" + QString::number(i)}, {"text", "Message " + QString::number(i) + ". " + QString(200, 'x')}});
    h.backend.m_chat.load(evs);
    h.backend.m_threadId = "t1";
    Markdown md(&h.theme);
    PreviewSandbox preview;
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    auto unload = qScopeGuard([&] { h.view.setSource(QUrl()); }); // (before `md` goes: the rows use it)
    h.view.setSource(QUrl("qrc:/ChatPane.qml")); QVERIFY(h.view.status() == QQuickView::Ready);
    h.view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&h.view));
    h.view.resize(900, 700);
    QQuickItem *list = nullptr;
    std::function<void(QQuickItem *)> find = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems()) {
            if (!list && c->inherits("QQuickListView") && c->property("cacheBuffer").toInt() > 0) list = c;
            find(c);
        }
    };
    find(h.view.contentItem());
    QVERIFY(list);
    auto pill = [&]() -> QQuickItem * {
        QQuickItem *out = nullptr;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems()) {
                if (c->inherits("QQuickText") && c->property("text").toString() == "Latest") {
                    QQuickItem *p = c;
                    while (p) {
                        if (p->inherits("QQuickRectangle") && p->property("opacity").isValid()) { out = p; break; }
                        p = p->parentItem();
                    }
                }
                walk(c);
            }
        };
        walk(h.view.contentItem());
        return out;
    };
    QTest::qWait(500);
    auto frame = [&] { QCoreApplication::processEvents(); (void)h.view.grabWindow(); };
    auto pillOpacity = [&] { return pill() ? pill()->property("opacity").toReal() : -1.0; };
    // over-scroll: clamps to the end; onContentYChanged promotes atEnd/latestPinned
    list->setProperty("contentY", 99999);
    frame(); QTest::qWait(600); frame();
    QVERIFY(pillOpacity() < 0.5);
    // scrolled away: the demote path clears atEnd/latestPinned and the pill shows
    list->setProperty("contentY", 0.0);
    list->setProperty("atEnd", false);
    list->setProperty("latestPinned", false);
    frame(); QTest::qWait(300); frame();
    QVERIFY(pillOpacity() > 0.5);
    // back at the bottom: pill hidden again
    list->setProperty("contentY", 99999);
    frame(); QTest::qWait(600); frame();
    QVERIFY(pillOpacity() < 0.5);
    h.shot("pill-bottom");
    list->setProperty("contentY", 0.0);
    list->setProperty("atEnd", false);
    list->setProperty("latestPinned", false);
    frame(); QTest::qWait(300); frame();
    h.shot("pill-top");
}
