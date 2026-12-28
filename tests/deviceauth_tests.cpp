#include "switchboard_tests.h"

// ---- device auth (switchboard-core: client-contract.md, "Device auth") ----
// (moc's lexer doesn't know raw strings: an odd number of apostrophes inside an R"…" in a
//  class body reads as an unterminated char literal and drops this class's meta-object —
//  keep apostrophes out of the strings below)

// The token store: one 0600 file, keyed by the server's address; saving one server keeps
// the others; remove takes just that one out.
void SwitchboardTests::deviceTokenStore() {
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restore = qScopeGuard([&] { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); });
    DeviceToken::Record r;
    r.token = "sbd_abc";
    r.deviceId = "dev1";
    r.name = "box";
    r.scope = "owner";
    QVERIFY(DeviceToken::save("http://a:1", r));
    r.token = "sbd_xyz";
    r.scope = "device";
    QVERIFY(DeviceToken::save("http://b:1", r));
    const DeviceToken::Record a = DeviceToken::load("http://a:1");
    QCOMPARE(a.token, QString("sbd_abc"));
    QCOMPARE(a.deviceId, QString("dev1"));
    QCOMPARE(a.scope, QString("owner"));
    QCOMPARE(DeviceToken::load("http://b:1").token, QString("sbd_xyz"));
    QVERIFY(DeviceToken::remove("http://a:1"));
    QVERIFY(!DeviceToken::load("http://a:1").valid());
    QVERIFY(DeviceToken::load("http://b:1").valid()); // (the other server's stays)
#ifdef Q_OS_UNIX
    const QFile f(DeviceToken::path());
    QVERIFY(f.exists());
    QCOMPARE(f.permissions() & (QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther),
             QFileDevice::Permissions(0)); // (0600: the token is readable by its owner only)
#endif
}

// A corrupt token file is moved aside under a unique name — a second corruption must not fail
// on the first one's .corrupt and lose every server's record — and a save refuses to write
// over a corrupt file that couldn't be backed up.
void SwitchboardTests::deviceTokenCorruptBackup() {
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restore = qScopeGuard([&] { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); });
    const QString p = DeviceToken::path();
    const QString dir = QFileInfo(p).absolutePath();
    const auto asides = [&] {
        int n = 0;
        for (const QString &e : QDir(dir).entryList())
            if (e.startsWith("device-tokens.corrupt"))
                ++n;
        return n;
    };
    const auto corrupt = [&](const QByteArray &raw) {
        QDir().mkpath(dir); // (save() makes it too; the test writes the file directly)
        QFile f(p);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(raw);
        f.close();
    };
    // (first corruption: moved aside; the records live on in the aside)
    corrupt("{\"http://a:1\":{\"token\":\"sbd_a\"}} broken");
    QVERIFY(DeviceToken::all().isEmpty());
    QVERIFY(!QFile::exists(p));
    QCOMPARE(asides(), 1);
    // (second corruption: the aside name is unique — the first one's file is kept, not failed over)
    corrupt("{\"http://b:1\":{\"token\":\"sbd_b\"}} also broken");
    QVERIFY(DeviceToken::all().isEmpty());
    QCOMPARE(asides(), 2);
#ifdef Q_OS_UNIX
    if (geteuid() == 0)
        qInfo("deviceTokenCorruptBackup: running as root — the read-only-dir refusal is not exercised");
    else {
        // (third corruption, with the directory read-only: the move fails, the file stays
        //  where it is, and save refuses rather than clobber it)
        corrupt("{\"http://c:1\":{\"token\":\"sbd_c\"}} third");
        QCOMPARE(::chmod(dir.toUtf8().constData(), 0500), 0);
        QVERIFY(DeviceToken::all().isEmpty());
        QVERIFY(QFile::exists(p)); // (the aside failed: the corrupt file is still in place)
        QCOMPARE(asides(), 2);
        DeviceToken::Record r;
        r.token = "sbd_new";
        QVERIFY(!DeviceToken::save("http://d:1", r));
        QFile f(p);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readAll().contains("sbd_c")); // (the file was left as it was)
        f.close();
        QCOMPARE(::chmod(dir.toUtf8().constData(), 0700), 0);
        QVERIFY(DeviceToken::all().isEmpty()); // (writable again: it moves aside)
        QCOMPARE(asides(), 3);
        QVERIFY(DeviceToken::save("http://d:1", r)); // (and a save goes through)
        QCOMPARE(DeviceToken::load("http://d:1").token, QString("sbd_new"));
    }
#endif
}

// The confirm dance: the change goes out, the server asks for a confirmation (409
// confirm_required) and the wait holds; a wrong secret says so and lets you type again; the
// right secret trades for a token bound to this device, the method, the path and the exact
// body's hash, and the very request goes out again with it — this time through.
void SwitchboardTests::confirmHoldThenSecretRetries() {
    MockGitHost host;
    QByteArray sentBody; // (the exact bytes the first try carried: the hash is of these)
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "POST" && r.path == "/backup/enable") {
            const QString got = r.headers.value("X-Switchboard-Confirm");
            if (got.isEmpty()) {
                sentBody = QJsonDocument(r.body).toJson(QJsonDocument::Compact);
                status = 409;
                body = R"({"error":"confirm_required"})";
                return true;
            }
            if (got != "sbd_confirm1") {
                status = 403;
                body = R"({"error":"That confirmation code does not fit."})";
                return true;
            }
            status = 200;
            body = R"({"on":true})";
            return true;
        }
        if (r.method == "GET" && r.path == "/auth/confirmations") {
            // (the raised card's row: the secret's token spends it — the filter must hide it)
            body = R"([{"id":"cf_secret1","purpose":"Turn backups on","method":"POST","path":"/api/v1/backup/enable","device_id":"dev1","status":"pending","created":0,"expires_at":)" +
                   QByteArray::number(QDateTime::currentMSecsSinceEpoch() + 600000) + R"(}])";
            return true;
        }
        if (r.method == "POST" && r.path == "/auth/confirm") {
            // the token is bound to the exact body and the full path (the server's r.URL.Path)
            const QString want = QString::fromLatin1(QCryptographicHash::hash(sentBody, QCryptographicHash::Sha256).toHex());
            if (r.body["body_sha256"].toString() != want) {
                status = 400;
                body = R"({"error":"the request does not match"})";
                return true;
            }
            if (r.body["path"].toString() != "/api/v1/backup/enable") {
                status = 400;
                body = R"({"error":"bound to another request"})";
                return true;
            }
            if (r.body["secret"].toString() == "right-secret") {
                // (core's shape: 201, the confirmation the token spends, and an sbd_-prefixed
                //  token — the header's prefix is how the server tells token from card)
                status = 201;
                body = R"({"confirmation_id":"cf_secret1","token":"sbd_confirm1","expires_at":1893456000000})";
                return true;
            }
            status = 403;
            // (a plain string, not R"…" : moc's lexer drops the class's meta-object on an
            //  odd number of apostrophes inside a raw string — see the note above)
            body = "{\"error\":\"the bootstrap secret is not this server's\"}";
            return true;
        }
        return false;
    };
    QJSEngine js;
    Backend backend(host.url());
    backend.setEngine(&js);
    js.evaluate("var gotErr = null, gotStatus = -1; function cb(e, d, s) { gotErr = (e === null ? '' : String(e)); gotStatus = s; }");
    backend.requestConfirmed("POST", "/backup/enable", QVariantMap{{"on", true}}, "Turn backups on",
                             js.globalObject().property("cb"));
    for (int i = 0; i < 100 && !backend.confirmWaiting(); ++i)
        QTest::qWait(50);
    QVERIFY2(backend.confirmWaiting(), "the 409 hold opens the confirm wait");
    QCOMPARE(host.count("POST", "/backup/enable"), 1);

    js.evaluate("gotErr = null; gotStatus = -1;");
    backend.confirmWithSecret("wrong");
    for (int i = 0; i < 100 && backend.confirmError().isEmpty(); ++i)
        QTest::qWait(50);
    QCOMPARE(backend.confirmError(), QString("the bootstrap secret is not this server's"));
    QVERIFY(backend.confirmWaiting()); // (still waiting: the secret was wrong, type again)
    QCOMPARE(js.globalObject().property("gotStatus").toInt(), -1); // (the change hasn't gone through)

    backend.confirmWithSecret("right-secret");
    for (int i = 0; i < 200 && js.globalObject().property("gotStatus").toInt() == -1; ++i)
        QTest::qWait(50);
    QCOMPARE(js.globalObject().property("gotErr").toString(), QString(""));
    QCOMPARE(js.globalObject().property("gotStatus").toInt(), 200);
    QVERIFY(!backend.confirmWaiting());
    QCOMPARE(host.count("POST", "/backup/enable"), 2); // (the same request, now with the token)
    // (the 201 path: the confirmation the secret's token spent is filtered from the list
    // even while the server still shows it pending — the client can prove it is spent)
    backend.loadSecurityData();
    for (int i = 0; i < 200 && backend.m_secConfirmations.isEmpty(); ++i)
        QTest::qWait(50);
    QCOMPARE(backend.m_secConfirmations.size(), 1); // (the row the server lists)
    QCOMPARE(backend.securityConfirmations().size(), 0); // (spent by this session's secret: hidden)
}

// The card's way: raising a card waits for an Owner device; the card's state is watched on
// the confirmations list — a small request — and the held change goes up once, approved.
// Before, the whole body went up every two seconds to find the answer out (confirm_pending):
// for the server's update binary, tens of GB over a mesh link.
// Another Owner device's cards pop up here: this device's own and past-due ones never, the
// soonest-expiring first, named by the raising device; Later keeps it listed (Needs you) but
// put off; an auth_confirmation event for its end says how it ended, from the card itself.
void SwitchboardTests::approvalRequestsFromOtherDevices() {
    MockGitHost host;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool answered = false;
    QString laptop = "Work laptop";
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "GET" && r.path == "/auth/confirmations") {
            QJsonArray rows;
            auto row = [&](const char *id, const char *dev, qint64 exp, const char *st) {
                rows.append(QJsonObject{{"id", id}, {"device_id", dev}, {"purpose", "Turn backups on"}, {"method", "POST"},
                                        {"path", "/api/v1/backup/enable"}, {"status", st}, {"created", now - 60000}, {"expires_at", exp}});
            };
            if (!answered)
                row("cf_late", "dev_pixel", now + 500000, "pending");
            row("cf_soon", "dev_laptop", now + 120000, "pending");
            row("cf_mine", "dev_me", now + 300000, "pending");    // (this device's own)
            row("cf_old", "dev_pixel", now - 1000, "pending");    // (past due: an older server)
            row("cf_done", "dev_pixel", now + 300000, "approved");
            row("cf_secret", "", now + 300000, "pending");       // (the bootstrap secret's)
            body = QJsonDocument(rows).toJson(QJsonDocument::Compact);
            return true;
        }
        if (r.method == "GET" && r.path == "/auth/confirmations/cf_late") {
            body = R"({"id":"cf_late","status":"approved","answered_by":"dev_laptop"})";
            return true;
        }
        if (r.method == "GET" && r.path == "/auth/devices") {
            body = QString(R"([{"id":"dev_pixel","name":"Pixel 9"},{"id":"dev_laptop","name":"%1"},{"id":"dev_me","name":"Desk"}])")
                       .arg(laptop)
                       .toUtf8();
            return true;
        }
        return false;
    };
    Backend backend(host.url());
    backend.m_connected = true;
    backend.refreshApprovals();
    QTest::qWait(100);
    QVERIFY2(backend.approvalRequests().isEmpty(), "not an Owner device: nothing is asked");
    DeviceToken::Record me;
    me.token = "sbd_me";
    me.deviceId = "dev_me";
    me.scope = "owner";
    backend.m_device = me;
    QSignalSpy changed(&backend, &Backend::approvalsChanged);
    backend.refreshApprovals();
    QTRY_COMPARE(backend.approvalRequests().size(), 2); // (not this device's, the secret's or the spent)
    QTRY_COMPARE(host.count("GET", "/auth/devices"), 1); // (the names, read fresh)
    QVariantList list = backend.approvalRequests();
    QTRY_COMPARE(backend.approvalRequests().at(0).toMap().value("device_name").toString(), QString("Work laptop"));
    list = backend.approvalRequests();
    QCOMPARE(list.at(0).toMap().value("id").toString(), QString("cf_soon"));
    QCOMPARE(list.at(1).toMap().value("id").toString(), QString("cf_late"));
    QCOMPARE(list.at(1).toMap().value("device_name").toString(), QString("Pixel 9"));
    QVERIFY(!list.at(1).toMap().value("later").toBool());

    backend.deferApproval("cf_late");
    list = backend.approvalRequests();
    QCOMPARE(list.size(), 2); // (put off, still listed)
    QVERIFY(list.at(1).toMap().value("later").toBool());

    QSignalSpy ended(&backend, &Backend::approvalEnded);
    int listedWhenLeaving = -1;
    QObject::connect(&backend, &Backend::approvalLeaving, &backend, [&](const QString &id) {
        QCOMPARE(id, QString("cf_late"));
        listedWhenLeaving = backend.approvalRequests().size();
    });
    answered = true;
    laptop = "Studio laptop";
    backend.handleEvent({{"type", "auth_confirmation"}, {"payload", QVariantMap{{"id", "cf_late"}, {"status", "approved"}}}});
    QCOMPARE(backend.approvalRequests().size(), 1); // (gone at once, not at the next read)
    QCOMPARE(listedWhenLeaving, 2); // (told while still listed: a modal showing it holds it)
    QTRY_COMPARE(ended.size(), 1);
    QCOMPARE(ended.at(0).at(0).toString(), QString("cf_late"));
    QCOMPARE(ended.at(0).at(1).toString(), QString("approved"));
    QCOMPARE(ended.at(0).at(2).toString(), QString("Work laptop"));
    QTRY_COMPARE(host.count("GET", "/auth/confirmations"), 2);
    QTRY_COMPARE(backend.approvalRequests().at(0).toMap().value("device_name").toString(), QString("Studio laptop")); // (renamed)
    QCOMPARE(backend.approvalRequests().size(), 1);
    QVERIFY(!backend.m_approvalsLater.contains("cf_late")); // (pruned with its card)

    // losing Owner (or the token) empties it
    backend.m_device = DeviceToken::Record{};
    backend.refreshApprovals();
    QVERIFY(backend.approvalRequests().isEmpty());
}

// A card that ends elsewhere while its modal is up stays on screen with how it ended (the
// card's own record), its buttons gone, then the modal closes.
void SwitchboardTests::approvalModalShowsHowARemoteEndEnded() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.method == "GET" && r.path == "/auth/confirmations/cf_1") {
            body = R"({"id":"cf_1","status":"cancelled"})";
            return true;
        }
        return false;
    };
    QmlHarness h(720, 640, host.url());
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    h.backend.m_secDevices = {QVariantMap{{"id", "dev_pixel"}, {"name", "Pixel 9"}}};
    h.backend.m_approvals = {QVariantMap{{"id", "cf_1"}, {"device_id", "dev_pixel"}, {"device_name", "Pixel 9"}, {"method", "POST"},
                                         {"path", "/api/v1/backup/restore"}, {"purpose", "Restore last night's backup"},
                                         {"status", "pending"}, {"created", now - 60000}, {"expires_at", now + 540000}}};
    QVERIFY2(h.load("import QtQuick\nItem { ApprovalRequest { objectName: \"ar\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *ar = h.find("ar");
    QVERIFY(ar);
    QTRY_VERIFY(ar->property("visible").toBool());
    QVERIFY(h.find("approvalLater")->property("visible").toBool());
    h.backend.endApproval("cf_1", "gone", {});
    QVERIFY(h.backend.approvalRequests().isEmpty());
    QVERIFY2(ar->property("visible").toBool(), "held while the server is asked how it ended");
    QTRY_COMPARE(ar->property("endingText").toString(), QString("Pixel 9 cancelled this request"));
    QVERIFY(!h.find("approvalLater")->property("visible").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!ar->property("visible").toBool(), 5000);
}

// An approval request is told as a notification of its own: once per card, keyed by it,
// naming only the device, living as long as the card, even with "Sound only"; it closes
// when the card goes, and the setting's own switch silences it.
void SwitchboardTests::notifyApprovalRequests() {
    TempPrefs prefs;
    Backend b("http://127.0.0.1:1");
    FakeSink sink;
    FakeChime chime;
    Notifier n(&b, &sink, &chime);
    qint64 clock = 1000000;
    n.now = [&clock] { return clock; };
    QVERIFY(n.approvals()); // (on by default)
    b.m_secDevices = {QVariantMap{{"id", "dev_pixel"}, {"name", "Pixel 9"}}};
    auto card = [](const char *id, qint64 exp) {
        return QVariantMap{{"id", id}, {"device_id", "dev_pixel"}, {"method", "POST"}, {"path", "/api/v1/backup/enable"},
                           {"purpose", "secret words"}, {"status", "pending"}, {"expires_at", exp}};
    };
    n.setMode("sound");
    b.m_approvals = {card("cf_a", clock + 90000)};
    emit b.approvalsChanged();
    QCOMPARE(sink.shown.size(), 1);
    const Note note = sink.shown[0].second;
    QCOMPARE(note.summary, QString("Approve a change from Pixel 9?"));
    QVERIFY(!note.body.contains("secret words") && !note.body.contains("backup"));
    QVERIFY(note.sticky);
    QCOMPARE(note.timeoutMs, 90000);
    QCOMPARE(chime.plays, 1);
    const int keyA = sink.shown[0].first;
    // the same card again: not told twice; a second card: its own notification
    emit b.approvalsChanged();
    clock += 5000;
    b.m_approvals = {card("cf_a", clock + 90000), card("cf_b", clock + 200000)};
    emit b.approvalsChanged();
    QCOMPARE(sink.shown.size(), 2);
    QVERIFY(sink.shown[1].first != keyA);
    QCOMPARE(chime.plays, 2);
    // answered elsewhere: its notification goes
    b.m_approvals = {card("cf_b", clock + 200000)};
    emit b.approvalsChanged();
    QVERIFY(sink.closedKeys.contains(keyA));
    QVERIFY(!sink.open.contains(keyA));
    // the switch off: what's on screen goes, nothing new is told
    n.setApprovals(false);
    QVERIFY(sink.open.isEmpty());
    b.m_approvals = {card("cf_b", clock + 200000), card("cf_c", clock + 200000)};
    emit b.approvalsChanged();
    QCOMPARE(sink.shown.size(), 2);
    QCOMPARE(chime.plays, 2);
    // back on: what came while silenced isn't told late
    n.setApprovals(true);
    emit b.approvalsChanged();
    QCOMPARE(sink.shown.size(), 2);
    QCOMPARE(chime.plays, 2);
    // notifications off: the shown ones go too
    b.m_approvals = {card("cf_d", clock + 200000)};
    emit b.approvalsChanged();
    QCOMPARE(sink.open.size(), 1);
    n.setMode("off");
    QVERIFY(sink.open.isEmpty());
}

void SwitchboardTests::confirmCardWaitsForAnOwnerDevice() {
    MockGitHost host;
    int credSent = 0; // (how many times the held change went up with its credential)
    int polls = 0;
    bool approved = false;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "POST" && r.path == "/auth/confirmations") {
            if (r.body["path"].toString() != "/api/v1/backup/enable") {
                status = 400;
                body = R"({"error":"bound to another request"})";
                return true;
            }
            status = 201;
            body = R"({"confirmation_id":"cf123"})";
            return true;
        }
        if (r.method == "GET" && r.path == "/auth/confirmations/cf123") {
            ++polls;
            if (polls == 2) { // (a blip mid-wait — the server restarting: the wait goes on)
                status = 503;
                body = R"({"error":"the server is restarting"})";
                return true;
            }
            if (polls >= 4)
                approved = true; // (the Owner device answers)
            body = QString("{\"id\":\"cf123\",\"status\":\"%1\",\"expires_at\":%2}")
                       .arg(approved ? "approved" : "pending")
                       .arg(QDateTime::currentMSecsSinceEpoch() + 600000)
                       .toUtf8();
            return true;
        }
        if (r.method == "POST" && r.path == "/backup/enable") {
            if (r.headers.value("X-Switchboard-Confirm") != "cf123") {
                status = 409;
                body = R"({"error":"confirm_required"})";
                return true;
            }
            ++credSent;
            status = 200;
            body = R"({"on":true})";
            return true;
        }
        return false;
    };
    QJSEngine js;
    Backend backend(host.url());
    backend.setEngine(&js);
    js.evaluate("var gotErr = null, gotStatus = -1; function cb(e, d, s) { gotErr = (e === null ? '' : String(e)); gotStatus = s; }");
    backend.requestConfirmed("POST", "/backup/enable", QVariantMap{{"on", true}}, "Turn backups on",
                             js.globalObject().property("cb"));
    for (int i = 0; i < 100 && !backend.confirmWaiting(); ++i)
        QTest::qWait(50);
    QVERIFY(backend.confirmWaiting());
    backend.confirmWithCard();
    for (int i = 0; i < 100 && backend.m_confirm.cardId.isEmpty(); ++i)
        QTest::qWait(50);
    QCOMPARE(backend.m_confirm.cardId, QString("cf123"));
    QVERIFY(backend.m_confirmTimer.isActive()); // (the card waits: its state is watched)
    for (int i = 0; i < 400 && js.globalObject().property("gotStatus").toInt() == -1; ++i)
        QTest::qWait(50);
    QCOMPARE(js.globalObject().property("gotErr").toString(), QString(""));
    QCOMPARE(js.globalObject().property("gotStatus").toInt(), 200);
    QVERIFY(!backend.confirmWaiting());
    QCOMPARE(credSent, 1); // (the change went up once, approved)
    QVERIFY(polls >= 4);   // (its state was watched on the card — through the 503 — and the body was not re-sent)
    QCOMPARE(host.count("POST", "/backup/enable"), 2); // (the first try, and the approved one: nothing between)
    QCOMPARE(host.count("DELETE", "/auth/confirmations/cf123"), 0); // (an approved card is spent, not cancelled)
}

// A card another Owner device denies: the wait ends with the server's words, and nothing
// more goes up. A card given up (cancelled here) is cancelled on the server too, so no
// device approves a request that will never run.
void SwitchboardTests::confirmCardDeniedOrGivenUpEnds() {
    MockGitHost host;
    QString cardStatus = "pending";
    int raised = 0;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "POST" && r.path == "/auth/confirmations") {
            ++raised;
            status = 201;
            body = QString("{\"confirmation_id\":\"cf%1\"}").arg(raised).toUtf8();
            return true;
        }
        if (r.method == "GET" && r.path.startsWith("/auth/confirmations/cf")) {
            body = QString("{\"status\":\"%1\",\"expires_at\":%2}").arg(cardStatus).arg(QDateTime::currentMSecsSinceEpoch() + 600000).toUtf8();
            return true;
        }
        if (r.method == "DELETE" && r.path.startsWith("/auth/confirmations/cf")) {
            body = R"({"ok":true})";
            return true;
        }
        if (r.method == "POST" && r.path == "/backup/enable") {
            status = 409;
            body = R"({"error":"confirm_required"})";
            return true;
        }
        return false;
    };
    QJSEngine js;
    Backend backend(host.url());
    backend.setEngine(&js);
    js.evaluate("var gotErr = null, gotStatus = -1; function cb(e, d, s) { gotErr = (e === null ? '' : String(e)); gotStatus = s; }");
    // (denied)
    cardStatus = "denied";
    backend.requestConfirmed("POST", "/backup/enable", QVariantMap{{"on", true}}, "Turn backups on", js.globalObject().property("cb"));
    for (int i = 0; i < 100 && !backend.confirmWaiting(); ++i)
        QTest::qWait(50);
    backend.confirmWithCard();
    for (int i = 0; i < 200 && js.globalObject().property("gotStatus").toInt() == -1; ++i)
        QTest::qWait(50);
    QCOMPARE(js.globalObject().property("gotErr").toString(), QString("another Owner device denied this change"));
    QCOMPARE(js.globalObject().property("gotStatus").toInt(), 403);
    QCOMPARE(host.count("POST", "/backup/enable"), 1); // (the held change never went up again)
    for (int i = 0; i < 100 && host.count("DELETE", "/auth/confirmations/cf1") == 0; ++i)
        QTest::qWait(50);
    QCOMPARE(host.count("DELETE", "/auth/confirmations/cf1"), 1);
    // (given up while it waits)
    cardStatus = "pending";
    js.evaluate("gotErr = null; gotStatus = -1;");
    backend.requestConfirmed("POST", "/backup/enable", QVariantMap{{"on", true}}, "Turn backups on", js.globalObject().property("cb"));
    for (int i = 0; i < 100 && !backend.confirmWaiting(); ++i)
        QTest::qWait(50);
    backend.confirmWithCard();
    for (int i = 0; i < 100 && backend.m_confirm.cardId.isEmpty(); ++i)
        QTest::qWait(50);
    QCOMPARE(backend.m_confirm.cardId, QString("cf2"));
    backend.cancelConfirmWait();
    QCOMPARE(js.globalObject().property("gotErr").toString(), QString("cancelled"));
    for (int i = 0; i < 100 && host.count("DELETE", "/auth/confirmations/cf2") == 0; ++i)
        QTest::qWait(50);
    QCOMPARE(host.count("DELETE", "/auth/confirmations/cf2"), 1); // (once: not again from a second path)
}

// The card's state is the server's word alone: a pending card whose expires_at this
// computer's clock calls past still waits (the server says "expired" itself); "issued" (a
// confirm token's record) and a card the server no longer has end the wait in words; and a
// card that never gets its answer ends with its ten minutes, by the time waited — not by a
// count of polls. The held change goes up for none of them, and a second ask raises no
// second card.
void SwitchboardTests::confirmCardFollowsTheServersWordAndItsClock() {
    MockGitHost host;
    QString cardStatus = "pending";
    bool gone = false;
    int raised = 0, polls = 0;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "POST" && r.path == "/auth/confirmations") {
            ++raised;
            status = 201;
            body = QString("{\"confirmation_id\":\"cf%1\"}").arg(raised).toUtf8();
            return true;
        }
        if (r.method == "GET" && r.path.startsWith("/auth/confirmations/cf")) {
            ++polls;
            if (gone) {
                status = 404;
                body = R"({"error":"not found"})";
                return true;
            }
            body = QString("{\"status\":\"%1\",\"expires_at\":1000}").arg(cardStatus).toUtf8(); // (long past, on this clock)
            return true;
        }
        if (r.method == "DELETE" && r.path.startsWith("/auth/confirmations/cf")) {
            body = R"({"ok":true})";
            return true;
        }
        if (r.method == "POST" && r.path == "/backup/enable") {
            status = 409;
            body = R"({"error":"confirm_required"})";
            return true;
        }
        return false;
    };
    QJSEngine js;
    Backend backend(host.url());
    backend.setEngine(&js);
    js.evaluate("var gotErr = null, gotStatus = -1; function cb(e, d, s) { gotErr = (e === null ? '' : String(e)); gotStatus = s; }");
    const auto gotStatus = [&] { return js.globalObject().property("gotStatus").toInt(); };
    const auto gotErr = [&] { return js.globalObject().property("gotErr").toString(); };
    const auto raise = [&](const QString &id) {
        js.evaluate("gotErr = null; gotStatus = -1;");
        backend.requestConfirmed("POST", "/backup/enable", QVariantMap{{"on", true}}, "Turn backups on", js.globalObject().property("cb"));
        for (int i = 0; i < 100 && !backend.confirmWaiting(); ++i)
            QTest::qWait(50);
        backend.confirmWithCard();
        backend.confirmWithCard(); // (a second ask while the first is raised: no second card)
        for (int i = 0; i < 100 && backend.m_confirm.cardId.isEmpty(); ++i)
            QTest::qWait(50);
        QCOMPARE(backend.m_confirm.cardId, id);
        backend.confirmWithCard(); // (nor while it waits)
    };
    // (pending, past its expires_at by this clock: the wait goes on — then "issued" ends it)
    raise("cf1");
    polls = 0;
    for (int i = 0; i < 200 && polls < 2; ++i)
        QTest::qWait(50);
    QVERIFY(polls >= 2);
    QVERIFY(backend.confirmWaiting());
    QCOMPARE(gotStatus(), -1);
    cardStatus = "issued";
    for (int i = 0; i < 200 && gotStatus() == -1; ++i)
        QTest::qWait(50);
    QCOMPARE(gotStatus(), 409);
    QVERIFY2(gotErr().contains("confirm token"), qPrintable(gotErr()));
    QVERIFY(!backend.confirmWaiting());
    // (a card the server no longer has)
    cardStatus = "pending";
    gone = true;
    raise("cf2");
    for (int i = 0; i < 200 && gotStatus() == -1; ++i)
        QTest::qWait(50);
    QCOMPARE(gotStatus(), 409);
    QCOMPARE(gotErr(), QString("this confirmation has expired"));
    // (never answered: the wait ends with the card's life, by the time waited)
    gone = false;
    backend.m_cardWaitMs = 1;
    raise("cf3");
    for (int i = 0; i < 200 && gotStatus() == -1; ++i)
        QTest::qWait(50);
    QCOMPARE(gotStatus(), 0);
    QCOMPARE(gotErr(), QString("The confirmation expired."));
    QVERIFY(!backend.confirmWaiting());
    for (int i = 0; i < 100 && host.count("DELETE", "/auth/confirmations/cf3") == 0; ++i)
        QTest::qWait(50);
    QCOMPARE(host.count("DELETE", "/auth/confirmations/cf3"), 1); // (and the card is cancelled with it)
    QCOMPARE(raised, 3);                                 // (one card per wait, whatever was clicked)
    QCOMPARE(host.count("POST", "/backup/enable"), 3);   // (each change's first try: none went up again)
    // (given up while the card is still being raised: the card that then arrives is
    //  cancelled — no Owner device is asked to approve a request that will never run)
    js.evaluate("gotErr = null; gotStatus = -1;");
    backend.requestConfirmed("POST", "/backup/enable", QVariantMap{{"on", true}}, "Turn backups on", js.globalObject().property("cb"));
    for (int i = 0; i < 100 && !backend.confirmWaiting(); ++i)
        QTest::qWait(50);
    backend.confirmWithCard();
    backend.cancelConfirmWait(); // (before the server answered the raise)
    QCOMPARE(gotErr(), QString("cancelled"));
    for (int i = 0; i < 100 && host.count("DELETE", "/auth/confirmations/cf4") == 0; ++i)
        QTest::qWait(50);
    QCOMPARE(raised, 4);
    QCOMPARE(host.count("DELETE", "/auth/confirmations/cf4"), 1);
}

// A /vault that didn't answer is not "no vault key": the backups wizard stays on the step
// (vaultLoaded false, vaultError says why) instead of turning backups on without the .sbvk.
// Only a definite 404 — an older server without the route — lets it skip the step.
void SwitchboardTests::vaultFailureIsNotNoVault() {
    MockGitHost host;
    int mode = 0; // 0: no answer, 1: 404 (no route), 2: a key exists
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "GET" && r.path == "/vault") {
            if (mode == 0) { status = 503; body = R"({"error":"the vault is busy"})"; return true; }
            if (mode == 1) { status = 404; body = R"({"error":"not found"})"; return true; }
            status = 200;
            body = R"({"key_id":"k1"})";
            return true;
        }
        return false;
    };
    Backend backend(host.url());
    mode = 0;
    backend.loadSecurityData();
    for (int i = 0; i < 200 && backend.m_vaultError.isEmpty(); ++i)
        QTest::qWait(50);
    QVERIFY(!backend.m_vaultLoaded);
    QCOMPARE(backend.m_vaultError, QString("the vault is busy"));
    mode = 1; // (an older server without the route: no vault key to ask for)
    backend.loadSecurityData();
    for (int i = 0; i < 200 && !backend.m_vaultLoaded; ++i)
        QTest::qWait(50);
    QVERIFY(backend.m_vaultLoaded);
    QVERIFY(backend.m_vaultError.isEmpty());
    QVERIFY(!backend.vaultStatus().contains("key_id"));
    mode = 2;
    backend.loadSecurityData();
    for (int i = 0; i < 200 && backend.vaultStatus().value("key_id").toString() != "k1"; ++i)
        QTest::qWait(50);
    QCOMPARE(backend.vaultStatus().value("key_id").toString(), QString("k1"));
}

// The pairing code the pane raises: the caps ride the user's toggle (the server's "approve"
// cap is offered, not assumed), an Owner-scope code rides the confirm hold like promoting a
// device does, and a code leaves the screen once it is spent (a device paired with it grew
// the list) or is already past its expiry on the server's clock.
void SwitchboardTests::pairCodeCapsScopeAndSpending() {
    MockGitHost host;
    int devices = 0;         // (what GET /auth/devices lists: growing it spends the shown code)
    bool pastExpiry = false; // (the code's expires_at is already past: cleared at once)
    QByteArray lastBody;     // (the last POST /auth/pair/code's body)
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "POST" && r.path == "/auth/confirm") {
            status = 201;
            body = R"({"confirmation_id":"cf_code1","token":"sbd_confirm1","expires_at":1893456000000})";
            return true;
        }
        if (r.method == "POST" && r.path == "/auth/pair/code") {
            lastBody = QJsonDocument(r.body).toJson(QJsonDocument::Compact);
            if (r.body["scope"].toString() == "owner" && r.headers.value("X-Switchboard-Confirm") != "sbd_confirm1") {
                status = 409; // (an Owner-scope code creates a new confirmer: the server holds it)
                body = R"({"error":"confirm_required"})";
                return true;
            }
            status = 201;
            body = QByteArray(r.body["scope"].toString() == "owner" ? R"({"code":"SBOW-YYYY","scope":"owner","caps":[],"expires_at":)"
                                                                     : R"({"code":"SBVK-XXXX","scope":"device","caps":[],"expires_at":)") +
                   QByteArray::number(pastExpiry ? QDateTime::currentMSecsSinceEpoch() - 1000
                                                 : QDateTime::currentMSecsSinceEpoch() + 600000) +
                   R"(})";
            return true;
        }
        if (r.method == "GET" && r.path == "/auth/devices") {
            QJsonArray arr;
            for (int i = 0; i < devices; ++i)
                arr.append(QJsonObject{{"id", "dev" + QString::number(i)}, {"scope", "device"}, {"created", 1000 + i}}); // (paired long ago)
            body = QJsonDocument(arr).toJson(QJsonDocument::Compact);
            return true;
        }
        return false;
    };
    QJSEngine js;
    Backend backend(host.url());
    backend.setEngine(&js);
    js.evaluate("var gotErr = null, calls = 0; function cb(e, d) { gotErr = (e === null ? '' : String(e)); ++calls; }");
    const auto cb = js.globalObject().property("cb");
    const auto calls = [&] { return js.globalObject().property("calls").toInt(); };

    // a Device-scope code without the toggle, raised before the device list was ever read:
    // no caps ride it, and the code is shown
    devices = 1; // (this Owner, paired long ago)
    backend.createPairCode("device", false, cb);
    for (int i = 0; i < 200 && calls() < 1; ++i)
        QTest::qWait(50);
    QCOMPARE(calls(), 1);
    QVERIFY(QString::fromUtf8(lastBody).contains("\"caps\":[]"));
    QCOMPARE(backend.pairCode().value("code").toString(), QString("SBVK-XXXX"));
    QVERIFY(!backend.m_pairCodeBaselineKnown); // (the list was not loaded when the code was raised)
    // the first load lists the devices that were already there: the code is not spent by it
    // (before, an unloaded list counted as 0 and this load cleared a live code at once)
    backend.loadSecurityData();
    for (int i = 0; i < 200 && !backend.securityLoaded(); ++i)
        QTest::qWait(50);
    QVERIFY(backend.securityLoaded());
    QCOMPARE(backend.pairCode().value("code").toString(), QString("SBVK-XXXX"));
    QVERIFY(backend.m_pairCodeBaselineKnown);

    // the toggle on: the caps ride it
    backend.createPairCode("device", true, cb);
    for (int i = 0; i < 200 && calls() < 2; ++i)
        QTest::qWait(50);
    QVERIFY(QString::fromUtf8(lastBody).contains("\"approve\""));
    QVERIFY(backend.m_pairCodeBaselineKnown); // (the list was loaded: the baseline is what it held)

    // the code is spent once a device that wasn't there paired: it leaves the screen
    devices = 2;
    backend.loadSecurityData();
    for (int i = 0; i < 200 && !backend.pairCode().isEmpty(); ++i)
        QTest::qWait(50);
    QVERIFY(backend.pairCode().isEmpty()); // (a dead credential is not left showing)

    // a code already past its expiry on the server's clock is cleared at once, not shown dead
    pastExpiry = true;
    devices = 0;
    backend.createPairCode("device", false, cb);
    for (int i = 0; i < 200 && calls() < 3; ++i)
        QTest::qWait(50);
    QVERIFY(backend.pairCode().isEmpty());

    // an Owner-scope code rides the confirm hold, like promoting a device does; given up,
    // the pane hears the sentinel (and filters it), and no code shows
    pastExpiry = false;
    const int before = calls();
    backend.createPairCode("owner", false, cb);
    for (int i = 0; i < 200 && !backend.confirmWaiting(); ++i)
        QTest::qWait(50);
    QVERIFY(backend.confirmWaiting());
    backend.cancelConfirmWait();
    QVERIFY(!backend.confirmWaiting());
    QCOMPARE(calls(), before + 1);
    QCOMPARE(js.globalObject().property("gotErr").toString(), QString("cancelled"));
    QVERIFY(backend.pairCode().isEmpty());
    // confirmed, the code the server minted is shown — before, it was minted, audited, live
    // for ten minutes and never shown
    backend.createPairCode("owner", false, cb);
    for (int i = 0; i < 200 && !backend.confirmWaiting(); ++i)
        QTest::qWait(50);
    QVERIFY(backend.confirmWaiting());
    backend.confirmWithSecret("right-secret");
    for (int i = 0; i < 200 && calls() < before + 2; ++i)
        QTest::qWait(50);
    QCOMPARE(calls(), before + 2);
    QCOMPARE(js.globalObject().property("gotErr").toString(), QString());
    QVERIFY(!backend.confirmWaiting());
    QCOMPARE(backend.pairCode().value("code").toString(), QString("SBOW-YYYY"));
    QCOMPARE(backend.pairCode().value("scope").toString(), QString("owner"));
}

// The token file's key is the normalized server address everywhere: a token kept under one
// spelling (a trailing slash, a scheme-less address) is found and removed under the other,
// instead of coming back dead at the next launch.
void SwitchboardTests::tokenKeysAreNormalized() {
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restore = qScopeGuard([&] { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); });
    MockGitHost host;
    Backend backend(host.url());
    QVariantMap dev{{"id", "dev1"}, {"name", "box"}, {"scope", "owner"}};
    backend.keepToken(host.url() + "/", QVariantMap{{"token", "sbd_t1"}, {"device", dev}});
    QVERIFY(DeviceToken::load(host.url()).valid()); // (kept under the raw spelling: found under the normalized one)
    backend.resetDeviceToken("");
    QVERIFY(!DeviceToken::load(host.url()).valid());
}

// The confirmation binds the request as it goes on the wire (switchboard-core:
// client-contract.md, "Confirming a change"; the server's r.URL.EscapedPath() and its raw
// query): the path escaped as sent (%3A stays %3A — decoding it bound another string than
// the one the server computes) and the query parsed and re-encoded the Go way. The mock
// keeps the request line the server would read; the bound path must be its canonical form.
void SwitchboardTests::confirmBindsTheCanonicalTarget() {
    MockGitHost host;
    QString bound;    // (the path field the confirm body carried)
    QString wire;     // (the guarded request's target as it arrived: path and raw query)
    QByteArray sentBody; // (the guarded request's exact bytes: the hash is of these)
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        // the guarded change: a registry login for a host with a port, called encoded
        if (r.method == "PUT" && r.path.startsWith("/projects/p1/registry-logins/")) {
            const QString got = r.headers.value("X-Switchboard-Confirm");
            if (got.isEmpty()) {
                wire = "/api/v1" + r.path + (r.query.isEmpty() ? QString() : "?" + r.query);
                sentBody = QJsonDocument(r.body).toJson(QJsonDocument::Compact);
                status = 409;
                body = R"({"error":"confirm_required"})";
                return true;
            }
            if (got != "sbd_confirm1") {
                status = 403;
                body = R"({"error":"this confirmation does not fit"})";
                return true;
            }
            status = 200;
            body = R"({"ok":true})";
            return true;
        }
        if (r.method == "POST" && r.path == "/auth/confirm") {
            bound = r.body["path"].toString();
            const QString want = QString::fromLatin1(QCryptographicHash::hash(sentBody, QCryptographicHash::Sha256).toHex());
            if (r.body["body_sha256"].toString() != want) {
                status = 400;
                body = R"({"error":"the request does not match"})";
                return true;
            }
            status = 201;
            body = R"({"confirmation_id":"cf_bound1","token":"sbd_confirm1","expires_at":1893456000000})";
            return true;
        }
        return false;
    };
    QJSEngine js;
    Backend backend(host.url());
    backend.setEngine(&js);
    js.evaluate("var gotErr = null, gotStatus = -1; function cb(e, d, s) { gotErr = (e === null ? '' : String(e)); gotStatus = s; }");
    // the bound path is the wire's, canonical: the escaped path as sent, the query's keys
    // sorted with every value kept and escaped the way Go's net/url encodes it ("" : the
    // wire's canonical form is the whole check — the path's escaping is Qt's to choose)
    const QList<QPair<QString, QString>> cases{
        {"/projects/p1/registry-logins/myregistry.com%3A5000?note=1", ""},
        {"/projects/p1/registry-logins/reg.example?b=2&a=hello%20world",
         "/api/v1/projects/p1/registry-logins/reg.example?a=hello+world&b=2"},
    };
    for (const auto &c : cases) {
        backend.requestConfirmed("PUT", c.first, QVariantMap{{"username", "u"}, {"password", "p"}},
                                 "Set this registry login", js.globalObject().property("cb"));
        for (int i = 0; i < 100 && !backend.confirmWaiting(); ++i)
            QTest::qWait(50);
        QVERIFY2(backend.confirmWaiting(), "the 409 hold opens the confirm wait");
        backend.confirmWithSecret("right-secret");
        for (int i = 0; i < 200 && js.globalObject().property("gotStatus").toInt() == -1; ++i)
            QTest::qWait(50);
        QCOMPARE(js.globalObject().property("gotErr").toString(), QString(""));
        QCOMPARE(js.globalObject().property("gotStatus").toInt(), 200);
        QCOMPARE(bound, Backend::canonicalTarget(wire)); // (what the server computes from what it read)
        QVERIFY2(!bound.contains("myregistry.com:5000"), qPrintable(bound)); // (never the decoded path)
        if (!c.second.isEmpty())
            QCOMPARE(bound, c.second);
        js.evaluate("var gotErr = null, gotStatus = -1;");
    }
}

// The contract's fixed vectors (switchboard-core: client-contract.md, "Confirming a change",
// and the server's TestCanonicalTarget): one table, computed the same on both sides. The
// path is kept as on the wire (%2F and %3F stay escaped), only the first '?' splits — a '#'
// is part of the query — a query Go's ParseQuery refuses (a ';', a bad escape) binds exactly
// as sent, and one that parses to no pairs is no query.
void SwitchboardTests::canonicalTargetVectors() {
    const QList<QPair<QString, QString>> vectors{
        {"/api/v1/restore", "/api/v1/restore"},
        {"/api/v1/restore?", "/api/v1/restore"},
        {"/api/v1/restore?b=2&a=1", "/api/v1/restore?a=1&b=2"},
        {"/api/v1/machines/m1?force=1", "/api/v1/machines/m1?force=1"},
        {"/api/v1/restore?a=1&a=2", "/api/v1/restore?a=1&a=2"},
        {"/api/v1/restore?a=2&b=1&a=1", "/api/v1/restore?a=2&a=1&b=1"},
        {"/api/v1/restore?a=hello%20world", "/api/v1/restore?a=hello+world"},
        {"/api/v1/restore?a=hello+world", "/api/v1/restore?a=hello+world"},
        {"/api/v1/restore?a", "/api/v1/restore?a="},
        {"/api/v1/restore?a=1;b=2", "/api/v1/restore?a=1;b=2"},
        {"/api/v1/restore?a=%zz", "/api/v1/restore?a=%zz"},
        {"/api/v1/restore?b=1&a=%", "/api/v1/restore?b=1&a=%"},   // (an escape cut short: as sent, unsorted)
        {"/api/v1/restore?b=1&a=%4", "/api/v1/restore?b=1&a=%4"},
        {"/api/v1/restore?b=1&%4=a", "/api/v1/restore?b=1&%4=a"}, // (in a key too)
        {"/api/v1/restore?a=%41", "/api/v1/restore?a=A"},          // (a whole escape at the very end parses)
        {"/api/v1/restore?=x", "/api/v1/restore?=x"},              // (an empty key is a key)
        {"/api/v1/restore?&", "/api/v1/restore"},
        {"/api/v1/restore?a=1&a=2&b=3", "/api/v1/restore?a=1&a=2&b=3"},
        {"/api/v1/machines/m1%3Fforce=1", "/api/v1/machines/m1%3Fforce=1"},
        {"/api/v1/projects/p%2Fsecrets", "/api/v1/projects/p%2Fsecrets"},
        {"/api/v1/projects/p1/registry-logins/a%2Fb", "/api/v1/projects/p1/registry-logins/a%2Fb"},
        {"/api/v1/projects/a%3Fb", "/api/v1/projects/a%3Fb"},
        {"/api/v1/projects/a%3Fb?x=1", "/api/v1/projects/a%3Fb?x=1"},
        {"/api/v1/restore?a=1#frag", "/api/v1/restore?a=1%23frag"},
        {"/api/v1/machines/m1?#&force=1", "/api/v1/machines/m1?%23=&force=1"},
        {"/api/v1/restore?k=a/b:c", "/api/v1/restore?k=a%2Fb%3Ac"},
    };
    for (const auto &v : vectors) {
        QCOMPARE(Backend::canonicalTarget(v.first), v.second);
        QCOMPARE(Backend::canonicalTarget(v.second), v.second); // (idempotent: the server re-canonicalises what it is sent)
    }
    // the wire: Qt drops a fragment (it never leaves the app) and keeps the query it sends
    QCOMPARE(Backend::wireTarget("/machines/m1?force=1"), QString("/api/v1/machines/m1?force=1"));
    QCOMPARE(Backend::canonicalTarget(Backend::wireTarget("/machines/m1#frag")), QString("/api/v1/machines/m1"));
    QCOMPARE(Backend::canonicalTarget(Backend::wireTarget("/projects/p1/registry-logins/a%2Fb")),
             QString("/api/v1/projects/p1/registry-logins/a%2Fb")); // (%2F stays escaped: a segment, not two)
}

// The pairing gate stands in for the app: nothing but the routes that get there (and the
// server's own answers) go out, and they're refused with the gate's words.
void SwitchboardTests::pairingGateHoldsEverythingElse() {
    MockGitHost host;
    Backend backend(host.url());
    backend.m_securityGate = "pair";
    QString err = "?";
    backend.call("GET", "/projects", {}, [&](const QString &e, const QVariant &) { err = e; });
    for (int i = 0; i < 100 && err == "?"; ++i)
        QTest::qWait(50);
    QCOMPARE(err, QString("Pair this app with the server first."));
    QCOMPARE(host.count("GET", "/projects"), 0); // (nothing went out)
    err = "?";
    backend.call("GET", "/whoami", {}, [&](const QString &e, const QVariant &) { err = e; });
    for (int i = 0; i < 100 && err == "?"; ++i)
        QTest::qWait(50);
    QVERIFY(host.count("GET", "/whoami") >= 1); // (the way to pairing itself goes out)
}

// A server on this computer with no device yet: its bootstrap-secret file is here, but the
// app never sends it by itself — an address (the default port, an SSH tunnel to a remote
// loopback port, another user's listener on it) proves nothing about whose file it is. The
// claim gate offers it (canClaimHere), and the user's click claims with it; the gate lifts.
void SwitchboardTests::localServerClaimAsksBeforeSendingTheSecret() {
    const QByteArray oldData = qgetenv("XDG_DATA_HOME"), oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir data, cfg;
    QVERIFY(data.isValid() && cfg.isValid());
    QDir(data.path()).mkpath("switchboard");
    QFile secret(data.path() + "/switchboard/bootstrap-secret");
    QVERIFY(secret.open(QIODevice::WriteOnly));
    secret.write("boot-secret");
    secret.close();
    qputenv("XDG_DATA_HOME", data.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restore = qScopeGuard([&] {
        oldData.isEmpty() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", oldData);
        oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig);
    });
    MockGitHost host;
    bool claimed = false;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/whoami") {
            body = claimed ? R"({"version":"1.0.0","api":2,"api_min":1,"arch":"amd64","security":{"mode":"grace","claimed":true}})"
                           : R"({"version":"1.0.0","api":2,"api_min":1,"arch":"amd64","security":{"mode":"locked","claim_available":true}})";
            return true;
        }
        if (r.method == "POST" && r.path == "/auth/claim") {
            if (r.body["secret"].toString() != "boot-secret") {
                status = 403;
                body = R"({"error":"not the bootstrap secret"})";
                return true;
            }
            claimed = true;
            status = 201;
            body = R"({"device":{"id":"dev1","name":"box","scope":"owner"},"token":"sbd_tok"})";
            return true;
        }
        return false;
    };
    Backend backend(host.url());
    backend.loadServer();
    for (int i = 0; i < 200 && backend.m_securityGate != "claim"; ++i)
        QTest::qWait(50);
    QCOMPARE(backend.m_securityGate, QString("claim"));
    QTest::qWait(400); // (nothing goes out by itself)
    QCOMPARE(host.count("POST", "/auth/claim"), 0);
    QVERIFY(backend.canClaimHere(host.url()));                    // (on this computer, and the file is here: offered)
    QVERIFY(!backend.canClaimHere("http://192.0.2.10:7777"));     // (never for a server elsewhere)
    QJSEngine js;
    backend.setEngine(&js);
    js.evaluate("var claimErr = 'x'; function claimCb(e) { claimErr = (e === null ? '' : String(e)); }");
    backend.claimHere(host.url(), js.globalObject().property("claimCb")); // (the gate's button: the user asked)
    for (int i = 0; i < 200 && js.globalObject().property("claimErr").toString() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(js.globalObject().property("claimErr").toString(), QString());
    QCOMPARE(host.count("POST", "/auth/claim"), 1);
    for (const auto &r : host.log)
        if (r.path == "/auth/claim")
            QVERIFY(r.headers.value("Authorization").isEmpty()); // (a claim makes a new identity: no token rides it)
    QCOMPARE(DeviceToken::load(host.url()).token, QString("sbd_tok"));
    QCOMPARE(backend.deviceScope(), QString("owner"));
    for (int i = 0; i < 200 && !backend.m_securityGate.isEmpty(); ++i)
        QTest::qWait(50);
    QVERIFY2(backend.m_securityGate.isEmpty(), qPrintable(backend.m_securityGate)); // (claimed: the gate lifts)
}

// A loopback server that isn't the default local one — a scratch server on its own port (the
// workflow this repo's own AGENTS.md describes), an SSH tunnel to a remote loopback port,
// another local listener: the bootstrap secret file belongs to the server running from this
// computer's data directory, and none of these proves it is that one. The secret never goes
// out on its own: the claim gate asks for it to be typed in, and the typed secret claims it.
void SwitchboardTests::loopbackScratchServerIsNotAutoClaimed() {
    const QByteArray oldData = qgetenv("XDG_DATA_HOME"), oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir data, cfg;
    QVERIFY(data.isValid() && cfg.isValid());
    QDir(data.path()).mkpath("switchboard");
    QFile secret(data.path() + "/switchboard/bootstrap-secret");
    QVERIFY(secret.open(QIODevice::WriteOnly));
    secret.write("boot-secret");
    secret.close();
    qputenv("XDG_DATA_HOME", data.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restore = qScopeGuard([&] {
        oldData.isEmpty() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", oldData);
        oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig);
    });
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/whoami") {
            body = R"({"version":"1.0.0","api":2,"api_min":1,"arch":"amd64","security":{"mode":"locked","claim_available":true}})";
            return true;
        }
        if (r.method == "POST" && r.path == "/auth/claim") {
            if (r.body["secret"].toString() != "boot-secret") {
                status = 403;
                body = R"({"error":"that isn't this server's bootstrap secret"})";
                return true;
            }
            status = 201;
            body = R"({"device":{"id":"dev1","name":"box","scope":"owner"},"token":"sbd_tok"})";
            return true;
        }
        return false;
    };
    Backend backend(host.url());
    backend.loadServer();
    for (int i = 0; i < 200 && backend.m_securityGate != "claim"; ++i)
        QTest::qWait(50);
    QCOMPARE(backend.m_securityGate, QString("claim")); // (the gate asks: not a background claim)
    QTest::qWait(300);                                  // (and stays asking: nothing goes out by itself)
    QCOMPARE(host.count("POST", "/auth/claim"), 0);
    QVERIFY(!DeviceToken::load(host.url()).valid());
    // (the gate's way out: the typed secret claims it, and the gate lifts)
    QJSEngine js;
    backend.setEngine(&js);
    js.evaluate("var claimErr = 'x'; function claimCb(e) { claimErr = (e === null ? '' : String(e)); }");
    backend.claimServer("boot-secret", js.globalObject().property("claimCb"));
    for (int i = 0; i < 200 && host.count("POST", "/auth/claim") == 0; ++i)
        QTest::qWait(50);
    QCOMPARE(host.count("POST", "/auth/claim"), 1);
    QCOMPARE(js.globalObject().property("claimErr").toString(), QString());
    for (int i = 0; i < 200 && DeviceToken::load(host.url()).token != "sbd_tok"; ++i)
        QTest::qWait(50);
    QCOMPARE(DeviceToken::load(host.url()).token, QString("sbd_tok"));
    for (int i = 0; i < 200 && !backend.m_securityGate.isEmpty(); ++i)
        QTest::qWait(50);
    QVERIFY2(backend.m_securityGate.isEmpty(), qPrintable(backend.m_securityGate));
}

// An app that isn't paired pairs, whatever the server's mode: one from before core dropped
// optional and grace still answers it, and used to leave it with no way to pair.
void SwitchboardTests::unpairedAppIsGatedInEveryMode_data() {
    QTest::addColumn<QByteArray>("security");
    QTest::addColumn<QString>("gate");
    QTest::newRow("locked") << QByteArray(R"({"mode":"locked","claimed":false,"claim_available":true})") << "claim";
    QTest::newRow("enforced") << QByteArray(R"({"mode":"enforced","claimed":true,"claim_available":false})") << "pair";
    QTest::newRow("enforced, every device revoked") << QByteArray(R"({"mode":"enforced","claimed":false,"claim_available":true})") << "claim";
    QTest::newRow("old server, optional, unclaimed") << QByteArray(R"({"mode":"optional","claimed":false,"claim_available":true})") << "claim";
    QTest::newRow("old server, optional, claimed") << QByteArray(R"({"mode":"optional","claimed":true,"claim_available":false})") << "pair";
    QTest::newRow("old server, grace") << QByteArray(R"({"mode":"grace","claimed":true,"claim_available":false,"grace_until":4102444800000,"grace_expired":false})") << "pair";
    QTest::newRow("no device auth") << QByteArray(R"({"mode":"none"})") << "";
    QTest::newRow("before device auth") << QByteArray() << "";
}

void SwitchboardTests::unpairedAppIsGatedInEveryMode() {
    QFETCH(QByteArray, security);
    QFETCH(QString, gate);
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir cfg; // (a token file of this test's own: no other test's record for a reused port)
    QVERIFY(cfg.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restoreCfg = qScopeGuard([&] { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); });
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/whoami") {
            body = R"({"version":"1.0.0","api":2,"api_min":1,"arch":"amd64")" + (security.isEmpty() ? QByteArray() : ",\"security\":" + security) + "}";
            return true;
        }
        if (r.method == "POST" && (r.path == "/auth/pair" || r.path == "/auth/claim")) {
            status = 201;
            body = R"({"device":{"id":"dev1","name":"box","scope":"owner"},"token":"sbd_new"})";
            return true;
        }
        return false;
    };
    Backend backend(host.url());
    backend.loadServer();
    for (int i = 0; i < 200 && backend.m_server.isEmpty(); ++i)
        QTest::qWait(50);
    QVERIFY(!backend.m_server.isEmpty());
    QCOMPARE(backend.m_securityGate, gate);
    QCOMPARE(host.count("POST", "/auth/claim"), 0); // (nothing claims by itself)
    if (gate.isEmpty())
        return;
    // and the gate is a way in there too
    QJSEngine js;
    backend.setEngine(&js);
    js.evaluate("var err = 'x'; function cb(e) { err = (e === null ? '' : String(e)); }");
    const QJSValue cb = js.globalObject().property("cb");
    gate == "claim" ? backend.claimServer("SBO-TEST", cb) : backend.pairWithCode("ABCD2345", cb);
    for (int i = 0; i < 200 && js.globalObject().property("err").toString() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(js.globalObject().property("err").toString(), QString());
    for (int i = 0; i < 200 && !backend.m_securityGate.isEmpty(); ++i)
        QTest::qWait(50);
    QVERIFY2(backend.m_securityGate.isEmpty(), qPrintable(backend.m_securityGate));
}

// A server without device auth is updated to one that has it while the app runs: the app's
// next call comes back 401 pair_required, it asks /whoami again and the gate goes up.
void SwitchboardTests::updateToPairedDevicesOnlyRaisesTheGate() {
    MockGitHost host;
    std::atomic<bool> enforced{false};
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/whoami") {
            body = enforced
                       ? R"({"version":"1.0.0","api":2,"api_min":1,"arch":"amd64","security":{"mode":"enforced"}})"
                       : R"({"version":"1.0.0","api":2,"api_min":1,"arch":"amd64"})";
            return true;
        }
        if (r.method == "GET" && r.path == "/threads") {
            if (enforced) {
                status = 401;
                body = R"({"error":"pair_required","detail":"this server needs a paired device"})";
                return true;
            }
            body = "[]";
            return true;
        }
        return false;
    };
    Backend backend(host.url());
    backend.loadServer();
    for (int i = 0; i < 200 && backend.m_server.isEmpty(); ++i) // (the first /whoami must have landed: no gate)
        QTest::qWait(50);
    QVERIFY2(backend.m_securityGate.isEmpty(), qPrintable(backend.m_securityGate)); // (it checks no devices)
    enforced = true; // (updated)
    QJSEngine js;
    backend.setEngine(&js);
    js.evaluate("function cb(e) {}");
    backend.request("GET", "/threads", {}, js.globalObject().property("cb"));
    for (int i = 0; i < 200 && backend.m_securityGate != "pair"; ++i)
        QTest::qWait(50);
    QCOMPARE(backend.m_securityGate, QString("pair")); // (the refusal asked /whoami again, and the gate rose)
}

// A paired app whose token another Owner revoked, idle with its stream open: the stream's
// 401 pair_required raises the gate and drops the dead token — not a reconnect every 1.5 s
// for good. The body onStreamData never consumes (it skips non-2xx), so the finished handler
// reads the reason from it.
void SwitchboardTests::revokedDeviceStreamRefusalRaisesTheGate() {
    MockGitHost host;
    DeviceToken::Record r;
    r.token = "sbd_revoked";
    r.deviceId = "dev1";
    r.name = "box";
    r.scope = "owner";
    QVERIFY(DeviceToken::save(host.url(), r));
    int streamOpens = 0;
    host.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.method == "GET" && req.path == "/stream") {
            ++streamOpens;
            status = 401;
            body = R"({"error":"pair_required","detail":"this device is no longer paired"})";
            return true;
        }
        if (req.path == "/whoami") {
            body = R"({"version":"1.0.0","api":2,"api_min":1,"arch":"amd64","security":{"mode":"grace","claimed":true}})";
            return true;
        }
        return false;
    };
    Backend backend(host.url());
    backend.refresh(); // (the full load: /whoami, then the stream — which the server refuses)
    for (int i = 0; i < 200 && backend.m_securityGate != "pair"; ++i)
        QTest::qWait(50);
    QCOMPARE(backend.m_securityGate, QString("pair"));
    QVERIFY(!DeviceToken::load(host.url()).valid()); // (the refused token is dead)
    const int opens = streamOpens;
    QVERIFY(opens >= 1);
    QTest::qWait(2000); // (and it does not loop: the gate stands in for the app, the stream stays closed)
    QCOMPARE(streamOpens, opens);
}

// Not connected is said for a server that went away without refusing: every connection cut, or
// taken and never answered. One stream that closes and comes back says nothing.
void SwitchboardTests::lostStreamSaysNotConnected() {
    enum { Live, Cut, Hang } mode = Live;
    int streamAsks = 0;
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QList<QPointer<QTcpSocket>> streams;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (QTcpSocket *sock = server.nextPendingConnection()) {
            if (mode == Cut) {
                sock->abort();
                sock->deleteLater();
                continue;
            }
            connect(sock, &QTcpSocket::readyRead, sock, [&, sock] {
                const QByteArray req = sock->readAll();
                streamAsks += req.startsWith("GET /api/v1/stream");
                if (mode != Live)
                    return;
                if (req.startsWith("GET /api/v1/stream")) {
                    streams << sock;
                    sock->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n\r\nevent: ready\ndata: {}\n\n");
                    return;
                }
                const QByteArray body = req.startsWith("GET /api/v1/whoami") ? R"({"version":"1.0.0","api":2,"api_min":1})" : req.startsWith("GET /api/v1/last_event") ? R"({"id":1})" : "[]";
                sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                sock->disconnectFromHost();
            });
        }
    });
    const auto closeStreams = [&] {
        for (const auto &s : std::as_const(streams))
            if (s) s->abort();
        streams.clear();
    };
    Backend b("http://127.0.0.1:" + QString::number(server.serverPort()));
    b.m_streamStallMs = 1000000;
    b.refresh();
    QTRY_VERIFY(b.connected() && b.m_streamLive);
    QSignalSpy changed(&b, &Backend::connectedChanged);
    closeStreams();
    QTRY_VERIFY(!b.m_streamLive);
    QTRY_VERIFY(b.m_streamLive);
    QCOMPARE(changed.size(), 0);

    mode = Cut;
    closeStreams();
    QTRY_VERIFY(!b.connected());
    mode = Live;
    QTRY_VERIFY(b.connected() && b.m_streamLive);

    b.m_streamStallMs = 1000; // (the next stream's)
    closeStreams();
    QTRY_VERIFY(!b.m_streamLive);
    QTRY_VERIFY(b.m_streamLive);
    QVERIFY(b.connected());
    const int opened = streamAsks;
    mode = Hang;
    QTRY_VERIFY(!b.connected());
    QCOMPARE(streamAsks, opened); // (the silence itself says it, not the next attempt)
}

// A 401 without the device check's words is not the server's refusal of this token (a
// proxy's page): the token stays, no gate rises, and the stream is not asked for every
// 1.5 s. The device check's own word on any other request — an attachment's chunk here —
// drops the token and raises the gate, as everywhere.
void SwitchboardTests::wordlessStreamRefusalKeepsTheToken() {
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir cfg; // (a token file of this test's own: no other test's record for a reused port)
    QVERIFY(cfg.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restoreCfg = qScopeGuard([&] { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); });
    MockGitHost host;
    DeviceToken::Record r;
    r.token = "sbd_live";
    r.deviceId = "dev1";
    r.name = "box";
    r.scope = "device";
    QVERIFY(DeviceToken::save(host.url(), r));
    int streamOpens = 0;
    host.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.method == "GET" && req.path == "/stream") {
            ++streamOpens;
            status = 401;
            body = "<html>401 Authorization Required</html>";
            return true;
        }
        if (req.path == "/whoami") {
            body = R"({"version":"1.0.0","api":2,"api_min":1,"arch":"amd64","security":{"mode":"enforced","claimed":true,"device":{"id":"dev1","name":"box","scope":"device","caps":[]}}})";
            return true;
        }
        if (req.method == "PATCH" && req.path == "/uploads/u1") {
            status = 401;
            body = R"({"error":"device_revoked","detail":"this device was revoked"})";
            return true;
        }
        return false;
    };
    Backend backend(host.url());
    backend.refresh(); // (the full load: /whoami, then the stream — which something refuses without words)
    for (int i = 0; i < 200 && streamOpens == 0; ++i)
        QTest::qWait(50);
    QCOMPARE(streamOpens, 1);
    QTest::qWait(2000);
    QCOMPARE(streamOpens, 1); // (no loop)
    QVERIFY2(backend.m_securityGate.isEmpty(), qPrintable(backend.m_securityGate));
    QVERIFY(backend.paired());
    QCOMPARE(DeviceToken::load(host.url()).token, QString("sbd_live")); // (the token is not dead: it stays)
    // (an attachment's chunk the device check refuses: the token goes, and the gate stands)
    int chunkStatus = -1;
    backend.sendRaw("PATCH", "/uploads/u1", "bytes", 5000, [&chunkStatus](int status, const QVariant &, bool) { chunkStatus = status; }, {});
    for (int i = 0; i < 200 && backend.m_securityGate != "pair"; ++i)
        QTest::qWait(50);
    QCOMPARE(chunkStatus, 401);
    QCOMPARE(backend.m_securityGate, QString("pair"));
    QVERIFY(!backend.paired());
    QVERIFY(!DeviceToken::load(host.url()).valid());
}

// QML's blob loads carry this app's device token: blobs are device-scope, so a hardened
// server refuses an untokened load — before, every chat image was a 401. The token goes on
// allowed()'s requests only, which are pinned to the daemon's blob path: nothing else goes
// out (so nothing else can carry it), and an app without a token sends none.
void SwitchboardTests::blobLoadCarriesTheDeviceToken() {
    MockGitHost host;
    host.custom = [](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path.startsWith("/blobs/")) {
            status = 200;
            body = QByteArray::fromBase64("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==");
            return true;
        }
        return false;
    };
    const QString blob = host.url() + "/api/v1/blobs/abc123";
    // (1) the engine QML runs under (main.cpp's factory): the load carries the token
    {
        QQmlEngine engine;
        GuardedNetworkFactory factory([&host] { return QUrl(host.url()); }, [] { return QByteArray("sbd_tok"); });
        engine.setNetworkAccessManagerFactory(&factory);
        QQmlComponent c(&engine);
        c.setData(QByteArray("import QtQuick\nImage { source: \"" + blob.toUtf8() + "\" }"), QUrl("qrc:/blob.qml"));
        QObject *o = c.create();
        QVERIFY(o != nullptr);
        for (int i = 0; i < 100 && host.count("GET", "/blobs/abc123") == 0; ++i)
            QTest::qWait(50);
        QCOMPARE(host.count("GET", "/blobs/abc123"), 1);
        QCOMPARE(host.log.first().headers.value("Authorization"), QString("Bearer sbd_tok"));
        delete o;
    }
    // (2) an app without a token: the load goes out untokened, as before (a different sha:
    // the engine's image cache would serve the first URL's image without a request)
    {
        QQmlEngine engine;
        GuardedNetworkFactory factory([&host] { return QUrl(host.url()); });
        engine.setNetworkAccessManagerFactory(&factory);
        QQmlComponent c(&engine);
        c.setData(QByteArray("import QtQuick\nImage { source: \"" + (host.url() + "/api/v1/blobs/def456").toUtf8() + "\" }"), QUrl("qrc:/blob.qml"));
        QObject *o = c.create();
        QVERIFY(o != nullptr);
        for (int i = 0; i < 100 && host.count("GET", "/blobs/def456") == 0; ++i)
            QTest::qWait(50);
        QCOMPARE(host.count("GET", "/blobs/def456"), 1);
        QVERIFY(host.log.last().headers.value("Authorization").isEmpty());
        delete o;
    }
    // (3) the token cannot reach another path: allowed() pins the blob path, and any other
    // request is stubbed — nothing goes out
    {
        GuardedNetworkAccessManager mgr([&host] { return QUrl(host.url()); }, [] { return QByteArray("sbd_tok"); });
        QNetworkReply *r = mgr.get(QNetworkRequest(QUrl(host.url() + "/api/v1/threads")));
        for (int i = 0; i < 40 && !r->isFinished(); ++i)
            QTest::qWait(25);
        r->deleteLater();
        QCOMPARE(host.count("GET", "/threads"), 0);
    }
}

// The Welcome restore's server path: the target has no device yet, so the app claims it
// first (claimServerAt), and the restore's calls then carry that token and their
// confirmation (requestConfirmedAt). A wrong secret is refused with the server's words;
// "on this computer" claims from this computer's secret file instead (claimHere).
void SwitchboardTests::claimThenRestoreAtAnotherServer() {
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME"), oldData = qgetenv("XDG_DATA_HOME");
    QTemporaryDir cfg, data;
    QVERIFY(cfg.isValid() && data.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    QDir(data.path()).mkpath("switchboard");
    QFile secretFile(data.path() + "/switchboard/bootstrap-secret");
    QVERIFY(secretFile.open(QIODevice::WriteOnly));
    secretFile.write("file-secret");
    secretFile.close();
    qputenv("XDG_DATA_HOME", data.path().toUtf8());
    const auto restore = qScopeGuard([&] {
        oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig);
        oldData.isEmpty() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", oldData);
    });
    MockGitHost host;
    QByteArray sentBody; // (the list's exact bytes: the confirmation is bound to their hash)
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "POST" && r.path == "/auth/claim") {
            const QString got = r.body["secret"].toString();
            if (got != "boot-secret" && got != "file-secret") {
                status = 403;
                body = R"({"error":"that isn't this server's bootstrap secret"})";
                return true;
            }
            status = 201;
            body = R"({"device":{"id":"dev1","name":"box","scope":"owner"},"token":"sbd_tok"})";
            return true;
        }
        if (r.method == "GET" && r.path == "/backup") {
            if (r.headers.value("Authorization") != "Bearer sbd_tok") {
                status = 401;
                body = R"({"error":"pair_required"})";
                return true;
            }
            body = R"({"empty":true,"schema":3})";
            return true;
        }
        if (r.method == "POST" && r.path == "/restore/list") {
            const QString got = r.headers.value("X-Switchboard-Confirm");
            if (got.isEmpty()) {
                sentBody = QJsonDocument(r.body).toJson(QJsonDocument::Compact);
                status = 409;
                body = R"({"error":"confirm_required"})";
                return true;
            }
            if (got != "sbd_confirm1" || r.headers.value("Authorization") != "Bearer sbd_tok") {
                status = 403;
                body = R"({"error":"this confirmation does not fit"})";
                return true;
            }
            body = R"(["switchboard-20261216T000000Z-s1-1.7.0.sbbk"])";
            return true;
        }
        if (r.method == "POST" && r.path == "/auth/confirm") {
            const QString want = QString::fromLatin1(QCryptographicHash::hash(sentBody, QCryptographicHash::Sha256).toHex());
            if (r.body["body_sha256"].toString() != want || r.body["path"].toString() != "/api/v1/restore/list") {
                status = 400;
                body = R"({"error":"bound to another request"})";
                return true;
            }
            status = 201;
            body = R"({"confirmation_id":"cf_restore1","token":"sbd_confirm1","expires_at":1893456000000})";
            return true;
        }
        return false;
    };
    QJSEngine js;
    Backend backend("http://127.0.0.1:1"); // the app's own server is elsewhere; the target is host.url()
    backend.setEngine(&js);
    js.evaluate("var claimErr = 'x'; function claimCb(e) { claimErr = (e === null ? '' : String(e)); }");
    auto claimErr = [&js] { return js.globalObject().property("claimErr").toString(); };
    // a wrong secret is refused with the server's words, and nothing is kept
    backend.claimServerAt(host.url(), "wrong", js.globalObject().property("claimCb"));
    for (int i = 0; i < 200 && claimErr() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(claimErr(), QString("that isn't this server's bootstrap secret"));
    QVERIFY(!DeviceToken::load(host.url()).valid());
    // the right secret claims it, and its token is kept for that address
    js.evaluate("claimErr = 'x'");
    backend.claimServerAt(host.url(), "boot-secret", js.globalObject().property("claimCb"));
    for (int i = 0; i < 200 && claimErr() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(claimErr(), QString());
    QCOMPARE(DeviceToken::load(host.url()).token, QString("sbd_tok"));
    // the restore's calls carry the token: the empty-server check, then the list through
    // its confirmation (the token and the confirm credential on the same request)
    js.evaluate("var probeErr = 'x'; function probeCb(e) { probeErr = (e === null ? '' : String(e)); }");
    backend.requestAt(host.url(), "GET", "/backup", {}, js.globalObject().property("probeCb"));
    for (int i = 0; i < 200 && js.globalObject().property("probeErr").toString() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(js.globalObject().property("probeErr").toString(), QString());
    js.evaluate("var listErr = 'x', listStatus = -1, listData = null;"
                "function listCb(e, d, s) { listErr = (e === null ? '' : String(e)); listStatus = s; listData = d; }");
    backend.requestConfirmedAt(host.url(), "POST", "/restore/list",
                               QVariantMap{{"endpoint", "http://127.0.0.1:9000"}, {"bucket", "backups"}},
                               "List the backup archives", js.globalObject().property("listCb"));
    for (int i = 0; i < 200 && !backend.confirmWaiting() && js.globalObject().property("listErr").toString() == "x"; ++i)
        QTest::qWait(50);
    QVERIFY2(backend.confirmWaiting(), "the 409 hold opens the confirm wait");
    backend.confirmWithSecret("right-secret");
    for (int i = 0; i < 200 && js.globalObject().property("listErr").toString() == "x"; ++i)
        QTest::qWait(50);
    QVERIFY(!backend.confirmWaiting());
    QCOMPARE(js.globalObject().property("listErr").toString(), QString());
    QCOMPARE(js.globalObject().property("listStatus").toInt(), 200);
    QCOMPARE(js.evaluate("listData && listData.length ? String(listData[0]) : ''").toString(),
             QString("switchboard-20261216T000000Z-s1-1.7.0.sbbk"));
    // "on this computer": the claim comes from this computer's secret file, no typing
    DeviceToken::remove(host.url());
    js.evaluate("claimErr = 'x'");
    backend.claimHere(host.url(), js.globalObject().property("claimCb"));
    for (int i = 0; i < 200 && claimErr() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(claimErr(), QString());
    QCOMPARE(DeviceToken::load(host.url()).token, QString("sbd_tok"));
}

// The token file's lock is held from before the read until the write has landed: while
// another writer holds it, a save (or a remove) writes nothing — before, the lock was a
// local released as lockForWrite() returned, taken after the file had been read.
void SwitchboardTests::deviceTokenLockHeldAcrossWrite() {
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restore = qScopeGuard([&] { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); });
    DeviceToken::Record r;
    r.token = "sbd_one";
    r.scope = "owner";
    r.caps = QStringList{"approve"};
    QVERIFY(DeviceToken::save("http://a:1", r));
    QCOMPARE(DeviceToken::load("http://a:1").caps, QStringList{"approve"}); // (the caps are kept with the record)
    {
        QLockFile other(DeviceToken::lockPath()); // (another instance mid-write)
        QVERIFY(other.tryLock(0));
        r.token = "sbd_two";
        QVERIFY(!DeviceToken::save("http://b:1", r));
        QVERIFY(!DeviceToken::remove("http://a:1"));
        QVERIFY(!DeviceToken::load("http://b:1").valid());
        QCOMPARE(DeviceToken::load("http://a:1").token, QString("sbd_one"));
    }
    QVERIFY(DeviceToken::save("http://b:1", r)); // (released: the write goes through, the other record stays)
    QCOMPARE(DeviceToken::load("http://b:1").token, QString("sbd_two"));
    QCOMPARE(DeviceToken::load("http://a:1").token, QString("sbd_one"));
}

// A credential copy leaves the clipboard on time even after the pane cleared the button's
// text (the usual flow: copy, close Settings, paste elsewhere) — the expiry keeps the text
// copied, not the button's text when the timer fires. Something copied since stays.
void SwitchboardTests::credentialCopyExpiresAfterThePaneClears() {
    Clipboard clipboard;
    QmlHarness h(400, 200);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    QVERIFY2(h.load("import QtQuick\nItem { id: root; objectName: \"root\"; property string shown: \"sbd_secret1\";"
                    " CopyButton { objectName: \"copyBtn\"; text: root.shown; expires: 200 } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *btn = h.find("copyBtn");
    QVERIFY(btn);
    QVERIFY(QMetaObject::invokeMethod(btn, "copy"));
    if (QGuiApplication::clipboard()->text() != "sbd_secret1")
        QSKIP("this platform has no clipboard to test with");
    h.view.rootObject()->setProperty("shown", QString()); // (the pane clears the shown credential)
    QTRY_COMPARE_WITH_TIMEOUT(QGuiApplication::clipboard()->text(), QString(), 3000);
    // (copied over meanwhile: the newer text is the user's, and stays)
    h.view.rootObject()->setProperty("shown", QString("sbd_secret2"));
    QVERIFY(QMetaObject::invokeMethod(btn, "copy"));
    clipboard.copy("something else");
    QTest::qWait(600);
    QCOMPARE(QGuiApplication::clipboard()->text(), QString("something else"));
}

// The restore's .sbvk loader reads the file the Qt 6 FileDialog picked (selectedFile):
// before, it read the Qt 5 dialog's fileUrl/fileName, which threw, and nothing loaded.
void SwitchboardTests::sbvkLoaderReadsTheSelectedFile() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = dir.path() + "/my vault.sbvk";
    const QByteArray content = "{\n  \"format\": \"sbvk1\",\n  \"keys\": [\n    {\"id\": \"k1\", \"key\": \"AAAA\"}\n  ]\n}\n";
    {
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(content);
    }
    QmlHarness h(700, 900);
    QVERIFY2(h.load("import QtQuick\nItem { RestoreFlow { objectName: \"flow\"; width: 640 } }"), qPrintable(h.warnings.join("\n")));
    QObject *flow = h.find("flow");
    QVERIFY(flow);
    QObject *dlg = h.find("flowSbvkDialog");
    QVERIFY(dlg);
    QVERIFY(dlg->setProperty("selectedFile", QUrl::fromLocalFile(file)));
    QVERIFY(QMetaObject::invokeMethod(dlg, "accepted"));
    QCOMPARE(flow->property("vaultFileText").toString(), QString::fromUtf8(content));
    QCOMPARE(flow->property("vaultFile").toString(), QString("my vault.sbvk"));
    QCOMPARE(flow->property("err").toString(), QString());
    for (const QString &w : std::as_const(h.warnings))
        QVERIFY2(!w.contains("ReferenceError"), qPrintable(w));
    // (a file that can't be read is "" — the loader says so in words; the dialog itself
    //  won't take a missing file as its selection, so the reader is asked directly)
    QVERIFY(h.backend.readTextFile(QUrl::fromLocalFile(dir.path() + "/missing.sbvk").toString()).isEmpty());
}

// An app that never paired, on a server from before core dropped the grace mode: the pair gate
// is up, and a burst of 401s asks /whoami again once.
// The admin reads aren't even sent for an unpaired app, and the backups wizard hears why in
// words, not "pair_required".
void SwitchboardTests::unpairedAppAsksNoAdminRoute() {
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir cfg; // (a token file of this test's own: no other test's record for a reused port)
    QVERIFY(cfg.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restoreCfg = qScopeGuard([&] { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); });
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/whoami") {
            body = R"({"version":"1.0.0","api":2,"api_min":1,"arch":"amd64","security":{"mode":"grace","claimed":true,"grace_until":1000,"grace_expired":true}})";
            return true;
        }
        if (r.path.startsWith("/auth/") || r.path == "/vault") {
            status = 401;
            body = R"({"error":"pair_required","detail":"this server needs a paired device"})";
            return true;
        }
        return false;
    };
    Backend backend(host.url());
    backend.loadServer();
    for (int i = 0; i < 200 && backend.m_server.isEmpty(); ++i)
        QTest::qWait(50);
    QVERIFY(!backend.m_server.isEmpty());
    QCOMPARE(backend.m_securityGate, QString("pair"));
    // the pane and the wizard ask: nothing goes out
    bool answered = false;
    QJSEngine js;
    backend.setEngine(&js);
    js.evaluate("var asked = false; function whenDone() { asked = true; }");
    backend.loadSecurityData(js.globalObject().property("whenDone"));
    QVERIFY(js.globalObject().property("asked").toBool());
    QTest::qWait(300);
    QCOMPARE(host.count("GET", "/auth/audit"), 0);
    QCOMPARE(host.count("GET", "/auth/devices"), 0);
    QCOMPARE(host.count("GET", "/vault"), 0);
    QVERIFY(!backend.vaultLoaded());
    QVERIFY(!backend.vaultError().isEmpty());
    QVERIFY2(!backend.vaultError().contains("pair_required"), qPrintable(backend.vaultError()));
    // an admin route asked anyway (three at once): /whoami again, once
    const int whoamis = host.count("GET", "/whoami");
    for (int i = 0; i < 3; ++i)
        backend.call("GET", "/auth/audit", {}, [&answered](const QString &, const QVariant &) { answered = true; });
    for (int i = 0; i < 100 && host.count("GET", "/whoami") == whoamis; ++i)
        QTest::qWait(50);
    QTest::qWait(700);
    QVERIFY(answered);
    QCOMPARE(host.count("GET", "/whoami"), whoamis + 1);
    QCOMPARE(backend.m_securityGate, QString("pair"));
}

// /whoami names this app's own device (security.device): its scope, name and caps follow
// the server at every /whoami — an Owner's promotion opens the Owner's surface without
// pairing again, a demotion closes it — and the token file keeps the new word. The
// Operator's notify (serverChanged) fires when the scope moves.
void SwitchboardTests::whoamiCarriesThisDevicesScope() {
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir cfg; // (a token file of this test's own: no other test's record for a reused port)
    QVERIFY(cfg.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restoreCfg = qScopeGuard([&] { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); });
    MockGitHost host;
    DeviceToken::Record rec;
    rec.token = "sbd_dev";
    rec.deviceId = "dev1";
    rec.name = "box";
    rec.scope = "device";
    QVERIFY(DeviceToken::save(host.url(), rec));
    QString scope = "device";
    bool sayDevice = true;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path == "/whoami") {
            body = sayDevice ? QString(R"({"version":"1.0.0","api":2,"api_min":1,"arch":"amd64","security":{"mode":"enforced","claimed":true,"device":{"id":"dev1","name":"box2","scope":"%1","caps":["approve"]}}})")
                                   .arg(scope)
                                   .toUtf8()
                             : QByteArray(R"({"version":"1.0.0","api":2,"api_min":1,"arch":"amd64","security":{"mode":"enforced","claimed":true}})");
            return true;
        }
        return false;
    };
    Backend backend(host.url());
    QCOMPARE(backend.deviceScope(), QString("device"));
    QVERIFY(!backend.ownerSurface());
    QSignalSpy server(&backend, &Backend::serverChanged);
    scope = "owner"; // (an Owner promoted this device)
    backend.loadServer();
    for (int i = 0; i < 200 && backend.deviceScope() != "owner"; ++i)
        QTest::qWait(50);
    QCOMPARE(backend.deviceScope(), QString("owner"));
    QCOMPARE(backend.deviceName(), QString("box2"));
    QVERIFY(backend.ownerSurface());
    QVERIFY(server.count() >= 1);
    const DeviceToken::Record kept = DeviceToken::load(host.url());
    QCOMPARE(kept.scope, QString("owner"));
    QCOMPARE(kept.caps, QStringList{"approve"});
    QCOMPARE(kept.token, QString("sbd_dev")); // (the token itself is untouched)
    // demoted: the surface closes
    scope = "device";
    backend.whoamiAgain();
    for (int i = 0; i < 200 && backend.deviceScope() != "device"; ++i)
        QTest::qWait(50);
    QVERIFY(!backend.ownerSurface());
    QCOMPARE(DeviceToken::load(host.url()).scope, QString("device"));
    // a server that doesn't name the device leaves the record as it was
    sayDevice = false;
    backend.whoamiAgain();
    QTest::qWait(500);
    QCOMPARE(backend.deviceScope(), QString("device"));
    // pairing changes the scope at once: the Operator's notify fires then too, not only at /whoami
    const int before = server.count();
    backend.keepToken(host.url(), QVariantMap{{"token", "sbd_new"}, {"device", QVariantMap{{"id", "dev2"}, {"name", "box"}, {"scope", "owner"}}}});
    QVERIFY(backend.ownerSurface());
    QCOMPARE(server.count(), before + 1);
}

// Sign out revokes this device's own token on the server first (POST
// /auth/devices/{self}/revoke), then drops it. The server keeps its last Owner (409
// last_owner): the token stays and its words show. A refusal or no answer keeps the token
// and says which, so the pane offers forgetting it here only — explicitly.
void SwitchboardTests::signOutRevokesThisDeviceFirst() {
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir cfg; // (a token file of this test's own: no other test's record for a reused port)
    QVERIFY(cfg.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restoreCfg = qScopeGuard([&] { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); });
    MockGitHost host;
    DeviceToken::Record rec;
    rec.token = "sbd_me";
    rec.deviceId = "dev1";
    rec.name = "box";
    rec.scope = "owner";
    QVERIFY(DeviceToken::save(host.url(), rec));
    int mode = 1; // 1: the last Owner, 2: refused, 0: revoked
    QString auth;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "POST" && r.path == "/auth/devices/dev1/revoke") {
            auth = r.headers.value("Authorization");
            if (mode == 1) {
                status = 409;
                body = R"({"error":"last_owner","detail":"This is the only Owner device left."})";
            } else if (mode == 2) {
                status = 403;
                body = R"({"error":"this needs an Owner device"})";
            } else {
                body = R"({"ok":true})";
            }
            return true;
        }
        return false;
    };
    QJSEngine js;
    Backend backend(host.url());
    backend.setEngine(&js);
    js.evaluate("var e = 'x', k = ''; function cb(err, kind) { e = (err === null ? '' : String(err)); k = String(kind); }");
    auto e = [&] { return js.globalObject().property("e").toString(); };
    auto k = [&] { return js.globalObject().property("k").toString(); };
    backend.signOut(js.globalObject().property("cb"));
    for (int i = 0; i < 200 && e() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(e(), QString("This is the only Owner device left."));
    QCOMPARE(k(), QString("last_owner"));
    QCOMPARE(auth, QString("Bearer sbd_me"));
    QVERIFY(backend.paired());
    QCOMPARE(DeviceToken::load(host.url()).token, QString("sbd_me"));
    mode = 2;
    js.evaluate("e = 'x'; k = '';");
    backend.signOut(js.globalObject().property("cb"));
    for (int i = 0; i < 200 && e() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(k(), QString("refused"));
    QVERIFY(backend.paired()); // (kept: forgetting it here only is the user's explicit choice)
    mode = 0;
    js.evaluate("e = 'x'; k = '';");
    backend.signOut(js.globalObject().property("cb"));
    for (int i = 0; i < 200 && e() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(e(), QString());
    QVERIFY(!backend.paired());
    QVERIFY(!DeviceToken::load(host.url()).valid());
    // no server to ask: the token stays, and the answer says so
    DeviceToken::Record far = rec;
    far.token = "sbd_far";
    QVERIFY(DeviceToken::save("http://127.0.0.1:1", far));
    Backend offline("http://127.0.0.1:1");
    offline.setEngine(&js);
    js.evaluate("e = 'x'; k = '';");
    offline.signOut(js.globalObject().property("cb"));
    for (int i = 0; i < 200 && e() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(k(), QString("unreachable"));
    QVERIFY(offline.paired());
    QCOMPARE(DeviceToken::load("http://127.0.0.1:1").token, QString("sbd_far"));
    offline.forgetDevice(); // (the explicit local-only way)
    QVERIFY(!offline.paired());
    QVERIFY(!DeviceToken::load("http://127.0.0.1:1").valid());
}

// A token an Owner revoked is refused 401 device_revoked: the app drops it and
// the pair gate stands until it pairs again (the pair request carries no dead token).
// Another server's stored token (the restore flow's) goes when that server says so.
void SwitchboardTests::revokedDeviceStaysGatedUntilPaired() {
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir cfg; // (a token file of this test's own: no other test's record for a reused port)
    QVERIFY(cfg.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restoreCfg = qScopeGuard([&] { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); });
    MockGitHost host;
    DeviceToken::Record rec;
    rec.token = "sbd_old";
    rec.deviceId = "dev1";
    rec.name = "box";
    rec.scope = "owner";
    QVERIFY(DeviceToken::save(host.url(), rec));
    bool revoked = false;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path == "/whoami") {
            body = R"({"version":"1.0.0","api":2,"api_min":1,"arch":"amd64","security":{"mode":"grace","claimed":true}})";
            return true;
        }
        if (r.method == "POST" && r.path == "/auth/pair") {
            if (!r.headers.value("Authorization").isEmpty()) {
                status = 401;
                body = R"({"error":"device_revoked"})";
                return true;
            }
            status = 201;
            body = R"({"device":{"id":"dev2","name":"box","scope":"device"},"token":"sbd_new"})";
            return true;
        }
        if (r.headers.value("Authorization") == "Bearer sbd_old" && revoked) {
            status = 401;
            body = R"({"error":"device_revoked"})";
            return true;
        }
        return false;
    };
    Backend backend(host.url());
    backend.loadServer();
    for (int i = 0; i < 200 && backend.m_server.isEmpty(); ++i)
        QTest::qWait(50);
    QVERIFY(backend.m_securityGate.isEmpty());
    revoked = true; // (an Owner revoked this device)
    backend.call("GET", "/connections", {}, [](const QString &, const QVariant &) {});
    for (int i = 0; i < 200 && backend.m_securityGate != "pair"; ++i)
        QTest::qWait(50);
    QCOMPARE(backend.m_securityGate, QString("pair"));
    QVERIFY(!backend.paired());
    QVERIFY(!DeviceToken::load(host.url()).valid());
    backend.whoamiAgain();
    QTest::qWait(600);
    QCOMPARE(backend.m_securityGate, QString("pair"));
    QJSEngine js;
    backend.setEngine(&js);
    js.evaluate("var pairErr = 'x'; function pairCb(e) { pairErr = (e === null ? '' : String(e)); }");
    backend.pairWithCode("ABCD2345", js.globalObject().property("pairCb"));
    for (int i = 0; i < 200 && js.globalObject().property("pairErr").toString() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(js.globalObject().property("pairErr").toString(), QString());
    QCOMPARE(DeviceToken::load(host.url()).token, QString("sbd_new"));
    for (int i = 0; i < 200 && !backend.m_securityGate.isEmpty(); ++i)
        QTest::qWait(50);
    QVERIFY2(backend.m_securityGate.isEmpty(), qPrintable(backend.m_securityGate));
    // another server's stored token: dropped on its server's device_revoked
    MockGitHost other;
    other.custom = [](const MockGitHost::Req &, int &status, QByteArray &body) {
        status = 401;
        body = R"({"error":"device_revoked"})";
        return true;
    };
    DeviceToken::Record far = rec;
    far.token = "sbd_far";
    QVERIFY(DeviceToken::save(other.url(), far));
    js.evaluate("var atErr = 'x'; function atCb(e) { atErr = (e === null ? '' : String(e)); }");
    backend.requestAt(other.url(), "GET", "/backup", {}, js.globalObject().property("atCb"));
    for (int i = 0; i < 200 && js.globalObject().property("atErr").toString() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(js.globalObject().property("atErr").toString(), QString("device_revoked"));
    QVERIFY(!DeviceToken::load(other.url()).valid());
    QCOMPARE(DeviceToken::load(host.url()).token, QString("sbd_new")); // (the app's own server's token is not touched)
}

// A Device-scope app that opens the Owner's places asks /whoami again: promoted meanwhile,
// its scope follows, and the Security lists are read for real (not the Device's empty answer).
void SwitchboardTests::promotedDeviceReadsTheOwnersListsOnOpening() {
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restoreCfg = qScopeGuard([&] { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); });
    MockGitHost host;
    QString scope = "device";
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "GET" && r.path == "/whoami") {
            body = QJsonDocument(QJsonObject{
                {"version", "1.9.1"}, {"api", 2}, {"api_min", 1},
                {"security", QJsonObject{{"mode", "enforced"}, {"claim_available", false},
                                         {"device", QJsonObject{{"id", "dev1"}, {"name", "box"}, {"scope", scope}, {"caps", QJsonArray{}}}}}}}).toJson();
            return true;
        }
        if (r.method == "GET" && r.path == "/auth/devices") {
            body = R"([{"id":"dev1","name":"box","scope":"owner"},{"id":"dev2","name":"laptop","scope":"owner"}])"; // (core's shape: the array itself)
            return true;
        }
        if (r.method == "GET" && (r.path == "/auth/audit" || r.path == "/auth/confirmations" || r.path == "/vault")) {
            body = r.path == "/vault" ? QByteArray(R"({"key_id":"k1","retired_keys":[],"old_keys":0})") : QByteArray("[]");
            return true;
        }
        Q_UNUSED(status);
        return false;
    };
    QVERIFY(DeviceToken::save(host.url(), {"sbd_" + QString(64, QChar('b')), "dev1", "box", "device", {}}));
    QJSEngine js;
    Backend backend(host.url());
    backend.setEngine(&js);
    backend.loadServer();
    for (int i = 0; i < 200 && backend.securityMode().isEmpty(); ++i)
        QTest::qWait(50);
    QCOMPARE(backend.deviceScope(), QString("device"));
    backend.loadSecurityData(); // (a Device: nothing of the Owner's is asked for)
    QCOMPARE(host.count("GET", "/auth/devices"), 0);
    scope = "owner"; // (an Owner promoted it meanwhile)
    backend.loadSecurityData(); // (opening Security again: /whoami is asked, the scope follows)
    for (int i = 0; i < 200 && host.count("GET", "/auth/devices") == 0; ++i)
        QTest::qWait(50);
    QCOMPARE(backend.deviceScope(), QString("owner"));
    QVERIFY(host.count("GET", "/auth/devices") >= 1);
    QCOMPARE(DeviceToken::load(host.url()).scope, QString("owner")); // (kept for the next start)
    for (int i = 0; i < 200 && backend.securityDevices().size() != 2; ++i)
        QTest::qWait(50);
    QCOMPARE(backend.securityDevices().size(), 2); // (the Owner's list, read for real)
    for (int i = 0; i < 200 && !backend.vaultLoaded(); ++i)
        QTest::qWait(50);
    QVERIFY(backend.vaultLoaded());
    // demoted again: the Owner's lists leave with the scope — nothing of them keeps showing
    scope = "device";
    backend.whoamiAgain();
    for (int i = 0; i < 200 && backend.deviceScope() != "device"; ++i)
        QTest::qWait(50);
    QCOMPARE(backend.deviceScope(), QString("device"));
    QVERIFY(backend.securityDevices().isEmpty());
    QVERIFY(backend.securityAudit().isEmpty());
    QVERIFY(!backend.vaultLoaded());
    QVERIFY(backend.vaultStatus().isEmpty());
}

// A vault key export counts once the file is written: the app acknowledges it with the
// file's key_id and created (POST /vault/export/ack), and the server's status comes back
// with it. An export the server has since replaced is refused export_stale, in words.
void SwitchboardTests::vaultExportIsAcknowledgedOnceWritten() {
    MockGitHost host;
    bool stale = false;
    QJsonObject acked;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "POST" && r.path == "/vault/export/ack") {
            acked = r.body;
            if (stale) {
                status = 409;
                body = R"({"error":"export_stale","detail":"A newer export was prepared: export again."})";
                return true;
            }
            body = R"({"key_id":"k1","exported_at":1893456000000,"retired_keys":[],"old_keys":0})";
            return true;
        }
        return false;
    };
    QJSEngine js;
    Backend backend(host.url());
    backend.setEngine(&js);
    js.evaluate("var ackErr = 'x'; function ackCb(e) { ackErr = (e === null ? '' : String(e)); }"
                "var file = {key_id: 'k1', created: 1893456000123, keys: []};");
    backend.ackVaultExport(QVariant::fromValue(js.globalObject().property("file")), js.globalObject().property("ackCb"));
    for (int i = 0; i < 200 && js.globalObject().property("ackErr").toString() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(js.globalObject().property("ackErr").toString(), QString());
    QCOMPARE(acked.value("key_id").toString(), QString("k1"));
    QCOMPARE(qint64(acked.value("created").toDouble()), qint64(1893456000123));
    QCOMPARE(backend.vaultStatus().value("exported_at").toLongLong(), qint64(1893456000000));
    stale = true;
    js.evaluate("ackErr = 'x';");
    backend.ackVaultExport(QVariant::fromValue(js.globalObject().property("file")), js.globalObject().property("ackCb"));
    for (int i = 0; i < 200 && js.globalObject().property("ackErr").toString() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(js.globalObject().property("ackErr").toString(), QString("A newer export was prepared: export again."));
    // (a server without the route counts nothing: the app says so, never a quiet "saved")
    host.custom = [](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.path != "/vault/export/ack")
            return false;
        status = 404;
        body = R"({"error":"not found"})";
        return true;
    };
    js.evaluate("ackErr = 'x';");
    backend.ackVaultExport(QVariant::fromValue(js.globalObject().property("file")), js.globalObject().property("ackCb"));
    for (int i = 0; i < 200 && js.globalObject().property("ackErr").toString() == "x"; ++i)
        QTest::qWait(50);
    QVERIFY(!js.globalObject().property("ackErr").toString().isEmpty());
}

// Claiming (or pairing) another server — the Welcome restore's target — while the app's own
// server is down: the claim goes to the target, checked on its own route, and the own
// server's state (unchecked, unreachable) neither fails it nor is touched by it.
void SwitchboardTests::claimAtAnotherServerWhileOwnIsDown() {
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    QTemporaryDir cfg; // (a token file of this test's own: no other test's record for a reused port)
    QVERIFY(cfg.isValid());
    qputenv("XDG_CONFIG_HOME", cfg.path().toUtf8());
    const auto restoreCfg = qScopeGuard([&] { oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig); });
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (r.method == "POST" && r.path == "/auth/claim") {
            status = 201;
            body = R"({"device":{"id":"dev1","name":"box","scope":"owner"},"token":"sbd_tok"})";
            return true;
        }
        return false;
    };
    // (an old token for the target, from before its restore: it has nothing to say to the claim)
    QVERIFY(DeviceToken::save(host.url(), {"sbd_" + QString(64, QChar('a')), "devOld", "old box", "owner", {}}));
    QJSEngine js;
    Backend backend("http://127.0.0.1:1");
    backend.setEngine(&js);
    backend.m_baseChecked = false; // (the own server's check never landed: it is down)
    backend.m_error = "The server at 127.0.0.1:1 can't be reached.";
    js.evaluate("var claimErr = 'x'; function claimCb(e) { claimErr = (e === null ? '' : String(e)); }");
    backend.claimServerAt(host.url(), "boot-secret", js.globalObject().property("claimCb"));
    for (int i = 0; i < 200 && js.globalObject().property("claimErr").toString() == "x"; ++i)
        QTest::qWait(50);
    QCOMPARE(js.globalObject().property("claimErr").toString(), QString());
    QCOMPARE(host.count("POST", "/auth/claim"), 1);
    for (const auto &r : host.log)
        if (r.path == "/auth/claim")
            QVERIFY(r.headers.value("Authorization").isEmpty()); // (a claim makes a new identity: no token rides it)
    QCOMPARE(DeviceToken::load(host.url()).token, QString("sbd_tok"));
    QCOMPARE(backend.m_error, QString("The server at 127.0.0.1:1 can't be reached.")); // (the own server's state: untouched)
    QVERIFY(!backend.paired()); // (the token is the target's, not the app's own server's)
}
