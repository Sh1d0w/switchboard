#include "switchboard_tests.h"

// The modals' header close buttons are the shared CloseButton (the RepoPicker corner
// close's pattern): the hover wash and the icon colour are its only feedback, so on
// Automations they are checked in full — the wash covers the whole hit area, the rest and
// hover colours, leaving clears them, and the click closes the modal. The other three modals
// get their own checks below (the button is there, correctly named, and clicking it closes).
void SwitchboardTests::automationsCloseHover() {
    QmlHarness h(2400, 1500);
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; AutomationsBrowser { objectName: \"ab\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    QObject *ab = h.find("ab");
    QVERIFY(ab);
    QMetaObject::invokeMethod(ab, "open");
    QTRY_VERIFY(ab->property("opened").toBool());
    // the corner close: its state, its wash and its icon are the only feedback it has
    QList<QQuickItem *> closeBtns = itemsNamed(h.view.contentItem(), "automationsClose");
    QVERIFY(!closeBtns.isEmpty());
    QQuickItem *btn = closeBtns.first();
    QVERIFY2(btn->property("closeHovered").isValid(),
             "automationsClose has no hover state to check: this cannot tell a lit button from a dead one");
    QList<QQuickItem *> washes = itemsNamed(btn, "automationsCloseWash");
    QVERIFY(!washes.isEmpty());
    QQuickItem *wash = washes.first();
    QList<QQuickItem *> icons = itemsNamed(btn, "automationsCloseIcon");
    QVERIFY(!icons.isEmpty());
    QQuickItem *icon = icons.first();
    const auto washAlpha = [wash] { return wash->property("color").value<QColor>().alpha(); };
    const auto iconColor = [icon] { return icon->property("color").value<QColor>().name(); };
    QCOMPARE(btn->property("closeHovered").toBool(), false);
    QCOMPARE(wash->width(), btn->width()); // (the feedback covers the whole hit area)
    QCOMPARE(wash->height(), btn->height());
    QCOMPARE(washAlpha(), 0);
    QCOMPARE(iconColor(), QColor(h.theme.foreground()).name()); // (Ui.text, not Ui.muted)
    h.shot("automations-close-rest");
    // hovering lights it up: the state, the wash and the icon together
    const QPoint at = btn->mapToScene(QPointF(btn->width() / 2, btn->height() / 2)).toPoint();
    QTest::mouseMove(&h.view, at);
    QTRY_VERIFY_WITH_TIMEOUT(btn->property("closeHovered").toBool(), 2000);
    QTRY_VERIFY_WITH_TIMEOUT(washAlpha() > 0, 2000);
    QCOMPARE(iconColor(), QColor(h.theme.strong()).name());
    h.shot("automations-close-hover");
    // leaving clears it
    QTest::mouseMove(&h.view, btn->mapToScene(QPointF(-400, 300)).toPoint());
    QTRY_VERIFY_WITH_TIMEOUT(!btn->property("closeHovered").toBool(), 2000);
    QTRY_VERIFY_WITH_TIMEOUT(washAlpha() == 0, 2000);
    // and the X closes the browser (a fresh one is not dirty, so pressEscape closes at once)
    QTest::mouseMove(&h.view, at);
    QTRY_VERIFY_WITH_TIMEOUT(btn->property("closeHovered").toBool(), 2000);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, at);
    QTRY_VERIFY(!ab->property("opened").toBool());
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// The automations list groups rows under project headers. The headers are model items of
// their own (kind "h"), not ListView sections: a section property turning on over a changing
// model left the view's flow stale (headers painted over the rows). This walks the app's exact
// order — open on one project, rows arrive, switch to All projects — and checks the view's
// items still sit in a clean flow: each header takes its own space, nothing overlaps.
void SwitchboardTests::automationsGroupHeadersTakeTheirSpace() {
    QmlHarness h(2400, 1500);
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; AutomationsBrowser { objectName: \"ab\" } }"), qPrintable(h.warnings.join("\n")));
    h.backend.setEngine(h.view.engine());
    h.backend.m_projects = {
        QVariantMap{{"id", "p1"}, {"name", "IrisMaster"}},
        QVariantMap{{"id", "p2"}, {"name", "QualiBooth"}},
        QVariantMap{{"id", "p3"}, {"name", "Switchboard"}},
    };
    h.backend.m_project = h.backend.m_projects.first().toMap();
    h.backend.m_projectId = "p1";
    const auto mk = [](const char *id, const char *pid, const char *name) {
        return QVariantMap{{"id", id}, {"project_id", pid}, {"name", name}, {"cron", "0 9 * * *"}, {"once_at", 0},
                           {"tz", "UTC"}, {"enabled", true}, {"next", QVariantList{QVariant::fromValue<qint64>(1765000000000)}}};
    };
    QObject *ab = h.find("ab");
    QVERIFY(ab);
    QMetaObject::invokeMethod(ab, "open");
    QTRY_VERIFY(ab->property("opened").toBool());
    // the app's order: rows arrive while the filter still shows one project (no headers),
    // then the filter switches to All projects with the model in hand
    h.backend.m_automations = {mk("a1", "p1", "Dependabot")};
    emit h.backend.automationsChanged();
    QTest::qWait(400);
    h.backend.m_automations = {mk("a1", "p1", "Dependabot"), mk("a2", "p2", "Standup"),
                               mk("a3", "p2", "Weekly"), mk("a4", "p3", "Changelog"), mk("a5", "p3", "Triage")};
    emit h.backend.automationsChanged();
    QTest::qWait(400);
    // one project: the rows only, no headers
    QCOMPARE(h.eval(ab, R"(rows.count)").toInt(), 1);
    ab->setProperty("projectFilter", QVariant(""));
    QTest::qWait(1200);
    // the model: one header per project, then its rows, in order
    QCOMPARE(h.eval(ab, R"((function () {
            let s = ""
            for (let i = 0; i < rows.count; ++i) s += rows.get(i).kind + ":" + (rows.get(i).kind === "h" ? rows.get(i).project : rows.get(i).aid) + " "
            return s
        })())").toString(), QString("h:IrisMaster r:a1 h:QualiBooth r:a2 r:a3 h:Switchboard r:a4 r:a5 "));
    // the view: every visible item takes its own space — nothing overlaps
    const QString flow = h.eval(ab, R"((function () {
            const vis = []
            for (const c of list.contentItem.children)
                if (c.visible && c.height > 0 && c.y + c.height > list.contentY && c.y < list.contentY + list.height)
                    vis.push(c)
            vis.sort((a, b) => a.y - b.y)
            let s = vis.length + " items"
            for (let i = 1; i < vis.length; ++i)
                if (vis[i].y < vis[i - 1].y + vis[i - 1].height - 0.5)
                    s += " OVERLAP at " + vis[i].y
            return s
        })())").toString();
    QVERIFY2(!flow.contains("OVERLAP"), qPrintable(flow));
    // keyboard: stepping never lands on a header, and reaches every row
    const QString walk = h.eval(ab, R"((function () {
            list.currentIndex = -1
            let s = ""
            for (let k = 0; k < 12; ++k) {
                br.step(k < 6 ? 1 : -1)
                const i = list.currentIndex
                s += (i < 0 ? "-" : rows.get(i).kind === "r" ? rows.get(i).aid : "H") + " "
            }
            return s
        })())").toString();
    QVERIFY2(!walk.contains("h"), qPrintable(walk));
    QVERIFY2(walk.contains("a1") && walk.contains("a5"), qPrintable(walk));
    h.shot("automations-group-headers");
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// ---- automations ----

// Each preset's controls make its cron, and reading that cron back gives the same preset
// and controls; anything no preset makes opens as Cron.
void SwitchboardTests::schedulePresetsRoundTrip() {
    const QList<QVariantMap> cases = {
        {{"preset", "hourly"}, {"minute", 15}, {"every", 1}},
        {{"preset", "hourly"}, {"minute", 0}, {"every", 4}},
        {{"preset", "daily"}, {"minute", 30}, {"hour", 3}},
        {{"preset", "weekdays"}, {"minute", 0}, {"hour", 9}},
        {{"preset", "weekly"}, {"minute", 5}, {"hour", 18}, {"days", QVariantList{1, 4}}},
        {{"preset", "weekly"}, {"minute", 0}, {"hour", 7}, {"days", QVariantList{0, 6}}},
        {{"preset", "monthly"}, {"minute", 0}, {"hour", 2}, {"dom", 31}},
    };
    const QStringList crons = {"15 * * * *", "0 */4 * * *", "30 3 * * *", "0 9 * * 1-5", "5 18 * * 1,4", "0 7 * * 0,6", "0 2 31 * *"};
    for (int i = 0; i < cases.size(); ++i) {
        QCOMPARE(Schedule::compose(cases[i]), crons[i]);
        const QVariantMap back = Schedule::parse(crons[i]);
        QCOMPARE(back.value("preset").toString(), cases[i].value("preset").toString());
        QCOMPARE(Schedule::compose(back), crons[i]);
    }
    // switching presets keeps the time and days
    QVariantMap s = Schedule::parse("45 6 * * 2,3");
    s.insert("preset", "daily");
    QCOMPARE(Schedule::compose(s), QString("45 6 * * *"));
    s.insert("preset", "weekly");
    QCOMPARE(Schedule::compose(s), QString("45 6 * * 2,3"));
    // Sunday as 7, repeats and order are tidied
    QCOMPARE(Schedule::compose(Schedule::parse("0 9 * * 7,1,1")), QString("0 9 * * 0,1"));
    for (const char *other : {"*/5 * * * *", "0 9 1 1 *", "0 9-17 * * *", "0 */5 * * *", "0 9 1 * 1", "a b c d e", "", "0 9 * *"})
        QCOMPARE(Schedule::parse(other).value("preset").toString(), QString("cron"));
    QCOMPARE(Schedule::parse("", 1'800'000'000'000).value("preset").toString(), QString("once"));
    QCOMPARE(Schedule::compose({{"preset", "once"}}), QString());
    QCOMPARE(Schedule::compose({{"preset", "cron"}, {"cron", "  0  3 * * * "}}), QString("0 3 * * *"));
}

void SwitchboardTests::scheduleInWords() {
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom)); // 24-hour
    Schedule s;
    QVERIFY(Schedule::use24h());
    QCOMPARE(s.describe("0 9 * * 1-5"), QString("Weekdays at 09:00"));
    QCOMPARE(s.describe("30 3 * * *"), QString("Every day at 03:30"));
    QCOMPARE(s.describe("15 * * * *"), QString("Every hour at :15"));
    QCOMPARE(s.describe("5 */2 * * *"), QString("Every 2 hours at :05"));
    QCOMPARE(s.describe("0 9 * * 1"), QString("Every Monday at 09:00"));
    QCOMPARE(s.describe("0 9 * * 4,1"), QString("Every Mon and Thu at 09:00"));
    QCOMPARE(s.describe("0 9 * * 0,1,3"), QString("Every Mon, Wed, Sun at 09:00"));
    QCOMPARE(s.describe("0 10 * * 6,0"), QString("Weekends at 10:00"));
    QCOMPARE(s.describe("0 2 15 * *"), QString("Monthly on day 15 at 02:00"));
    QCOMPARE(s.describe("*/20 9-17 * * 1-5"), QString("Custom: */20 9-17 * * 1-5"));
    const qint64 once = Schedule::moment(2026, 11, 30, 9, 0, "Europe/Sofia");
    QCOMPARE(s.describe("", once, "Europe/Sofia"), QString("Once, Mon 30 Nov 09:00"));
    // in another zone the same moment reads at that zone's time
    QCOMPARE(s.when(once, "UTC", true), QString("07:00"));
    // another year says which
    const int next = QDate::currentDate().year() + 1;
    const qint64 later = Schedule::moment(next, 1, 4, 9, 0, "UTC");
    QVERIFY(s.when(later, "UTC").contains(QString::number(next)));
    QVERIFY(!s.when(Schedule::moment(QDate::currentDate().year(), 6, 1, 9, 0, "UTC"), "UTC").contains(QString::number(QDate::currentDate().year())));
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); // 12-hour
    QVERIFY(!Schedule::use24h());
    QCOMPARE(s.describe("30 15 * * *"), QString("Every day at 3:30 PM"));
    QLocale::setDefault(QLocale::system());
}

void SwitchboardTests::scheduleShortTimes() {
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
    Schedule s;
    const qint64 now = QDateTime(QDate(2026, 11, 28), QTime(10, 0)).toMSecsSinceEpoch();
    QCOMPARE(s.nextText(now + 5 * 3600'000, now), QString("next in 5 h"));
    QCOMPARE(s.nextText(now + 12 * 60'000, now), QString("next in 12 min"));
    QCOMPARE(s.nextText(now + 20'000, now), QString("next in under a minute"));
    const qint64 monday = QDateTime(QDate(2026, 11, 30), QTime(9, 0)).toMSecsSinceEpoch();
    QCOMPARE(s.nextText(monday, now), QString("next Mon 09:00"));
    QCOMPARE(s.ago(now - 21 * 3600'000, now), QString("21h"));
    QCOMPARE(s.ago(now - 3 * 86400'000LL, now), QString("3d"));
    QCOMPARE(s.duration(6 * 60'000), QString("6 min"));
    QCOMPARE(s.duration(80 * 60'000), QString("1 h 20 min"));
    QCOMPARE(s.duration(45'000), QString("45 s"));
    // a moment and its parts agree in a zone with daylight saving (Sofia: UTC+3 in July)
    const qint64 july = Schedule::moment(2027, 7, 1, 3, 0, "Europe/Sofia");
    QCOMPARE(QDateTime::fromMSecsSinceEpoch(july, QTimeZone::UTC).time().hour(), 0);
    QCOMPARE(Schedule::parts(july, "Europe/Sofia").value("hour").toInt(), 3);
    QVERIFY(Schedule::zones().contains("Europe/Sofia"));
    QVERIFY(!Schedule::zones().contains("UTC+03:00"));
    QCOMPARE(Schedule::findZones("sofia").value(0), QString("Europe/Sofia"));
    QVERIFY(Schedule::findZones("new york").contains("America/New_York"));
    QLocale::setDefault(QLocale::system());
}

// The list follows `automation` events (upserts, deletes), and a run that should tell the
// user makes a toast; one that shouldn't, doesn't.
void SwitchboardTests::automationEventsKeepTheListLive() {
    Backend b("http://127.0.0.1:1");
    QSignalSpy toasts(&b, &Backend::toast);
    QSignalSpy changed(&b, &Backend::automationEvent);
    const QVariantMap a{{"id", "au_1"}, {"name", "Nightly <b>deps</b>"}, {"enabled", true}};
    b.applyAutomation({{"action", "created"}, {"automation", a}, {"by", "user"}});
    QCOMPARE(b.automations().size(), 1);
    QCOMPARE(b.automation("au_1").value("name").toString(), QString("Nightly <b>deps</b>"));
    QVariantMap a2 = a;
    a2.insert("enabled", false);
    b.applyAutomation({{"action", "paused"}, {"automation", a2}, {"by", "t1"}, {"reason", "asked"}});
    QCOMPARE(b.automations().size(), 1);
    QCOMPARE(b.automation("au_1").value("enabled").toBool(), false);
    b.applyAutomation({{"action", "run"}, {"automation", a2}, {"run", QVariantMap{{"status", "running"}}}});
    QCOMPARE(toasts.count(), 0);
    b.applyAutomation({{"action", "run"}, {"automation", a2}, {"notify", true}, {"run", QVariantMap{{"status", "error"}, {"error", "exit\n1"}}}});
    QCOMPARE(toasts.count(), 1);
    QCOMPARE(toasts.at(0).at(0).toString(), QString("Nightly <b>deps</b> failed: exit 1")); // (shown as plain text)
    b.applyAutomation({{"action", "deleted"}, {"automation", a2}});
    QCOMPARE(b.automations().size(), 0);
    QCOMPARE(changed.count(), 5);
    QCOMPARE(Backend::automationToast({{"automation", a}, {"run", QVariantMap{{"status", "needs_you"}}}}), QString("Nightly <b>deps</b> needs you"));
    QCOMPARE(Backend::automationToast({{"automation", a}, {"run", QVariantMap{{"status", "done"}}}}), QString("Nightly <b>deps</b> finished"));
    QCOMPARE(Backend::automationToast({{"automation", a}, {"run", QVariantMap{{"status", "running"}}}}), QString());
}

// In the transcript: a helper-mode run's start is its own row; an agent's pause or delete
// shows with its reason; changes the user made in the popup don't.
void SwitchboardTests::automationsInTheTranscript() {
    ChatModel m;
    const QVariantMap a{{"id", "au_1"}, {"name", "Changelog"}};
    m.apply(ev(1, "automation_ran", {{"automation", "au_1"}, {"name", "Changelog"}, {"child", "t9"}, {"run", QVariantMap{{"id", 3}}}}));
    m.apply(ev(2, "automation", {{"action", "updated"}, {"automation", a}, {"by", "user"}}));
    m.apply(ev(3, "automation", {{"action", "paused"}, {"automation", a}, {"by", "t1"}, {"reason", "the user\nasked"}}));
    m.apply(ev(4, "automation", {{"action", "deleted"}, {"automation", a}, {"by", "t1"}, {"reason", "done with it"}}));
    m.apply(ev(5, "automation", {{"action", "created"}, {"automation", a}, {"by", "t1"}})); // (its approval card says so)
    m.apply(ev(6, "schedule_ran", {{"schedule", "Old one"}, {"child", "t8"}}));
    QCOMPARE(m.rowCount(), 4);
    QCOMPARE(m.items()[0].kind, QString("automation"));
    QCOMPARE(m.items()[0].status, QString("ran"));
    QCOMPARE(m.items()[0].title, QString("Changelog"));
    QCOMPARE(m.items()[0].meta.value("child").toString(), QString("t9"));
    QCOMPARE(m.items()[1].status, QString("paused"));
    QCOMPARE(m.items()[1].detail, QString("the user asked"));
    QCOMPARE(m.items()[2].status, QString("deleted"));
    QCOMPARE(m.items()[2].meta.value("automation").toMap().value("id").toString(), QString("au_1")); // (for Restore)
    QCOMPARE(m.items()[3].kind, QString("system")); // the legacy event still reads
    // an automation approval resolves in place, with its outcome
    m.apply(ev(7, "approval", {{"id", "ib_5"}, {"action", "automation_save"}, {"op", "create"}}));
    m.apply(ev(8, "approval_resolved", {{"id", "ib_5"}, {"approved", false}, {"action", "automation_save"}, {"outcome", "replaced"},
                                        {"message", "the user saved their own version"}, {"automation_id", "au_2"}}));
    QCOMPARE(m.items()[4].status, QString("declined"));
    QCOMPARE(m.items()[4].meta.value("outcome").toString(), QString("replaced"));
    QCOMPARE(m.items()[4].meta.value("automation_id").toString(), QString("au_2"));
    // a chat from when the server had workflows (1.14): a proposal is one neutral line, a run's events no rows
    m.apply(ev(9, "approval", {{"id", "ib_6"}, {"action", "workflow_save"}, {"op", "create"}, {"name", "Ship it"}}));
    m.apply(ev(10, "approval_resolved", {{"id", "ib_6"}, {"approved", true}, {"action", "workflow_save"}, {"outcome", "saved"}}));
    for (const char *type : {"workflow", "workflow_run", "workflow_step", "workflow_question"})
        m.apply(ev(11, type, {{"id", "x"}, {"status", "running"}}));
    QCOMPARE(m.rowCount(), 6);
    QCOMPARE(m.items()[5].kind, QString("system"));
    QCOMPARE(m.items()[5].title, QString("Proposed a workflow (removed feature)"));
}

// The editor's timetable control: a loaded cron opens on its preset, switching presets
// keeps the time, and every change reports the definition (cron, once_at, tz).
void SwitchboardTests::schedulePickerReportsTheDefinition() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
    Theme theme;
    Backend backend("http://127.0.0.1:1");
    Schedule schedule;
    QQuickView view;
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("schedule", &schedule);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/SchedulePicker.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(640, 420);
    QObject *p = view.rootObject();
    QSignalSpy changed(p, SIGNAL(changed(QString, double, QString)));
    QMetaObject::invokeMethod(p, "load", Q_ARG(QVariant, "30 7 * * 1-5"), Q_ARG(QVariant, 0), Q_ARG(QVariant, "Europe/Sofia"));
    QCOMPARE(p->property("preset").toString(), QString("weekdays"));
    QCOMPARE(p->property("words").toString(), QString("Weekdays at 07:30"));
    QCOMPARE(changed.count(), 0); // loading isn't an edit
    QMetaObject::invokeMethod(p, "choose", Q_ARG(QVariant, "weekly"));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.last().at(0).toString(), QString("30 7 * * 1"));
    QCOMPARE(changed.last().at(2).toString(), QString("Europe/Sofia"));
    QMetaObject::invokeMethod(p, "choose", Q_ARG(QVariant, "hourly"));
    QCOMPARE(changed.last().at(0).toString(), QString("30 * * * *"));
    QMetaObject::invokeMethod(p, "choose", Q_ARG(QVariant, "once")); // the next 07:30
    QCOMPARE(changed.last().at(0).toString(), QString()); // (once_at instead of a cron)
    const double once = changed.last().at(1).toDouble();
    QVERIFY(once > QDateTime::currentMSecsSinceEpoch());
    // 26h, not 24: around a DST fall-back the next 07:30 in the zone can be up to 25.0h ahead
    // (worst case at the window's start; probed: 24.5h at 2026-10-24 05:00 UTC, Sofia)
    QVERIFY(once <= QDateTime::currentMSecsSinceEpoch() + 26 * 3600'000.0);
    QCOMPARE(Schedule::parts(qint64(once), "Europe/Sofia").value("minute").toInt(), 30);
    QMetaObject::invokeMethod(p, "choose", Q_ARG(QVariant, "cron"));
    QCOMPARE(changed.last().at(0).toString(), QString("30 7 * * *"));
    QCOMPARE(changed.last().at(1).toDouble(), 0.0);
    // a legacy definition without a zone keeps the server's time on offer
    QMetaObject::invokeMethod(p, "load", Q_ARG(QVariant, "0 3 * * *"), Q_ARG(QVariant, 0), Q_ARG(QVariant, ""));
    QCOMPARE(p->property("legacyZone").toBool(), true);
    QCOMPARE(p->property("preset").toString(), QString("daily"));
    // a one-off that already ran: still valid as it is (so it can be renamed), with no
    // preview call; a new time in the past isn't
    const qint64 past = QDateTime::currentMSecsSinceEpoch() - 3600'000;
    QMetaObject::invokeMethod(p, "load", Q_ARG(QVariant, ""), Q_ARG(QVariant, double(past)), Q_ARG(QVariant, "UTC"));
    QCOMPARE(p->property("preset").toString(), QString("once"));
    QVERIFY(p->property("spent").toBool());
    QTRY_VERIFY(p->property("valid").toBool());
    p->setProperty("hour", (p->property("hour").toInt() + 23) % 24); // an hour earlier: still past (or a day off)
    QVERIFY(!p->property("spent").toBool());
    QLocale::setDefault(QLocale::system());
}

// nextMoment: the next occurrence of a clock time in the schedule's own zone, strictly after
// now — today's while it is still ahead, else tomorrow's, rolled by calendar day (issue #59:
// the picker used to roll on the machine's clock, so a past or far-off moment could be offered).
void SwitchboardTests::scheduleNextMoment() {
    const qint64 now = Schedule::moment(2026, 12, 4, 6, 0, "UTC"); // 08:00 Sofia
    // 07:30 Sofia today is past: tomorrow's
    QCOMPARE(Schedule::nextMoment(7, 30, "Europe/Sofia", now),
             Schedule::moment(2026, 12, 5, 7, 30, "Europe/Sofia"));
    // still ahead today: today's
    QCOMPARE(Schedule::nextMoment(7, 30, "Europe/Sofia", Schedule::moment(2026, 12, 4, 3, 0, "UTC")),
             Schedule::moment(2026, 12, 4, 7, 30, "Europe/Sofia"));
    // exactly now: strictly after, so tomorrow's
    QCOMPARE(Schedule::nextMoment(7, 30, "Europe/Sofia", Schedule::moment(2026, 12, 4, 7, 30, "Europe/Sofia")),
             Schedule::moment(2026, 12, 5, 7, 30, "Europe/Sofia"));
    // a zone other than the machine's: 06:00 UTC is 15:00 in Tokyo, 07:30 already past
    QCOMPARE(Schedule::nextMoment(7, 30, "Asia/Tokyo", now),
             Schedule::moment(2026, 12, 5, 7, 30, "Asia/Tokyo"));
    // year rollover: 00:30 on Dec 31 is past by 23:00 UTC, so Jan 1's
    QCOMPARE(Schedule::nextMoment(0, 30, "UTC", Schedule::moment(2026, 12, 31, 23, 0, "UTC")),
             Schedule::moment(2027, 1, 1, 0, 30, "UTC"));
    // the zone's own date, not the machine's: 23:30 UTC on Dec 31 is already Jan 1 in Sofia,
    // where 07:30 is still ahead
    QCOMPARE(Schedule::nextMoment(7, 30, "Europe/Sofia", Schedule::moment(2026, 12, 31, 23, 30, "UTC")),
             Schedule::moment(2027, 1, 1, 7, 30, "Europe/Sofia"));
    // a DST day (Sofia springs forward 2026-03-29, falls back 2026-10-25): the same-day
    // occurrence, at the offset the zone has then
    QCOMPARE(Schedule::nextMoment(7, 30, "Europe/Sofia", Schedule::moment(2026, 3, 29, 0, 30, "UTC")),
             Schedule::moment(2026, 3, 29, 7, 30, "Europe/Sofia"));
    QCOMPARE(Schedule::nextMoment(7, 30, "Europe/Sofia", Schedule::moment(2026, 10, 25, 0, 30, "UTC")),
             Schedule::moment(2026, 10, 25, 7, 30, "Europe/Sofia"));
}

// The Runs tab's words, skips collapsed and tries counted
void SwitchboardTests::runOutcomeInWords() {
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
    Schedule s;
    QCOMPARE(s.runText({{"status", "done"}, {"started", 1000}, {"ended", 1000 + 6 * 60'000}}), QString("Finished · 6 min"));
    QCOMPARE(s.runText({{"status", "skipped"}, {"repeats", 3}}), QString("Skipped ×3: the previous run was still going"));
    QCOMPARE(s.runText({{"status", "skipped"}, {"repeats", 1}}), QString("Skipped: the previous run was still going"));
    QCOMPARE(s.runText({{"status", "start_failed"}, {"error", "no model"}, {"attempts", 3}}), QString("Couldn't start: no model (tried 3×)"));
    QCOMPARE(s.runText({{"status", "needs_you"}, {"answered", true}}), QString("Needed you · answered"));
    QCOMPARE(s.runText({{"status", "stopped"}, {"error", "the server was restored from a backup"}}), QString("Stopped: the server was restored from a backup"));
    QLocale::setDefault(QLocale::system());
}

// The approval card warns when the automation can publish (its current toggles, for a
// change); a new one says its runs can't; a new one says whether it starts on.
void SwitchboardTests::automationCardWarnsAboutPushes() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
    Theme theme;
    Backend backend("http://127.0.0.1:1");
    Schedule schedule;
    QQuickView view;
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("schedule", &schedule);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/AutomationCard.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(700, 600);
    QObject *card = view.rootObject();
    const QVariantMap proposal{{"name", "Nightly"}, {"task", "x"}, {"cron", "0 3 * * *"}, {"tz", "UTC"}, {"enabled", true}};
    card->setProperty("meta", QVariantMap{{"id", "ib_1"}, {"op", "create"}, {"proposal", proposal}});
    QVERIFY(!card->property("canPush").toBool());
    QVariantMap cur = proposal;
    cur.insert("allow_pr", true);
    cur.insert("allow_push", true);
    card->setProperty("meta", QVariantMap{{"id", "ib_2"}, {"op", "edit"}, {"proposal", cur}, {"before", cur}, {"changed", QVariantList{"task"}}});
    QVERIFY(card->property("canPush").toBool());
    QVERIFY(card->property("canPR").toBool());
    cur.insert("allow_pr", false);
    card->setProperty("meta", QVariantMap{{"id", "ib_3"}, {"op", "edit"}, {"proposal", cur}, {"before", cur}, {"changed", QVariantList{"task"}}});
    QVERIFY(card->property("canPush").toBool());
    QVERIFY(!card->property("canPR").toBool());
    QLocale::setDefault(QLocale::system());
}
