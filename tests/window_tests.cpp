#include "switchboard_tests.h"

// The keyboard help (Ctrl+?, F1) fits the window: descriptions wrap inside the card, the card
// is no taller than the window, its list scrolls under a fixed title, and a click inside the
// card leaves it open while one outside closes it. Pictures with SB_SHOTS.
void SwitchboardTests::helpOverlayFitsWindow() {
    // (the tall one shows all of it: the video viewer's rows made it longer than 900, Operator's a row more)
    const QList<QSize> sizes{QSize(1200, 1160), QSize(720, 640), QSize(600, 420)};
    const QByteArray qml = "import QtQuick\nRectangle { color: Ui.bg\n"
                           "  HelpOverlay { objectName: \"help\"; Component.onCompleted: toggle() } }";
    // the pictures first, so they exist even when a check below fails
    if (!qEnvironmentVariableIsEmpty("SB_SHOTS"))
        for (const QSize sz : sizes) {
            QmlHarness h(sz.width(), sz.height());
            QVERIFY2(h.load(qml), qPrintable(h.warnings.join("\n")));
            QTRY_VERIFY(h.find("help")->property("opened").toBool());
            h.shot(QString("help-%1x%2").arg(sz.width()).arg(sz.height()));
        }
    for (const QSize sz : sizes) {
        const QString tag = QString("%1x%2").arg(sz.width()).arg(sz.height());
        QmlHarness h(sz.width(), sz.height());
        QVERIFY2(h.load(qml), qPrintable(h.warnings.join("\n")));
        QObject *help = h.find("help");
        QVERIFY(help);
        QTRY_VERIFY(help->property("opened").toBool());
        auto *card = help->property("contentItem").value<QQuickItem *>();
        QVERIFY2(card, qPrintable(tag));
        QQuickItem *list = itemsNamed(card, "helpGroup").value(0);
        while (list && !list->inherits("QQuickFlickable")) list = list->parentItem();
        QVERIFY2(list, qPrintable(tag));

        // the card lies inside the window
        const QRectF c = card->mapRectToScene(QRectF(0, 0, card->width(), card->height()));
        QVERIFY2(c.left() >= 0 && c.top() >= 0 && c.right() <= sz.width() && c.bottom() <= sz.height(),
                 qPrintable(tag + QString(": card %1,%2 %3x%4").arg(c.x()).arg(c.y()).arg(c.width()).arg(c.height())));
        QVERIFY2(card->width() <= 960, qPrintable(tag));
        QCOMPARE(itemsNamed(card, "helpGroup").size(), 4); // Chat, Viewer, Video, Navigate

        // every description wraps within its own width and stays inside the card's padding
        const auto descs = itemsNamed(card, "helpDesc");
        QCOMPARE(descs.size(), 26); // (every row of the model)
        for (QQuickItem *d : descs) {
            const QString t = d->property("text").toString();
            QVERIFY2(d->property("contentWidth").toReal() <= d->width() + 0.5,
                     qPrintable(tag + ": not wrapped: " + t));
            const QRectF r = d->mapRectToItem(card, QRectF(0, 0, d->width(), d->height()));
            QVERIFY2(r.left() >= 20 - 0.5 && r.right() <= card->width() - 20 + 0.5,
                     qPrintable(tag + QString(": outside the card (%1..%2 of %3): ").arg(r.left()).arg(r.right()).arg(card->width()) + t));
        }

        // the list scrolls when the window is short; the wheel moves it
        const qreal contentH = list->property("contentHeight").toReal();
        if (sz.height() <= 640) {
            QVERIFY2(contentH > list->height(), qPrintable(tag + ": expected the list to scroll"));
            const QPointF mid = list->mapToScene(QPointF(list->width() / 2, list->height() / 2));
            QWheelEvent wheel(mid, h.view.mapToGlobal(mid), QPoint(), QPoint(0, -240), Qt::NoButton,
                              Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(&h.view, &wheel);
            QTRY_VERIFY2(list->property("contentY").toReal() > 0, qPrintable(tag + ": the wheel didn't scroll"));
            h.shot("help-" + tag + "-scrolled");
        } else {
            QVERIFY2(contentH <= list->height() + 0.5, qPrintable(tag + ": expected everything to show"));
        }

        // a click inside the card (on the list, and on the title) leaves it open
        QTest::mouseClick(&h.view, Qt::LeftButton, {}, list->mapToScene(QPointF(list->width() / 2, 10)).toPoint());
        QTest::mouseClick(&h.view, Qt::LeftButton, {}, card->mapToScene(QPointF(card->width() / 2, 20)).toPoint());
        QTest::qWait(400);
        QVERIFY2(help->property("opened").toBool(), qPrintable(tag + ": a click inside the card closed the help"));
        // one outside closes it
        QTest::mouseClick(&h.view, Qt::LeftButton, {}, QPoint(5, 5));
        QTRY_VERIFY(!help->property("visible").toBool());
        QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    }
}

// The window's keys (Ui.keys, switchboard-core: docs/site/guide/keyboard.md): Ctrl+E goes to
// any project's coordinator or an agent at work (a collapsed project's too), filtered as
// typed; Ctrl+P runs the open project's and chat's actions; Ctrl+D/O/A/M/, open the pages
// and Settings; Ctrl+? and F1 the cheat sheet. The keys the app had before do nothing.
void SwitchboardTests::windowShortcutsAndPalettes() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    auto chat = [&](const char *id, const char *project, const char *parent, const char *kind, const char *title, const char *status) {
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", project}, {"parent_id", parent}, {"kind", kind}, {"role", "coder"},
                                           {"title", title}, {"status", status}, {"created", 1}, {"branch", "sb/x"}});
    };
    chat("h1", "pj_window", "main", "sub", "Fix the login form", "running");
    chat("h3", "pj_window", "h1", "sub", "Check the edge cases", "running");
    chat("w_main", "pj_two", "", "orchestrator", "Website chat", "idle");
    chat("w1", "pj_two", "w_main", "sub", "Hero image", "running");
    chat("w2", "pj_two", "w_main", "sub", "Old copy pass", "idle"); // (idle: not listed)
    b.m_expanded.remove("pj_two"); // (closed in the sidebar: still in the switcher)
    b.m_server.insert("operator", true);
    b.rebuildTree();
    mw.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) { // (a project the switcher opens)
        const QString path = r.path.section('?', 0, 0);
        if (r.method != "GET" || !path.startsWith("/projects/") || path.count('/') != 2)
            return false;
        const QString id = path.mid(10);
        out = QJsonDocument(QJsonObject{{"project", QJsonObject{{"id", id}, {"name", id == "pj_two" ? "Website" : "Demo"}}}}).toJson();
        return true;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    auto *switcher = w->findChild<QObject *>("chatSwitcher");
    auto *actions = w->findChild<QObject *>("projectActions");
    QVERIFY(switcher && actions);
    auto shown = [](QObject *p) { return p->property("visible").toBool(); };
    auto rowTexts = [&](const char *name) {
        QStringList out;
        for (QQuickItem *r : rowsNamed(w->contentItem(), name))
            out << QTextDocumentFragment::fromHtml(r->property("text").toString()).toPlainText();
        return out;
    };
    QObject *composer = qvariant_cast<QObject *>(w->findChild<QObject *>("chatPane") ? w->findChild<QObject *>("chatPane")->property("composer") : QVariant());
    QTRY_VERIFY(!composer || composer->property("activeFocus").toBool());

    // ---- Ctrl+E, from the composer ----
    QTest::keyClick(w, Qt::Key_E, Qt::ControlModifier);
    QTRY_VERIFY(shown(switcher) && switcher->property("opened").toBool());
    QTRY_COMPARE(rowTexts("switcherTitle"), (QStringList{"Coordinator", "Fix the login form", "Check the edge cases", "Coordinator", "Hero image"}));
    QCOMPARE(rowTexts("switcherProject"), (QStringList{"Demo", "Website"}));
    QVERIFY(textsIn(w->contentItem()).contains("2 coordinators · 3 agents at work"));
    mw.shot(w, "switcher");
    // the row after the open chat (the coordinator) is selected; arrows move, Enter opens
    QCOMPARE(switcher->property("current").toMap().value("threadId").toString(), QString("h1"));
    QTest::keyClick(w, Qt::Key_Down);
    QTest::keyClick(w, Qt::Key_Down);
    QTest::keyClick(w, Qt::Key_Down);
    QTest::keyClick(w, Qt::Key_Up);
    QCOMPARE(switcher->property("current").toMap().value("threadId").toString(), QString("w_main"));
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_COMPARE(b.threadId(), QString("w_main"));
    QTRY_VERIFY(!shown(switcher));
    b.selectThread("main");
    QTRY_COMPARE(b.projectId(), mw.pid);
    // the filter: a project's name keeps its whole project; a title, its row
    QTest::keyClick(w, Qt::Key_E, Qt::ControlModifier);
    for (const char c : {'w', 'e', 'b', 's'}) // (typed at once, while it fades in: none lost)
        QTest::keyClick(w, c);
    QTRY_VERIFY(switcher->property("opened").toBool());
    QTRY_COMPARE(rowTexts("switcherTitle"), (QStringList{"Coordinator", "Hero image"}));
    QVERIFY(textsIn(w->contentItem()).contains("2 of 5 match"));
    for (int i = 0; i < 4; ++i)
        QTest::keyClick(w, Qt::Key_Backspace);
    mw.type(w, "edge");
    QTRY_COMPARE(rowTexts("switcherTitle"), QStringList{"Check the edge cases"});
    mw.shot(w, "switcher-filtered");
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_COMPARE(b.threadId(), QString("h3"));
    // nothing matches
    QTest::keyClick(w, Qt::Key_E, Qt::ControlModifier);
    QTRY_VERIFY(switcher->property("opened").toBool());
    mw.type(w, "zzz");
    QTRY_VERIFY(rowsNamed(w->contentItem(), "switcherRow").isEmpty());
    QQuickItem *empty = rowsNamed(w->contentItem(), "paletteEmpty").value(0);
    QVERIFY(empty && textsIn(empty).contains("No coordinator or agent matches"));
    mw.shot(w, "switcher-empty");
    QTest::keyClick(w, Qt::Key_Return); // (nothing to open)
    QCOMPARE(b.threadId(), QString("h3"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!shown(switcher));

    // ---- Ctrl+P: the actions, through the filter ----
    b.selectThread("main");
    QTRY_COMPARE(b.threadId(), QString("main"));
    QTest::keyClick(w, Qt::Key_P, Qt::ControlModifier);
    QTRY_VERIFY(actions->property("opened").toBool());
    QStringList labels = rowTexts("actionLabel");
    for (const char *l : {"Pull requests", "Artifacts", "Memory", "Skills", "Connected tools", "Project settings…", "Ask coordinator", "Switch model…", "Ask Operator about this chat"})
        QVERIFY2(labels.contains(l), l);
    QVERIFY(!labels.contains("Stop"));    // (nothing runs)
    QVERIFY(textsIn(w->contentItem()).contains("Demo"));
    mw.shot(w, "actions");
    // Ctrl+E over it: one closes, the other opens
    QTest::keyClick(w, Qt::Key_E, Qt::ControlModifier);
    QTRY_VERIFY(switcher->property("opened").toBool());
    QTRY_VERIFY(!shown(actions));
    QTest::keyClick(w, Qt::Key_P, Qt::ControlModifier);
    QTRY_VERIFY(actions->property("opened").toBool());
    QTRY_VERIFY(!shown(switcher));
    mw.type(w, "memo");
    QTRY_COMPARE(rowTexts("actionLabel"), QStringList{"Memory"});
    QTest::keyClick(w, Qt::Key_Return);
    QObject *memory = w->findChild<QObject *>("memoryDialog");
    QTRY_VERIFY(memory->property("opened").toBool());
    // a page's key does nothing while a view is over the window
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QTest::qWait(100);
    QCOMPARE(w->property("view").toString(), QString("chat"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!memory->property("visible").toBool());
    // from the Dashboard: the view opens over the chat
    w->setProperty("view", "dashboard");
    QTest::keyClick(w, Qt::Key_P, Qt::ControlModifier);
    QTRY_VERIFY(actions->property("opened").toBool());
    mw.type(w, "pull");
    QTest::keyClick(w, Qt::Key_Return);
    QObject *pulls = w->findChild<QObject *>("pullsDialog");
    QTRY_VERIFY(pulls->property("opened").toBool());
    QCOMPARE(w->property("view").toString(), QString("chat"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!pulls->property("visible").toBool());
    // an agent at work: Stop
    b.selectThread("h1");
    QTRY_COMPARE(b.threadId(), QString("h1"));
    QTest::keyClick(w, Qt::Key_P, Qt::ControlModifier);
    QTRY_VERIFY(actions->property("opened").toBool());
    QTRY_VERIFY2((labels = rowTexts("actionLabel")).contains("Stop"), qPrintable(labels.join(",") + " " + b.thread().value("status").toString()));
    mw.shot(w, "actions-agent");
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!shown(actions));

    // ---- the pages and Settings ----
    QTRY_VERIFY(!composer || composer->property("activeFocus").toBool());
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QTRY_COMPARE(w->property("view").toString(), QString("dashboard"));
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QTRY_COMPARE(w->property("view").toString(), QString("chat"));
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    QTRY_COMPARE(w->property("view").toString(), QString("operator"));
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    QTRY_COMPARE(w->property("view").toString(), QString("chat"));
    QObject *settings = w->findChild<QObject *>("settings");
    QTest::keyClick(w, Qt::Key_Comma, Qt::ControlModifier);
    QTRY_VERIFY(settings->property("opened").toBool());
    QTRY_COMPARE(w->property("over").toString(), QString("settings"));
    QCOMPARE(settings->property("tab").toInt(), 0);
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!settings->property("visible").toBool());
    QCOMPARE(w->property("over").toString(), QString("")); // (back to the chat, not a forced Dashboard)
    QTest::keyClick(w, Qt::Key_M, Qt::ControlModifier);
    QTRY_VERIFY(settings->property("opened").toBool());
    QCOMPARE(settings->property("tab").toInt(), 4); // Machines
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!settings->property("visible").toBool());
    // Ctrl+A: select all in the composer; Automations from outside a text field
    QObject *automations = w->findChild<QObject *>("automations");
    if (composer) {
        composer->setProperty("text", "draft text");
        QTRY_VERIFY(composer->property("activeFocus").toBool());
        QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier);
        QTest::qWait(100);
        QCOMPARE(composer->property("selectedText").toString(), QString("draft text"));
        QVERIFY(!automations->property("visible").toBool());
        composer->setProperty("text", "");
    }
    w->setProperty("view", "dashboard");
    QTRY_VERIFY(!composer || !composer->property("activeFocus").toBool());
    w->contentItem()->forceActiveFocus();
    QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier);
    QTRY_VERIFY(automations->property("opened").toBool());
    // (again, in its search field: select all there; outside a field, closed)
    QQuickItem *field = w->activeFocusItem();
    if (field && field->inherits("QQuickTextInput")) {
        QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier);
        QTest::qWait(100);
        QVERIFY(automations->property("opened").toBool());
    }
    // (a page, not a modal: no corner X — focus the page itself, outside any field)
    if (QQuickItem *focused = w->activeFocusItem()) focused->setFocus(false);
    qobject_cast<QQuickItem *>(automations)->forceActiveFocus();
    QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier);
    QTRY_VERIFY(!automations->property("visible").toBool());
    QCOMPARE(w->property("over").toString(), QString("")); // (Esc/Ctrl+A returns to the view underneath)
    // Ctrl+D from Automations: it closes, the Dashboard shows
    QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier);
    QTRY_VERIFY(automations->property("opened").toBool());
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
    QTRY_VERIFY(!automations->property("visible").toBool());
    QCOMPARE(w->property("view").toString(), QString("dashboard"));
    w->setProperty("view", "chat");
    QTRY_VERIFY(!w->property("popupShown").toBool());

    // ---- the cheat sheet: Ctrl+? and F1 ----
    // (Ctrl+Shift+/ on a US layout: the platform's key mapper offers it as Ctrl+?; the
    //  offscreen one here doesn't, so the test sends what it offers)
    QObject *help = w->findChild<QObject *>("help");
    QVERIFY(help);
    auto helpShown = [&] { return help->property("opened").toBool(); };
    auto helpGone = [&] { return !help->property("visible").toBool(); };
    QTest::keyClick(w, Qt::Key_Question, Qt::ControlModifier);
    QTRY_VERIFY(helpShown());
    const QString sheet = textsIn(help->property("contentItem").value<QQuickItem *>());
    for (const char *t : {"Go to a coordinator or agent", "The project's and the chat's actions", "Dashboard: an overview across projects", "Machines (the server's owner)", "This help"})
        QVERIFY2(sheet.contains(t), t);
    for (const char *old : {"Ctrl+K", "Ctrl+Shift+D", "Ctrl+I", "Ctrl+N", "Ctrl+Shift+B"})
        QVERIFY2(!sheet.split('\n').contains(old), old);
    mw.shot(w, "help");
    QTest::keyClick(w, Qt::Key_Question, Qt::ControlModifier);
    QTRY_VERIFY(helpGone());
    QTest::keyClick(w, Qt::Key_F1);
    QTRY_VERIFY(helpShown());
    QTest::keyClick(w, Qt::Key_F1);
    QTRY_VERIFY(helpGone());

    // ---- the old keys do nothing ----
    const QString was = b.threadId();
    for (auto [key, mods] : std::initializer_list<std::pair<Qt::Key, Qt::KeyboardModifiers>>{
             {Qt::Key_K, Qt::ControlModifier}, {Qt::Key_N, Qt::ControlModifier}, {Qt::Key_I, Qt::ControlModifier},
             {Qt::Key_Up, Qt::ControlModifier}, {Qt::Key_Down, Qt::ControlModifier}, {Qt::Key_Slash, Qt::ControlModifier},
             {Qt::Key_D, Qt::ControlModifier | Qt::ShiftModifier}, {Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier},
             {Qt::Key_A, Qt::ControlModifier | Qt::ShiftModifier}, {Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier},
             {Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier}, {Qt::Key_H, Qt::ControlModifier | Qt::ShiftModifier},
             {Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier}, {Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier},
             {Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier}, {Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier},
             {Qt::Key_B, Qt::ControlModifier | Qt::ShiftModifier}, {Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier}}) {
        QTest::keyClick(w, key, mods);
        QTest::qWait(60);
        QVERIFY2(!w->property("popupShown").toBool() && helpGone() && w->property("view").toString() == "chat" && b.threadId() == was,
                 qPrintable(QKeySequence(int(key) | int(mods)).toString()));
    }
    QVERIFY(w->property("sidebarOpen").toBool());

    // ---- a device that isn't the owner's: Ctrl+M and Ctrl+O do nothing ----
    DeviceToken::Record device;
    device.token = "sbd_dev";
    device.scope = "device";
    b.m_device = device;
    emit b.securityChanged();
    emit b.serverChanged();
    QTRY_VERIFY(!b.ownerSurface());
    QTest::keyClick(w, Qt::Key_M, Qt::ControlModifier);
    QTest::keyClick(w, Qt::Key_O, Qt::ControlModifier);
    QTest::qWait(100);
    QVERIFY(!settings->property("visible").toBool());
    QCOMPARE(w->property("view").toString(), QString("chat"));
    b.m_device = DeviceToken::Record{};
    emit b.securityChanged();
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The window shows the app's icon (AppIcon) as its mark: in the sidebar, on the empty window
// that asks for a first model, and on a coordinator's chat before its first message.
void SwitchboardTests::windowMarksAreTheAppIcon() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    Backend &b = mw.backend;
    b.m_connected = true; // no model yet
    auto marks = [](QQuickWindow *w) {
        int n = 0;
        for (QQuickItem *i : itemsNamed(w->contentItem(), ""))
            if (i->inherits("QQuickImage") && i->property("source").toUrl() == QUrl("qrc:/switchboard.svg") && i->isVisible()) {
                if (i->property("status").toInt() != 1) // Image.Ready
                    return -1;
                ++n;
            }
        return n;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    QTRY_COMPARE(w->property("needsProvider").toBool(), true);
    QTRY_COMPARE(marks(w), 2); // the sidebar's and the empty window's
    mw.shot(w, "first-model");

    // a project whose coordinator hasn't been written to: its empty chat shows the icon too
    b.m_providers = {QVariantMap{{"id", "pv"}, {"name", "Local"}}};
    b.m_projects = {QVariantMap{{"id", mw.pid}, {"name", "Demo"}}};
    b.m_projectId = mw.pid;
    b.m_project = b.m_projects.first().toMap();
    b.m_threads.insert("main", QVariantMap{{"id", "main"}, {"project_id", mw.pid}, {"parent_id", ""}, {"kind", "orchestrator"},
                                           {"title", "Main chat"}, {"status", "idle"}, {"created", 1}});
    b.rebuildTree();
    b.m_threadId = "main";
    emit b.modelsChanged();
    emit b.projectsChanged();
    emit b.projectChanged();
    emit b.threadsChanged();
    emit b.threadSelected();
    emit b.threadChanged();
    QTRY_COMPARE(w->property("needsProvider").toBool(), false);
    QTRY_COMPARE(w->property("needsProject").toBool(), false);
    QTRY_COMPARE(marks(w), 2); // the sidebar's and the empty coordinator chat's
    mw.shot(w, "empty-coordinator");
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The window (Main.qml): the sidebar hides and comes back (its buttons), the side
// panel's edge drags to resize it within limits (a double click: the default), and both stay
// as the user left them for the next start. With SB_SHOTS set, pictures of each state.
void SwitchboardTests::windowSidebarHides() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &backend = mw.backend;
    QStringList &warnings = mw.warnings;
    auto open = [&](std::unique_ptr<QQmlApplicationEngine> &engine) { return mw.open(engine); };
    auto item = [](QQuickWindow *w, const char *name) { return w->findChild<QQuickItem *>(name); };
    auto centre = [](QQuickItem *i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); };
    auto shot = [&](QQuickWindow *w, const QString &name) { mw.shot(w, name); };
    auto pref = [](const char *key) { return QSettings().value(QString("ui/layout/") + key); };
    (void)backend;

    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = open(engine);
    QVERIFY2(w, qPrintable(warnings.join("\n")));
    QQuickItem *slot = item(w, "sidebarSlot");
    QQuickItem *hide = item(w, "hideSidebar"), *show = item(w, "showSidebar");
    QVERIFY(slot && hide && show);
    QTRY_COMPARE(slot->width(), 264.0); // shown by default
    QVERIFY(hide->isVisible());
    QVERIFY(!show->isVisible());
    shot(w, "sidebar-shown");

    // ---- the sidebar ----
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(hide));
    QTRY_VERIFY(!slot->isVisible());
    QTRY_VERIFY(!slot->isVisible());
    QVERIFY(show->isVisible());
    QCOMPARE(pref("sidebarOpen").toString(), QString("false"));
    shot(w, "sidebar-hidden");
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(show)); // the way back
    QTRY_COMPARE(slot->width(), 264.0);
    QVERIFY(!show->isVisible());
    winDo(w, "win.toggleSidebar()");
    QTRY_VERIFY(!slot->isVisible());
    winDo(w, "win.toggleSidebar()");
    QTRY_COMPARE(slot->width(), 264.0);
    QCOMPARE(pref("sidebarOpen").toString(), QString("true"));

    // ---- no side panel: Ctrl+B is free (the dock's views open over the window) ----
    QVERIFY(!item(w, "inspector"));
    QTest::keyClick(w, Qt::Key_B, Qt::ControlModifier);
    QTest::qWait(100);
    QCOMPARE(w->property("openView").toString(), QString());
    QTRY_COMPARE(slot->width(), 264.0);

    // ---- the next start: as the user left them ----
    winDo(w, "win.toggleSidebar()");
    QTRY_VERIFY(!slot->isVisible());
    engine.reset();
    w = open(engine);
    QVERIFY(w);
    slot = item(w, "sidebarSlot");
    QVERIFY(!slot->isVisible());
    QVERIFY(item(w, "showSidebar")->isVisible());
    shot(w, "reopened");
    engine.reset();

    (void)warnings;
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Views stacked over views (the review of the side panel's removal): a click on the
// browser over the Artifacts view reaches only the browser; an unsaved edit holds the
// artifact against the browser too; a click whose answer comes after the view hid
// doesn't bring it back; opening a chat from Pull requests closes that view.
void SwitchboardTests::dockViewsStackSafely() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    QStringList asked; // the artifacts opened and the deletes sent
    QVariantList list;
    QByteArray listJson = "[";
    for (int i = 0; i < 12; ++i) {
        const QString id = QString("ar_%1").arg(i, 10, 10, QChar('0'));
        list << QVariantMap{{"id", id}, {"title", QString("Plan %1").arg(i)}, {"kind", "plan"}, {"version", 1}, {"latest", 1}, {"updated", 100 - i}};
        listJson += (i ? "," : "") + QString(R"({"id":"%1","title":"Plan %2","kind":"plan","version":1,"updated":%3})").arg(id).arg(i).arg(100 - i).toUtf8();
    }
    listJson += "]";
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path.startsWith("/artifacts/ar_")) {
            const QString id = r.path.mid(11, 13);
            asked << id;
            out = QString(R"({"id":"%1","title":"Plan","kind":"plan","version":1,"latest":1,"author":"user","content":"Plan body"})").arg(id).toUtf8();
            return true;
        }
        if (r.method == "POST" && r.path.endsWith("/artifacts/delete")) { asked << "delete"; out = "{}"; return true; }
        if (r.method == "GET" && r.path.contains("/artifacts")) { out = listJson; return true; }
        return false;
    };
    mw.backend.m_artifacts = list;
    QSignalSpy toasts(&mw.backend, &Backend::toast);
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    auto named = [&](const QString &name) { return itemsNamed(w->contentItem(), name); };
    auto sceneRect = [](QQuickItem *i) { return QRectF(i->mapToScene(QPointF(0, 0)), QSizeF(i->width(), i->height())); };
    auto *viewer = w->findChild<QObject *>("artifactViewer");
    auto *browser = w->findChild<QObject *>("artifactsBrowser");
    QVERIFY(viewer && browser);

    // 1. the browser over the Artifacts view: a row's click opens that row only
    winDo(w, "win.inspect('artifacts')");
    QTRY_VERIFY(viewer->property("opened").toBool());
    QTRY_COMPARE(named("artifactRow").size(), 12);
    winDo(w, "artifactsBrowser.opened ? artifactsBrowser.close() : artifactsBrowser.open()");
    QTRY_VERIFY(browser->property("opened").toBool());
    QTRY_VERIFY(named("artifactBrowserRow").size() >= 4);
    QTest::qWait(300);
    QPoint at;
    QString want;
    for (QQuickItem *b : named("artifactBrowserRow")) {
        if (b->property("index").toInt() > 3) continue; // (rows surely in the list's view)
        for (QQuickItem *v : named("artifactRow")) {
            if (!v->isVisible() || v->property("modelData").toMap().value("id") == b->property("aid")) continue;
            const QRectF both = sceneRect(b).intersected(sceneRect(v));
            if (both.width() > 8 && both.height() > 8) { at = both.center().toPoint(); want = b->property("aid").toString(); break; }
        }
        if (!want.isEmpty()) break;
    }
    QVERIFY2(!want.isEmpty(), "no browser row lies over another of the view's rows");
    QTest::mouseClick(w, Qt::LeftButton, {}, at);
    QTRY_COMPARE(mw.backend.artifact().value("id").toString(), want);
    QTest::qWait(300);
    QCOMPARE(asked, QStringList{want}); // (the view's row under it wasn't opened too)
    QCOMPARE(mw.backend.artifact().value("id").toString(), want);
    QVERIFY(viewer->property("opened").toBool());

    // 2. an unsaved edit: the browser neither swaps nor deletes the artifact
    auto *big = viewer->property("panel").value<QObject *>();
    QVERIFY(big);
    big->setProperty("editing", true);
    QVERIFY(browser->property("holdArtifact").toBool());
    winDo(w, "artifactsBrowser.opened ? artifactsBrowser.close() : artifactsBrowser.open()");
    QTRY_VERIFY(browser->property("opened").toBool());
    QTest::qWait(300);
    QQuickItem *other = nullptr;
    for (QQuickItem *b : named("artifactBrowserRow"))
        if (b->property("index").toInt() <= 3 && b->property("aid").toString() != want) { other = b; break; }
    QVERIFY(other);
    const QString otherId = other->property("aid").toString(); // (the row goes with the browser)
    // exactly one row is lit: none on opening (the row clicked last time isn't), the one
    // under the pointer, then the keys' row after Down (not the hovered one too), then
    // the hovered one again once the pointer moves; it stays lit while the pointer rests
    {
        // (the keys' row exists only once the list has a current row)
        auto litRows = [&] {
            QQuickItem *keyRow = named("artifactBrowserKeyRow").value(0);
            QStringList out;
            for (QQuickItem *f : named("artifactBrowserRowFill"))
                if (f->isVisible() && f->property("color").value<QColor>().alphaF() > 0.05)
                    out << f->parentItem()->property("aid").toString();
            if (keyRow && keyRow->isVisible()) out << "keys";
            return out;
        };
        // (the pointer still rests where step 1 clicked: take it off the rows first)
        QTest::mouseMove(w, sceneRect(named("artifactsClose").value(0)).center().toPoint());
        QTRY_COMPARE(litRows(), QStringList{}); // (not the row clicked last time either)
        const QPoint mid = sceneRect(other).center().toPoint();
        QTest::mouseMove(w, mid - QPoint(0, 6));
        QTest::mouseMove(w, mid);
        QTRY_COMPARE(litRows(), QStringList{otherId});
        QTest::qWait(400);
        QCOMPARE(litRows(), QStringList{otherId});
        QTest::keyClick(w, Qt::Key_Down);
        QTRY_COMPARE(litRows(), QStringList{"keys"});
        QTest::qWait(300); // (the scene re-sends the resting pointer's hover: the keys keep it)
        QCOMPARE(litRows(), QStringList{"keys"});
        QTest::mouseMove(w, mid + QPoint(0, 4));
        QTRY_COMPARE(litRows(), QStringList{otherId});
    }
    toasts.clear();
    QTest::mouseClick(w, Qt::LeftButton, {}, sceneRect(other).center().toPoint());
    QTRY_VERIFY(!toasts.isEmpty());
    QCOMPARE(toasts.last().value(0).toString(), QString("Save or cancel the edit (or send the comment) first."));
    QMetaObject::invokeMethod(browser, "remove", Q_ARG(QVariant, QVariantList{want}));
    QTest::qWait(300);
    QCOMPARE(asked, QStringList{want}); // (nothing opened, nothing deleted)
    QCOMPARE(mw.backend.artifact().value("id").toString(), want);
    QVERIFY(big->property("editing").toBool());
    big->setProperty("editing", false);
    QMetaObject::invokeMethod(browser, "close");
    QTRY_VERIFY(!browser->property("visible").toBool());

    // 3. a click still on its way when the view hides: it stays hidden
    QMetaObject::invokeMethod(&mw.backend, "openArtifact", Q_ARG(QString, otherId), Q_ARG(int, 0), Q_ARG(bool, false), Q_ARG(bool, true));
    QMetaObject::invokeMethod(viewer, "close");
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QTest::qWait(500);
    QVERIFY(!viewer->property("visible").toBool());
    QVERIFY(!mw.backend.artifact().contains("id"));
    // (and a click after that opens as before)
    QMetaObject::invokeMethod(&mw.backend, "openArtifact", Q_ARG(QString, want), Q_ARG(int, 0), Q_ARG(bool, false), Q_ARG(bool, true));
    QTRY_VERIFY(viewer->property("opened").toBool());
    QMetaObject::invokeMethod(viewer, "close");
    QTRY_VERIFY(!viewer->property("visible").toBool());

    // 4. Pull requests: opening a chat from it closes the view
    winDo(w, "win.inspect('pulls')");
    QTRY_COMPARE(w->property("openView").toString(), QString("pulls"));
    const auto panels = named("pullsPanel");
    QVERIFY(!panels.isEmpty());
    QObject *panel = panels.first();
    QMetaObject::invokeMethod(panel, "chatOpened");
    QTRY_COMPARE(w->property("openView").toString(), QString());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Settings and Automations as main-area pages (win.over over win.view): deep links land
// on the page, Esc returns to the view underneath, and an Automations draft holds the
// page against every leave path until Esc twice.
void SwitchboardTests::settingsAndAutomationsArePages() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_server.insert("operator", true);
    const auto mk = [](const char *id, const char *name) {
        return QVariantMap{{"id", id}, {"project_id", "pj_window"}, {"name", name}, {"cron", "0 9 * * 1-5"},
                           {"once_at", 0}, {"tz", "Europe/Berlin"}, {"enabled", true}, {"task", "Do the thing"},
                           {"model", ""}, {"next", QVariantList{QVariant::fromValue<qint64>(1765000000000)}}};
    };
    b.m_automations = {mk("au_1", "Nightly dependency check"), mk("au_2", "Monday changelog")};
    emit b.automationsChanged();
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    QObject *settings = w->findChild<QObject *>("settings");
    QObject *automations = w->findChild<QObject *>("automations");
    QVERIFY(settings && automations);

    // ---- Settings: a page in the main area, deep-linked, Esc returns underneath ----
    w->setProperty("view", "dashboard");
    QTRY_COMPARE(w->property("view").toString(), QString("dashboard"));
    QVERIFY(b.openDeepLink("switchboard:settings/usage"));
    QTRY_COMPARE(w->property("over").toString(), QString("settings"));
    QCOMPARE(settings->property("tab").toInt(), 2);
    QCOMPARE(w->property("view").toString(), QString("dashboard")); // (the view underneath did not move)
    QVERIFY(!w->property("popupShown").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_COMPARE(w->property("over").toString(), QString(""));
    QCOMPARE(w->property("view").toString(), QString("dashboard"));
    // from Operator, Ctrl+, goes to Models and Esc brings Operator back
    w->setProperty("view", "operator");
    QTest::keyClick(w, Qt::Key_Comma, Qt::ControlModifier);
    QTRY_COMPARE(w->property("over").toString(), QString("settings"));
    QCOMPARE(settings->property("tab").toInt(), 0);
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_COMPARE(w->property("over").toString(), QString(""));
    QCOMPARE(w->property("view").toString(), QString("operator"));
    // an unknown deep link opens nothing
    QVERIFY(!b.openDeepLink("switchboard:settings/nope"));
    QCOMPARE(w->property("over").toString(), QString(""));

    // ---- Automations: deep link selects the automation ----
    w->setProperty("view", "chat");
    QVERIFY(b.openDeepLink("switchboard:automation/au_2"));
    QTRY_COMPARE(w->property("over").toString(), QString("automations"));
    QTRY_COMPARE(automations->property("selectedId").toString(), QString("au_2"));
    QTest::keyClick(w, Qt::Key_Escape); // (clean page: Esc leaves at once)
    QTRY_COMPARE(w->property("over").toString(), QString(""));

    // ---- the draft guard: row pick, openChat and Ctrl+D hold the page ----
    QMetaObject::invokeMethod(automations, "open");
    QTRY_VERIFY(automations->property("opened").toBool());
    QTRY_COMPARE(automations->property("selectedId").toString(), QString("au_2")); // (reopening keeps the last selection, as the modal did)
    QMetaObject::invokeMethod(automations, "setField", Q_ARG(QVariant, QString("name")), Q_ARG(QVariant, QString("Changed name")));
    QTRY_VERIFY(automations->property("dirty").toBool());
    QMetaObject::invokeMethod(automations, "select", Q_ARG(QVariant, QString("au_1")));
    QCOMPARE(automations->property("selectedId").toString(), QString("au_2")); // (a draft is never lost on a row pick)
    QMetaObject::invokeMethod(w, "openChat", Q_ARG(QVariant, QString("h1")));
    QCOMPARE(w->property("over").toString(), QString("automations")); // (the chat changed underneath, the page stays)
    QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier); // (Ctrl+D arms the discard, it does not leave)
    QCOMPARE(w->property("over").toString(), QString("automations"));
    QTRY_VERIFY(automations->property("escArmed").toBool());
    QTest::keyClick(w, Qt::Key_Escape); // (second Esc discards and leaves)
    QTRY_COMPARE(w->property("over").toString(), QString(""));
    QVERIFY(!automations->property("dirty").toBool());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// At any window width both pages keep one left-aligned column, never wider than the app's measure,
// with everything in it inside its edges and the scroll view reaching the window's edge.
void SwitchboardTests::settingsAndAutomationsKeepTheirMeasure() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedModals(mw);
    QByteArray runs = "[]";
    mw.custom = [&runs, seeded = mw.custom](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.path.section('?', 0, 0).endsWith("/runs")) {
            out = runs;
            return true;
        }
        if (r.path == "/whoami") {
            out = R"({"version":"1.1.0","api":2,"api_min":1,"arch":"amd64","operator":true,"security":{"mode":"grace","claimed":true}})";
            return true;
        }
        return seeded(r, status, out);
    };
    Backend &b = mw.backend;
    // (every section shows: Operator, Security, Docker & devices)
    b.m_server.insert("operator", true);
    b.m_security = {{"mode", "grace"}, {"claimed", true}};
    DeviceToken::Record device; // (unpaired, the app's calls stop at the gate)
    device.token = "sbd_me";
    device.deviceId = "dev_me";
    device.scope = "owner";
    b.m_device = device;
    for (QVariant &m : b.m_machines) {
        QVariantMap with = m.toMap();
        with["capability"] = QVariantMap{{"docker", QVariantMap{{"tier", "vm"}}}};
        m = with;
    }
    const auto machines = b.m_machines;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    auto *settings = w->findChild<QQuickItem *>("settings");
    auto *automations = w->findChild<QQuickItem *>("automations");
    QVERIFY(settings && automations);
    const auto rect = [](QQuickItem *i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); };
    const auto shown = [](QQuickItem *in, const char *name) -> QQuickItem * {
        for (QQuickItem *i : itemsNamed(in, name))
            if (i->isVisible())
                return i;
        return nullptr;
    };
    QStringList wrong;
    // the words and controls that reach past the column's right edge
    std::function<void(QQuickItem *, qreal, const QString &)> inside = [&](QQuickItem *item, qreal right, const QString &what) {
        for (QQuickItem *c : item->childItems()) {
            if (!c->isVisible() || c->opacity() == 0)
                continue;
            const QString text = c->property("text").toString();
            const bool time = c->property("minutesOnly").isValid(); // (a TimeField)
            if ((time || !text.isEmpty()) && rect(c).right() > right + 1)
                wrong << QString("%1: \"%2\" ends at %3, its column at %4").arg(what, text.left(40)).arg(rect(c).right()).arg(right);
            if (!c->clip())
                inside(c, right, what);
        }
    };
    const auto column = [&](QQuickItem *col, qreal paneLeft, const QString &what) {
        const QRectF r = rect(col);
        const qreal gap = r.left() - paneLeft;
        if (gap < 20 || gap > 32)
            wrong << QString("%1: its column starts %2 px into the pane").arg(what).arg(gap);
        if (r.width() > 760)
            wrong << QString("%1: %2 px wide").arg(what).arg(r.width());
        if (r.right() > w->width() - 20)
            wrong << QString("%1: its column ends at %2 of %3").arg(what).arg(r.right()).arg(w->width());
        QQuickItem *flick = col;
        while (flick && !flick->inherits("QQuickFlickable"))
            flick = flick->parentItem();
        if (!flick || qAbs(rect(flick).right() - w->width()) > 1)
            wrong << what + ": its scroll view doesn't reach the window's edge";
        inside(col, r.right(), what);
    };

    for (const int width : {900, 1280, 1600}) {
        w->resize(width, 800);
        for (const int tab : {0, 1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 4}) {
            QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, tab));
            QTRY_COMPARE(w->property("over").toString(), QString("settings"));
            b.m_machines = machines; // (the page asked the server for them)
            emit b.machinesChanged();
            QVERIFY(still(w, settings));
            const QString what = QString("Settings %1 at %2").arg(tab).arg(width);
            QQuickItem *col = shown(settings, "panelColumn"), *nav = shown(settings, "settingsSections"), *title = shown(settings, "settingsSection");
            QVERIFY2(col && nav && title, qPrintable(what));
            QCOMPARE(nav->property("compact").toBool(), width == 900);
            const auto entries = itemsNamed(nav, "panelNavEntry");
            const auto open = std::find_if(entries.begin(), entries.end(), [](QQuickItem *e) { return e->property("on").toBool(); });
            QVERIFY2(open != entries.end(), qPrintable(what + ": not in the list"));
            if (width == 900 && tab == 4) { // (a screen reader's press opens a section)
                const auto other = std::find_if(entries.begin(), entries.end(), [](QQuickItem *e) { return !e->property("on").toBool() && !e->property("isGroup").toBool() && e->isVisible(); });
                QVERIFY(other != entries.end());
                QAccessibleInterface *ax = QAccessible::queryAccessibleInterface(*other);
                QVERIFY(ax && ax->actionInterface());
                ax->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
                QVERIFY((*other)->property("on").toBool());
                QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, tab));
                QVERIFY((*open)->property("on").toBool());
                QVERIFY(still(w, settings));
                // the icon alone: its name in a tooltip
                QTest::mouseMove(w, rect(*open).center().toPoint());
                QTRY_VERIFY(engine->findChild<QObject *>("tip") && engine->findChild<QObject *>("tip")->property("opened").toBool());
                QCOMPARE(engine->findChild<QObject *>("tip")->property("text").toString(), title->property("text").toString());
                QTest::mouseMove(w, QPoint(width - 40, 400));
                QTRY_VERIFY(!engine->findChild<QObject *>("tip")->property("visible").toBool());
            }
            column(col, rect(nav).right(), what);
            if (qAbs(rect(title).left() - rect(col).left()) > 1)
                wrong << what + ": its title and its column don't line up";
        }
        mw.shot(w, QString("settings-page-%1").arg(width));
        QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 13));
        QVERIFY(still(w, settings));
        QQuickItem *list = shown(settings, "archiveList"), *title = shown(settings, "settingsSection"), *find = shown(settings, "archiveFind");
        QVERIFY(list && title && find);
        if (qAbs(rect(list).right() - w->width()) > 1 || qAbs(rect(find).left() - rect(title).left()) > 1)
            wrong << QString("Archived chats at %1: out of line").arg(width);

        QMetaObject::invokeMethod(settings, "close");
        QMetaObject::invokeMethod(automations, "open");
        QTRY_COMPARE(w->property("over").toString(), QString("automations"));
        QTRY_VERIFY(shown(automations, "automationForm"));
        QMetaObject::invokeMethod(automations, "setField", Q_ARG(QVariant, QString("name")), Q_ARG(QVariant, QString("Changed name")));
        QTRY_VERIFY(automations->property("dirty").toBool());
        QVERIFY(still(w, automations));
        const QString what = QString("Automations at %1").arg(width);
        QQuickItem *form = shown(automations, "automationForm"), *save = shown(automations, "automationSave");
        QVERIFY2(form && save, qPrintable(what));
        column(form, rect(automations->property("editorPane").value<QQuickItem *>()).left(), what);
        if (qAbs(rect(save).right() - rect(form).right()) > 1)
            wrong << what + ": Save doesn't end where the form does";
        mw.shot(w, QString("automations-page-%1").arg(width));
        QStringList whens; // (a narrow row says when it runs next in place of its timetable)
        for (QQuickItem *i : itemsNamed(automations, "automationWhen"))
            whens << i->property("text").toString();
        QCOMPARE(whens.contains("Paused"), width == 900);
        QQuickItem *presets = itemsNamed(automations, "schedulePresets").first();
        QCOMPARE(presets->isVisible(), width == 900);
        int index = 0;
        QQuickItem *controls = shown(automations, "scheduleControls"); // (clipped, so looked at on their own)
        QVERIFY(controls);
        for (const char *preset : {"once", "hourly", "daily", "weekdays", "weekly", "monthly", "cron"}) {
            QMetaObject::invokeMethod(presets->parentItem(), "choose", Q_ARG(QVariant, QString(preset)));
            QCOMPARE(presets->property("currentIndex").toInt(), index++);
            QVERIFY(still(w, automations));
            inside(controls, rect(form).right(), what + ", " + preset);
            if (!qstrcmp(preset, "weekly"))
                mw.shot(w, QString("automations-weekly-%1").arg(width));
        }
        const QRectF pane = rect(automations->property("editorPane").value<QQuickItem *>());
        automations->property("editorPane").value<QQuickItem *>()->setProperty("tab", "runs");
        runs = "[]";
        emit b.automationEvent("au_1", "run");
        QTRY_VERIFY(shown(automations, "automationRunsEmpty"));
        QVERIFY(still(w, automations));
        const QRectF empty = rect(shown(automations, "automationRunsEmpty"));
        if (empty.left() < pane.left() + 20 || empty.right() > w->width() - 20)
            wrong << what + ": the empty Runs tab has no margin";
        mw.shot(w, QString("automations-runs-%1").arg(width));
        for (const char *status : {"running", "done", "error"}) {
            runs = QByteArray(R"([{"id":"ru_%1","status":"%1","trigger":"schedule","thread_id":"h1","thread_gone":false,"started":1767096000000,"error":"%2"}])")
                       .replace("%1", status).replace("%2", QByteArray("the chat's model is not available ").repeated(5)); // (2025: always another year)
            emit b.automationEvent("au_1", "run");
            const auto row = [&] {
                QQuickItem *r = shown(automations, "automationRun");
                return r && r->opacity() == 1 && r->property("live").toBool() == !qstrcmp(status, "running") ? r : nullptr;
            };
            QTRY_VERIFY(row());
            inside(row(), rect(form).right(), what + ", a run: " + status);
            QTRY_VERIFY2(!shown(row(), "automationRunWhen")->property("truncated").toBool(), qPrintable(what + ": when a run started is cut off"));
            if (QQuickItem *trigger = shown(row(), "automationRunTrigger"))
                inside(trigger, rect(form).right(), what + ", what started a run: " + status);
            else
                QVERIFY2(width != 900, qPrintable(what + ": what started a run isn't said"));
            mw.shot(w, QString("automations-run-%1-%2").arg(status).arg(width));
        }
        automations->property("editorPane").value<QQuickItem *>()->setProperty("tab", "setup");
        automations->setProperty("escArmed", true); // (its longest words, at the widths between too)
        const int beside = width - int(automations->width());
        for (const int footer : {width, width + 100, width + 164, beside + 960}) { // (960: the footer's words move)
            w->resize(footer, 800);
            for (const bool conflict : {false, true}) {
                automations->setProperty("conflict", conflict);
                automations->setProperty("saveError", conflict ? QString("Changed elsewhere since you opened it: reload or overwrite") : QString());
                QVERIFY(still(w, automations));
                if (shown(automations, "automationState")->property("truncated").toBool())
                    wrong << QString("Automations at %1: the footer's words are cut off").arg(footer);
            }
        }
        automations->setProperty("conflict", false);
        automations->setProperty("saveError", QString());
        QMetaObject::invokeMethod(automations, "discard");
        QMetaObject::invokeMethod(automations, "close");
        QTRY_COMPARE(w->property("over").toString(), QString());
    }
    QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join("\n")));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// Settings as a page: Esc inside an in-place editor closes the editor, not the page;
// Tab shows the focus ring and a click clears it; a live pairing code asks once before
// leaving; over a blocked window the gate yields to Settings and Esc returns to it.
void SwitchboardTests::settingsPageKeyboardAndGuards() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    Backend &b = mw.backend;
    b.m_providers = {QVariantMap{{"id", "pv"}, {"name", "Local"}, {"kind", "anthropic"}, {"base_url", ""}, {"has_key", true}}};
    b.m_models = {QVariantMap{{"id", "pv/claude-opus-5-6"}, {"provider_id", "pv"}, {"name", "claude-opus-5-6"}, {"caps", QVariantMap{{"tools", true}}}}};
    b.m_modelsLoaded = true;
    emit b.modelsChanged();

    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    QObject *settings = w->findChild<QObject *>("settings");
    QVERIFY(settings);
    auto uiProp = [&](const char *name) {
        QQmlExpression e(qmlContext(w), w, QString("Ui.") + name);
        const QVariant v = e.evaluate();
        if (e.hasError()) qWarning() << "uiProp:" << e.error().toString();
        return v;
    };

    QTest::keyClick(w, Qt::Key_Comma, Qt::ControlModifier);
    QTRY_COMPARE(w->property("over").toString(), QString("settings"));
    QTRY_VERIFY(settings->property("tab").toInt() == 0);
    QTRY_VERIFY(qobject_cast<QQuickItem *>(settings)->isAncestorOf(w->activeFocusItem()) || qobject_cast<QQuickItem *>(settings) == w->activeFocusItem());

    // ---- F2: Tab sets the focus ring, a click clears it ----
    QTest::keyClick(w, Qt::Key_Tab);
    QTRY_VERIFY(uiProp("keyFocus").toBool());
    QTRY_VERIFY(uiProp("showsFocus").toBool());
    QTest::mouseClick(w, Qt::LeftButton, {}, QPoint(900, 200));
    QTRY_VERIFY(!uiProp("keyFocus").toBool());

    // ---- F1: Esc in the rename field closes the editor, not Settings ----
    QObject *pane = nullptr;
    for (QObject *o : w->findChildren<QObject *>())
        if (o->property("renaming").isValid()) { pane = o; break; }
    QVERIFY(pane);
    QMetaObject::invokeMethod(pane, "startRename", Q_ARG(QVariant, b.m_providers.first()));
    QQuickItem *field = nullptr;
    QTRY_VERIFY((field = itemsNamed(w->contentItem(), "providerRenameField").value(0)));
    field->forceActiveFocus();
    QTRY_VERIFY(field->hasActiveFocus());
    QTRY_VERIFY(w->property("focusInPage").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_COMPARE(pane->property("renaming").toString(), QString(""));
    QCOMPARE(w->property("over").toString(), QString("settings"));

    // ---- F4: a live pairing code asks once before leaving ----
    b.m_security = QVariantMap{{"mode", "enforced"}};
    b.m_pairCode = QVariantMap{{"code", "ABCD-EFGH"}};
    emit b.securityChanged();
    emit b.securityDataChanged();
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 12));
    QTRY_VERIFY(settings->property("held").toBool());
    QMetaObject::invokeMethod(settings, "focusRail"); // (the rail, not a field that swallows Esc)
    QTRY_VERIFY(w->property("focusInPage").toBool());
    auto *blurb = settings->findChild<QQuickItem *>("settingsBlurb");
    QVERIFY(still(w, w->contentItem()));
    const qreal blurbHeight = blurb->height();
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(settings->property("escArmed").toBool());
    QVERIFY(blurb->property("text").toString().startsWith("A pairing code is showing"));
    QCOMPARE(blurb->height(), blurbHeight); // (the page under it stays where it is)
    QCOMPARE(w->property("over").toString(), QString("settings"));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_COMPARE(w->property("over").toString(), QString(""));
    b.m_pairCode = QVariantMap{};
    emit b.securityDataChanged();

    // ---- F6: over a blocked window, Settings yields the gate and Esc returns to it ----
    b.m_securityGate = "pair";
    emit b.securityChanged();
    QTRY_VERIFY(w->findChild<QObject *>("securityGate")->property("visible").toBool());
    QTest::keyClick(w, Qt::Key_Comma, Qt::ControlModifier);
    QTRY_COMPARE(w->property("over").toString(), QString("settings"));
    QVERIFY(!w->findChild<QObject *>("securityGate")->property("visible").toBool());
    QVERIFY(!w->findChild<QObject *>("sidebarSlot")->property("enabled").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_COMPARE(w->property("over").toString(), QString(""));
    QTRY_VERIFY(w->findChild<QObject *>("securityGate")->property("visible").toBool());
    b.m_securityGate = "";
    emit b.securityChanged();
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The first screens cover the window and each other: a click on them never presses what they
// hide, be it the "first run" page's button that opens Settings or a lower one's own.
void SwitchboardTests::firstScreensTakeTheirClicks() {
    const QByteArray addr = qgetenv("SB_ADDR"); // (it would skip the welcome screen)
    qunsetenv("SB_ADDR");
    const auto restore = qScopeGuard([&] { if (!addr.isNull()) qputenv("SB_ADDR", addr); });
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    QVERIFY(QFile::remove(mw.config.path() + "/switchboard/local")); // (a new user)
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine, true);
    QVERIFY(w);
    Backend &b = mw.backend;
    auto *firstRun = w->findChild<QQuickItem *>("firstRun");
    QVERIFY(firstRun);
    const auto firstRunButton = [&]() -> QQuickItem * {
        for (QQuickItem *i : itemsNamed(firstRun, "firstRunButton"))
            if (i->isVisible())
                return i;
        return nullptr;
    };
    const auto clickOver = [&](QQuickItem *i) {
        QVERIFY(settledOn(*w, i, 2000));
        QTest::mouseClick(w, Qt::LeftButton, {}, i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint());
    };

    // the welcome screen, over "Connect to a server…"
    QVERIFY(!b.setupDone());
    auto *welcome = w->findChild<QQuickItem *>("welcome");
    QVERIFY(welcome && welcome->isVisible());
    QTRY_VERIFY(firstRunButton());
    clickOver(firstRunButton());
    QCOMPARE(w->property("over").toString(), QString());

    // the welcome screen, over the pairing gate's Pair (a server set up here already)
    auto *gate = w->findChild<QQuickItem *>("securityGate");
    b.m_securityGate = "pair";
    emit b.securityChanged();
    QTRY_VERIFY(gate->isVisible());
    gate->setProperty("codeText", "ABCD-EFGH"); // (Pair is ready to press)
    clickOver(itemsNamed(gate, "gateGo").value(0));
    QVERIFY(!gate->property("busy").toBool());
    b.m_securityGate = "";
    emit b.securityChanged();

    const auto cards = itemsNamed(welcome, "welcomeOption");
    QCOMPARE(cards.size(), 2);
    clickOver(cards[1]); // (its own clicks still work)
    QCOMPARE(welcome->property("choice").toString(), QString("here"));
    QCOMPARE(w->property("over").toString(), QString());
    QTest::keyClick(w, Qt::Key_Comma, Qt::ControlModifier);
    QCOMPARE(w->property("over").toString(), QString());

    // the pairing gate, over "Add a model provider"
    QFile local(mw.config.path() + "/switchboard/local");
    QVERIFY(local.open(QIODevice::WriteOnly));
    local.close();
    emit b.setupDoneChanged();
    b.m_connected = true;
    emit b.connectedChanged();
    b.m_securityGate = "pair";
    emit b.securityChanged();
    QTRY_VERIFY(gate->isVisible());
    QTRY_VERIFY(!welcome->isVisible() && firstRunButton());
    clickOver(firstRunButton());
    QCOMPARE(w->property("over").toString(), QString());

    // the pairing gate, over the version block's "Server settings"
    auto *version = w->findChild<QQuickItem *>("versionBlock");
    const QVariantMap server = b.m_server;
    b.m_server = {{"version", "9.0.0"}, {"api", 99}, {"api_min", 99}};
    emit b.serverChanged();
    QTRY_VERIFY(version->isVisible());
    clickOver(itemsNamed(version, "versionSettings").value(0));
    QCOMPARE(w->property("over").toString(), QString());
    b.m_server = server;
    emit b.serverChanged();
    QTRY_VERIFY(!version->isVisible());

    // paired: the button is there to press
    b.m_securityGate = "";
    emit b.securityChanged();
    QTRY_VERIFY(!gate->isVisible());
    clickOver(firstRunButton());
    QTRY_COMPARE(w->property("over").toString(), QString("settings"));

    // the welcome screen again, over Settings
    QVERIFY(local.remove());
    emit b.setupDoneChanged();
    QTRY_VERIFY(welcome->isVisible());
    QVERIFY(!w->findChild<QQuickItem *>("settings")->isEnabled());
    QTest::keyClick(w, Qt::Key_Escape);
    QCOMPARE(w->property("over").toString(), QString("settings"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}
