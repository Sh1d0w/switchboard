#include "switchboard_tests.h"

// Versions order as swbctl's release.Compare (switchboard-core: internal/release/semver_test.go, ported): SemVer
// precedence, the builds from before the split by their commit count, nothing else.
void SwitchboardTests::semverOrders() {
    auto word = [](const QString &a, const QString &b) {
        bool ok = false;
        const int c = SemVer::compare(a, b, &ok);
        return !ok ? QString("unknown") : c < 0 ? QString("older") : c > 0 ? QString("newer") : QString("same");
    };
    for (const auto &[a, b, want] : std::initializer_list<std::tuple<const char *, const char *, const char *>>{
             {"0.2.0", "0.2.0", "same"}, {"0.2.1", "0.2.0", "newer"}, {"0.2.0", "0.10.0", "older"}, {"0.2.0-rc.1", "0.2.0", "older"},
             {"0.2.1-dev.5+g1a2b3c4", "0.2.0", "newer"}, {"0.2.1-dev.5+g1a2b3c4", "0.2.1", "older"},
             {"0.2.1-dev.5+g1a2b3c4", "0.2.1-dev.12+gabcdef0", "older"}, {"0.2.0-rc.1.dev.3+g1", "0.2.0-rc.1", "newer"},
             {"0.2.0+build.1", "0.2.0+build.2", "same"}, {"0.2.0-alpha", "0.2.0-1", "newer"}, {"v0.2.0", "0.2.0", "same"},
             {"0.1.0.r142.g1e276b0", "0.1.0.r9.gabcdef0", "newer"}, {"0.1.0.r142.g1e276b0.dirty", "0.2.0", "older"},
             {"0.2.0", "0.1.0.r900.g1e276b0", "newer"}, {"dev", "0.2.0", "unknown"}, {"none", "0.2.0", "unknown"},
             {"0.2", "0.2.0", "unknown"}, {"01.2.3", "1.2.3", "unknown"}, {"0.2.0-alpha.-1", "0.2.0-alpha.1", "newer"},
             {"0.2.0-rc.10", "0.2.0-rc.9", "newer"}, {"0.2.0-rc.99999999999999999999", "0.2.0-rc.100000000000000000000", "older"},
             {"0.2.0-alpha", "0.2.0-alpha.1", "older"}, {"0.2.0-beta", "0.2.0-alpha.9", "newer"}})
        QVERIFY2(word(a, b) == want, qPrintable(QString("%1 vs %2: %3, want %4").arg(a, b, word(a, b), want)));
    for (const char *bad : {"0.2.0-DEV", "0.2.0-Rc.1", "0.2.0-rc.01", "0.2.0-", "0.2.0-rc..1", "0.2.0+", "0.2.0+a..b", "0.2.0+G1", "00.2.0",
                            "0.2.0-rc.1+", "0.2.0-r€", "1.2.3.4", "0.1.0.r+5.gabc"})
        QVERIFY2(word(bad, bad) == "unknown", bad);
    for (const char *good : {"0.2.0", "0.2.0-rc.1", "0.2.0-0", "0.2.0-x-y.7", "0.2.1-dev.5+g1a2b3c4.dirty", "0.2.0+007", "0.2.0-rc.r5"})
        QVERIFY2(word(good, good) == "same", good);
    QCOMPARE(word("0.2.0-rc.r5", "0.2.0"), QString("older")); // (a pre-release, never an r-number build)
    const QMap<QString, bool> dev{{"dev", true}, {"0.2.1-dev.5+g1a2b3c4", true}, {"0.2.1-dev.5+g1a2b3c4.dirty", true}, {"0.2.0-rc.1.dev.3+g1a2b3c4", true},
                                  {"0.2.0", false}, {"0.2.0-rc.1", false}, {"0.2.0+local", false}, {"0.2.0-rc.r5", false}, {"0.2.0-DEV", false},
                                  {"0.1.0.r976.g97a78e4", false}, {"", false}, {"garbage", false}, {" dev", false}, {"v0.2.1-dev.1+g1", false},
                                  {"0.2.0-devel", false}, {"0.2.0-x.dev2", false}};
    for (auto it = dev.cbegin(); it != dev.cend(); ++it)
        QVERIFY2(SemVer::isDev(it.key()) == it.value(), qPrintable(it.key()));
    QVERIFY(SemVer::isRelease("0.2.0") && SemVer::isRelease("1.10.3-rc.1"));
    for (const char *pre : {"1.0.0-rc.1", "1.0.1-dev.5+g1a2b3c4", "1.0.0-0"})
        QVERIFY2(SemVer::isPrerelease(pre), pre);
    for (const char *no : {"1.0.0", "1.0.0+local", "0.1.0.r976.g97a78e4", "dev", "", "1.0"})
        QVERIFY2(!SemVer::isPrerelease(no), no);
    // a release server moves to a pre-release only when asked to: the app asks when its pin is one
    QCOMPARE(QJsonObject::fromVariantMap(Backend::serverUpdateBody("1.0.0", "ab12", {})), (QJsonObject{{"version", "1.0.0"}, {"binary_sha256", "ab12"}}));
    QCOMPARE(QJsonObject::fromVariantMap(Backend::serverUpdateBody("1.0.0-rc.1", "ab12", "sig")),
             (QJsonObject{{"version", "1.0.0-rc.1"}, {"prerelease", true}, {"binary_sha256", "ab12"},
                          {"sig_sha256", "a543997d84f12798350c09bdef2cdb171bf41ed3e4a5f808af2feb0c56263009"}}));
    for (const char *no : {"0.2.1-dev.5+g1a2b3c4", "0.2.0+b", "v0.2.0", "0.1.0.r9.gabc", "dev", "0.2.0/x", ""})
        QVERIFY2(!SemVer::isRelease(no), no);
}

// The app's API levels against the server's range (versions.md, "Desktop ↔ server"), and
// against the contract the release ships (compat.json, vendored by bin/bump-swbctl).
void SwitchboardTests::apiLevelsCompare() {
    QCOMPARE(Backend::compareApi(2, 1, 2, 1), QString("same"));
    QCOMPARE(Backend::compareApi(2, 1, 3, 1), QString("app-older"));
    QCOMPARE(Backend::compareApi(2, 1, 3, 3), QString("app-too-old"));
    QCOMPARE(Backend::compareApi(2, 1, 1, 1), QString("server-older"));
    QCOMPARE(Backend::compareApi(3, 2, 1, 1), QString("server-too-old"));
    QCOMPARE(Backend::compareApi(2, 1, 2, QVariant()), QString("same")); // (no api_min: api_min = api)
    QCOMPARE(Backend::compareApi(2, 1, 3, QVariant()), QString("app-too-old"));
    QCOMPARE(Backend::compareApi(2, 1, QVariant(), QVariant()), QString()); // (a server from before the levels)
    QCOMPARE(Backend::compareApi(2, 1, QString("x"), 1), QString());
    // no level is 0 or below: no comparison, as without one (Android's rule too)
    QCOMPARE(Backend::compareApi(2, 1, 0, 0), QString());
    QCOMPARE(Backend::compareApi(2, 1, 0, QVariant()), QString());
    QCOMPARE(Backend::compareApi(2, 1, -1, 1), QString());
    QCOMPARE(Backend::compareApi(2, 1, QString("0"), 1), QString());
    // a present api_min is taken as given, 0 included (only a missing one means api_min = api)
    QCOMPARE(Backend::compareApi(2, 1, 3, 0), QString("app-older"));
    QCOMPARE(Backend::compareApi(2, 1, 1, 0), QString("server-older"));
    QCOMPARE(Backend::compareApi(2, 1, 3, QString("0")), QString("app-older"));
    QCOMPARE(Backend::compareApi(2, 1, 3, QVariant()), QString("app-too-old")); // (missing: 3)
    QFile f(FIXTURES "/compat.json");
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonObject c = QJsonDocument::fromJson(f.readAll()).object();
    const int api = c.value("api").toInt(), apiMin = c.value("api_min").toInt();
    QVERIFY(api >= 1 && apiMin >= 1);
    // the pinned release's server works with this app, and this app with it
    QCOMPARE(Backend::compareApi(Backend::clientApi, Backend::clientApiMin, api, apiMin), QString("same"));
    QVERIFY(Backend::clientApiMin <= Backend::clientApi);
    QVERIFY(Backend::clientApi <= c.value("clients").toObject().value("desktop").toObject().value("released_api").toInt() || Backend::clientApi <= api);
    QCOMPARE(c.value("setup_schema").toInt(), 1); // (what HostSetup reads)
    const QJsonArray whoami = c.value("keys").toObject().value("whoami").toArray();
    for (const char *k : {"api", "api_min", "arch", "updatable", "version"}) // (what the app reads)
        QVERIFY2(whoami.contains(QString(k)), k);
    // the fixtures are the pinned release's
    QFile v(FIXTURES "/VERSION");
    QVERIFY(v.open(QIODevice::ReadOnly));
    QCOMPARE(Swbctl::compiledLock().version, QString::fromUtf8(v.readAll()).trimmed());
}

// swbctl.lock: a pinned release with every CPU's hash, or why not (the app then runs nothing).
void SwitchboardTests::swbctlLockParses() {
    const QByteArray sum(64, 'a');
    auto l = Swbctl::parseLock(R"({"version":"0.9.0","repo":"o/r","assets":{"swbctl-linux-amd64":{"sha256":")" + sum + R"(","size":5}}})");
    QVERIFY2(l.problem.isEmpty(), qPrintable(l.problem));
    QCOMPARE(l.version, QString("0.9.0"));
    QCOMPARE(l.assets.value("swbctl-linux-amd64").size, 5);
    QVERIFY(!Swbctl::parseLock("not json").problem.isEmpty());
    QVERIFY(!Swbctl::parseLock(R"({"version":"0.9.0","repo":"o/r","assets":{"swbctl-linux-amd64":{"sha256":"AB","size":5}}})").problem.isEmpty());
    QVERIFY(!Swbctl::parseLock(R"({"version":"0.9.1-dev.1+g1","repo":"o/r","assets":{"swbctl-linux-amd64":{"sha256":")" + sum + R"(","size":5}}})").problem.isEmpty());
    QVERIFY(!Swbctl::parseLock(R"({"version":"0.9.0","repo":"o/r/../x","assets":{"swbctl-linux-amd64":{"sha256":")" + sum + R"(","size":5}}})").problem.isEmpty());
    QVERIFY(Swbctl::parseLock(R"({"version":"0.9.0","repo":"o/r","assets":{}})").problem.contains("bin/bump-swbctl"));
    { // the lock this app carries (as bin/bump-swbctl writes it): a release, and either every hash or the reason why not
        QFile f(":/swbctl.lock");
        QVERIFY(f.open(QIODevice::ReadOnly));
        const auto shipped = Swbctl::parseLock(f.readAll());
        QVERIFY2(SemVer::isRelease(shipped.version), qPrintable(shipped.version));
        QVERIFY2(shipped.problem.isEmpty() || (shipped.assets.isEmpty() && shipped.problem.contains("bin/bump-swbctl")), qPrintable(shipped.problem));
    }
    // SB_RELEASE_TEST_URL: this computer only
    qputenv("SB_RELEASE_TEST_URL", "http://example.com:8000");
    QString err;
    auto s = Swbctl::defaultSource(&err);
    QVERIFY(!err.isEmpty() && !s.test && s.web == "https://github.com");
    qputenv("SB_RELEASE_TEST_URL", "http://127.0.0.1:9/");
    err.clear();
    s = Swbctl::defaultSource(&err);
    qunsetenv("SB_RELEASE_TEST_URL");
    QVERIFY(err.isEmpty() && s.test);
    QCOMPARE(s.web, QString("http://127.0.0.1:9"));
}

// Getting the pinned swbctl (swbctl.h): the release's public download, never with a token
// (none is ever read or sent); a redirect followed by hand (https only, at most 10); a release
// with no files there says so and offers a file to choose; the bytes checked against the lock
// before anything runs, then renamed into place; what's left of a broken or wrong download
// removed; a copy already there kept; a seed or a chosen file taken when it is the pinned one.
void SwitchboardTests::swbctlDownloads() {
    const QString arch = Swbctl::ownArch();
    if (arch.isEmpty())
        QSKIP("not an amd64 or arm64 computer");
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString dir = tmp.path() + "/bin", asset = "swbctl-linux-" + arch, target = dir + "/swbctl-0.9.0";
    const QByteArray good = "#!/bin/sh\necho '{\"version\":\"0.9.0\",\"api\":2,\"api_min\":1,\"setup_schema\":1}'\n";
    Swbctl::Lock lock;
    lock.version = "0.9.0";
    lock.repo = "o/r";
    lock.assets.insert(asset, Swbctl::Asset{QCryptographicHash::hash(good, QCryptographicHash::Sha256).toHex(), good.size()});
    ReleaseHost host;
    const QString pubDir = "/o/r/releases/download/v0.9.0/", pub = pubDir + asset;
    QByteArray manifest = testManifest("0.9.0", asset, good);
    auto fresh = [&](bool test = true) {
        auto sw = std::make_unique<Swbctl>();
        sw->setOverride({});
        sw->setLock(lock);
        sw->setDir(dir);
        sw->setSeeds({});
        sw->setSource(Swbctl::Source{host.url(), test});
        return sw;
    };
    auto serve = [&](const QByteArray &body, qint64 cut = -1) {
        host.handle = [=, &manifest](const ReleaseHost::Req &r) {
            if (r.path == pub)
                return ReleaseHost::Resp{200, body, {}, cut};
            if (r.path == pubDir + "manifest.json")
                return ReleaseHost::Resp{200, manifest, {}, -1};
            if (r.path == pubDir + "manifest.json.sig")
                return ReleaseHost::Resp{200, testSigLine(), {}, -1};
            return ReleaseHost::Resp{404, "{}", {}, -1};
        };
    };
    auto leftovers = [&] { return QDir(dir).entryList({"*.part"}, QDir::Files | QDir::Hidden); };

    // public: downloaded, checked, in place and runnable; no token sent
    serve(good);
    auto sw = fresh();
    QCOMPARE(ensureNow(*sw), QString());
    QCOMPARE(sw->program(), target);
    QCOMPARE(readFile(target), good);
    QVERIFY(QFileInfo(target).isExecutable());
    QVERIFY(leftovers().isEmpty());
    QCOMPARE(host.to(pub).size(), 1);
    QVERIFY(!host.to(pub).first().headers.contains("authorization"));
    QCOMPARE(sw->state(), QString("ready"));
    QVERIFY(sw->pinned());
    // the release's signature beside it, as `swbctl release fetch` writes swbctl.sig: setup
    // --here finds it beside the program, so it downloads nothing of its own
    {
        QByteArray m, line;
        QVERIFY(Swbctl::parseUpdateSig(readFile(target + ".sig"), &m, &line));
        QCOMPARE(m, manifest);
        QCOMPARE(line, testSigLine().trimmed());
        const QJsonObject o = QJsonDocument::fromJson(readFile(target + ".sig")).object();
        QStringList keys = o.keys();
        keys.sort();
        QCOMPARE(keys, (QStringList{"manifest", "signature"}));
        QCOMPARE(QByteArray::fromBase64(o.value("manifest").toString().toLatin1()), manifest);
    }
    QCOMPARE(host.to(pubDir + "manifest.json").size(), 1);
    QCOMPARE(host.to(pubDir + "manifest.json.sig").size(), 1);
    // asked again: the copy already there, nothing downloaded
    QCOMPARE(ensureNow(*sw), QString());
    QCOMPARE(ensureNow(*fresh()), QString());
    QCOMPARE(host.to(pub).size(), 1);

    // a changed copy is never run: replaced. Of the other versions, the previous pin (an
    // instance not restarted yet may run it) and a newer one (another app's) stay, older ones
    // go; .part files nobody wrote to for an hour go, fresh ones (another instance's) stay
    writeFile(target, QByteArray(good.size(), 'x'), true);
    writeFile(dir + "/swbctl-0.7.0", "older", true);
    writeFile(dir + "/swbctl-0.7.0.sig", "older");
    writeFile(dir + "/swbctl-0.8.0", "old", true);
    writeFile(dir + "/swbctl-0.8.0.sig", "old");
    writeFile(dir + "/swbctl-1.0.0", "newer", true);
    writeFile(dir + "/swbctl-0.6.0.sig", "its program is gone");
    writeFile(dir + "/swbctl-0.9.0.abc123.part", "half, long ago");
    {
        QFile stale(dir + "/swbctl-0.9.0.abc123.part");
        QVERIFY(stale.open(QIODevice::ReadWrite));
        QVERIFY(stale.setFileTime(QDateTime::currentDateTime().addSecs(-7200), QFileDevice::FileModificationTime));
    }
    writeFile(dir + "/swbctl-0.9.0.def456.part", "another instance's, now");
    QCOMPARE(ensureNow(*fresh()), QString());
    QCOMPARE(readFile(target), good);
    QCOMPARE(QDir(dir).entryList(QDir::Files),
             (QStringList{"swbctl-0.8.0", "swbctl-0.8.0.sig", "swbctl-0.9.0", "swbctl-0.9.0.def456.part", "swbctl-0.9.0.sig", "swbctl-1.0.0"}));
    QFile::remove(dir + "/swbctl-0.8.0");
    QFile::remove(dir + "/swbctl-0.8.0.sig");
    QFile::remove(dir + "/swbctl-1.0.0");
    QFile::remove(dir + "/swbctl-0.9.0.def456.part");
    QCOMPARE(host.to(pub).size(), 2);
    // a stale signature beside a good copy is replaced by the release's own, fetched again;
    // a lost one is fetched again too
    writeFile(target + ".sig", Swbctl::updateSig(testManifest("0.9.0", asset, "other"), testSigLine()));
    QCOMPARE(ensureNow(*fresh()), QString());
    QCOMPARE(readFile(target + ".sig"), Swbctl::updateSig(manifest, testSigLine()));
    QFile::remove(target + ".sig");
    QCOMPARE(ensureNow(*fresh()), QString());
    QCOMPARE(readFile(target + ".sig"), Swbctl::updateSig(manifest, testSigLine()));
    QFile::remove(target);
    QFile::remove(target + ".sig");

    // a release whose manifest doesn't name the pinned file: refused before the binary is fetched
    host.log.clear();
    manifest = testManifest("0.9.0", asset, "another build");
    QString err = ensureNow(*fresh());
    QVERIFY2(err.contains("doesn't name the file this app pins"), qPrintable(err));
    QVERIFY(host.to(pub).isEmpty());
    QVERIFY(!QFileInfo::exists(target) && !QFileInfo::exists(target + ".sig") && leftovers().isEmpty());
    manifest = testManifest("0.9.1", asset, good);
    err = ensureNow(*fresh());
    QVERIFY2(err.contains("for version 0.9.1, not 0.9.0"), qPrintable(err));
    manifest = "not json";
    err = ensureNow(*fresh());
    QVERIFY2(err.contains("isn't a release manifest"), qPrintable(err));
    manifest = testManifest("0.9.0", asset, good);
    QVERIFY(Swbctl::checkManifest(manifest, "not a signature", lock, asset).contains("isn't a signature"));
    QVERIFY(Swbctl::checkManifest(manifest, QByteArray(63, 's').toBase64(), lock, asset).contains("isn't a signature"));
    QVERIFY(Swbctl::checkManifest(manifest, testSigLine(), lock, asset).isEmpty());

    // the wrong bytes, the same size: removed, nothing runs
    QFile::remove(target);
    QByteArray evil = good;
    evil.replace("0.9.0", "6.6.6");
    serve(evil);
    sw = fresh();
    err = ensureNow(*sw);
    QVERIFY2(err.contains("isn't the file this app pins") && err.contains("SHA-256"), qPrintable(err));
    QVERIFY(!QFileInfo::exists(target) && leftovers().isEmpty());
    QCOMPARE(sw->state(), QString("failed"));
    QCOMPARE(sw->program(), QString());
    QVERIFY(sw->canChoose());
    // too long: cut at the pinned size
    serve(good + QByteArray(4096, '#'));
    err = ensureNow(*fresh());
    QVERIFY2(err.contains("isn't the file this app pins"), qPrintable(err));
    QVERIFY(!QFileInfo::exists(target) && leftovers().isEmpty());
    // broken off halfway: nothing in place
    serve(good, good.size() / 2);
    err = ensureNow(*fresh());
    QVERIFY2(err.contains("Couldn't get Switchboard's tools (swbctl 0.9.0)"), qPrintable(err));
    QVERIFY(!QFileInfo::exists(target) && leftovers().isEmpty());

    // the pinned hash, another version inside: removed
    {
        const QByteArray liar = "#!/bin/sh\necho '{\"version\":\"0.8.0\",\"setup_schema\":1}'\n";
        Swbctl::Lock l2 = lock;
        l2.assets[asset] = Swbctl::Asset{QCryptographicHash::hash(liar, QCryptographicHash::Sha256).toHex(), liar.size()};
        serve(liar);
        manifest = testManifest("0.9.0", asset, liar);
        auto s2 = fresh();
        s2->setLock(l2);
        err = ensureNow(*s2);
        QVERIFY2(err.contains("says it is 0.8.0"), qPrintable(err));
        QVERIFY(!QFileInfo::exists(target) && !QFileInfo::exists(target + ".sig"));
        manifest = testManifest("0.9.0", asset, good);
    }

    // GitHub's public download redirects to its storage elsewhere: followed (no credentials)
    const QString storage = host.other() + "/storage/";
    host.log.clear();
    host.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
        if (r.path.startsWith(pubDir))
            return {302, {}, {{"Location", (storage + r.path.mid(pubDir.size())).toUtf8()}}, -1};
        if (r.path == "/storage/" + asset)
            return {200, good, {}, -1};
        if (r.path == "/storage/manifest.json")
            return {200, manifest, {}, -1};
        if (r.path == "/storage/manifest.json.sig")
            return {200, testSigLine(), {}, -1};
        return {404, "{}", {}, -1};
    };
    QCOMPARE(ensureNow(*fresh()), QString());
    QCOMPARE(readFile(target), good);
    QCOMPARE(host.to("/storage/" + asset).size(), 1);
    QCOMPARE(host.to("/storage/" + asset).first().headers.value("host"), host.other().mid(7).toUtf8());
    QCOMPARE(readFile(target + ".sig"), Swbctl::updateSig(manifest, testSigLine()));
    QFile::remove(target);
    QFile::remove(target + ".sig");
    // too many redirects: at most 10 followed
    host.log.clear();
    host.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp { return {302, {}, {{"Location", (host.url() + r.path).toUtf8()}}, -1}; };
    err = ensureNow(*fresh());
    QVERIFY2(err.contains("too many redirects"), qPrintable(err));
    QCOMPARE(host.to(pubDir + "manifest.json").size(), 11);
    // from GitHub itself (not a test source): a redirect to plain http is refused
    host.log.clear();
    host.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
        if (r.path.startsWith(pubDir))
            return {302, {}, {{"Location", (storage + r.path.mid(pubDir.size())).toUtf8()}}, -1};
        return {404, "{}", {}, -1};
    };
    err = ensureNow(*fresh(false));
    QVERIFY2(err.contains("not https"), qPrintable(err));
    QVERIFY(host.to("/storage/manifest.json").isEmpty());
    QVERIFY(!QFileInfo::exists(target) && leftovers().isEmpty());

    // a release with no files on GitHub (404 for its manifest): says so, offers a file to
    // choose. No token is read or sent, whatever the environment holds: none from
    // SB_GITHUB_TOKEN or GH_TOKEN, and `gh` is never run.
    QTemporaryDir ghDir;
    writeFile(ghDir.path() + "/gh", "#!/bin/sh\ntouch \"$(dirname \"$0\")/ran\"\necho gho_fromgh\n", true);
    const QByteArray oldPath = qgetenv("PATH"), oldSb = qgetenv("SB_GITHUB_TOKEN"), oldGh = qgetenv("GH_TOKEN");
    const auto restore = qScopeGuard([&] {
        qputenv("PATH", oldPath);
        oldSb.isNull() ? qunsetenv("SB_GITHUB_TOKEN") : qputenv("SB_GITHUB_TOKEN", oldSb);
        oldGh.isNull() ? qunsetenv("GH_TOKEN") : qputenv("GH_TOKEN", oldGh);
    });
    qputenv("PATH", ghDir.path().toUtf8() + ":" + oldPath);
    qputenv("SB_GITHUB_TOKEN", "sb_tok");
    qputenv("GH_TOKEN", "gh_tok");
    host.log.clear();
    host.handle = [](const ReleaseHost::Req &) { return ReleaseHost::Resp{404, "{}", {}, -1}; };
    sw = fresh(false);
    err = ensureNow(*sw);
    QVERIFY2(err.contains("release v0.9.0 of o/r has no files on GitHub") && err.contains("choose the file " + asset), qPrintable(err));
    QVERIFY(sw->canChoose());
    QCOMPARE(host.log.size(), 1); // (the manifest only: nothing else is tried)
    QCOMPARE(host.to(pubDir + "manifest.json").size(), 1);
    for (const auto &r : host.log)
        QVERIFY2(!r.headers.contains("authorization") && !r.path.contains("/api/"), qPrintable(r.path));
    QVERIFY(!QFileInfo::exists(ghDir.path() + "/ran"));
    // a test source says where it looked
    err = ensureNow(*fresh());
    QVERIFY2(err.contains("has no files on the test source"), qPrintable(err));
    writeFile(tmp.path() + "/wrong", evil, true);
    sw->chooseFile(QUrl::fromLocalFile(tmp.path() + "/wrong"));
    QTRY_COMPARE(sw->state(), QString("failed")); // (hashed off the UI thread)
    QVERIFY2(sw->error().contains("isn't swbctl 0.9.0"), qPrintable(sw->error()));
    QVERIFY(!QFileInfo::exists(target));
    QVERIFY(QDir().mkpath(tmp.path() + "/dl"));
    writeFile(tmp.path() + "/dl/" + asset, good, false);
    writeFile(tmp.path() + "/dl/" + asset + ".sig", "{\"sig\":1}"); // (not a release's signature: not kept)
    // stopped while the file is being hashed: the hash's answer is dropped, nothing is placed
    sw->chooseFile(QUrl::fromLocalFile(tmp.path() + "/dl/" + asset));
    QCOMPARE(sw->state(), QString("checking"));
    sw->cancel();
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();
    QVERIFY(sw->state() != "ready" && sw->state() != "checking");
    QVERIFY(!QFileInfo::exists(target));
    sw->chooseFile(QUrl::fromLocalFile(tmp.path() + "/dl/" + asset));
    QTRY_COMPARE(sw->state(), QString("ready"));
    QCOMPARE(sw->program(), target);
    QVERIFY(!QFileInfo::exists(target + ".sig")); // (none to fetch either: the release has no files there)
    for (const auto &r : host.log)
        QVERIFY(!r.headers.contains("authorization"));

    // the package's seed: copied in with its signature (swbctl reads <itself>.sig), nothing downloaded
    const QByteArray sig = Swbctl::updateSig(manifest, testSigLine());
    writeFile(tmp.path() + "/dl/" + asset + ".sig", sig);
    QFile::remove(target);
    host.log.clear();
    sw = fresh();
    sw->setSeeds({tmp.path() + "/nothing", tmp.path() + "/dl/" + asset});
    QCOMPARE(ensureNow(*sw), QString());
    QCOMPARE(readFile(target), good);
    QCOMPARE(readFile(target + ".sig"), sig);
    QVERIFY(host.log.isEmpty());
    // a seed without one: the signature fetched (the binary isn't)
    QFile::remove(tmp.path() + "/dl/" + asset + ".sig");
    QFile::remove(target);
    QFile::remove(target + ".sig");
    serve(good);
    host.log.clear();
    sw = fresh();
    sw->setSeeds({tmp.path() + "/dl/" + asset});
    QCOMPARE(ensureNow(*sw), QString());
    QCOMPARE(readFile(target + ".sig"), sig);
    QVERIFY(host.to(pub).isEmpty());
    QCOMPARE(host.to(pubDir + "manifest.json.sig").size(), 1);

    // SB_SWBCTL: used as it is, when it speaks setup schema 1
    QTemporaryDir fake;
    sw = fresh();
    sw->setOverride(fakeSwbctl(fake.path()));
    QCOMPARE(ensureNow(*sw), QString());
    QCOMPARE(sw->program(), fake.path() + "/swbctl");
    QVERIFY(!sw->pinned());
    writeFile(fake.path() + "/version", R"({"version":"0.3.0","setup_schema":2})");
    sw = fresh();
    sw->setOverride(fake.path() + "/swbctl");
    err = ensureNow(*sw);
    QVERIFY2(err.contains("setup protocol 2"), qPrintable(err));
    QVERIFY(!sw->canChoose());
}

// HostSetup reads swbctl's setup protocol (the vendored goldens, replayed by a stand-in):
// the checklist, sign-in links (only Tailscale's or the Headscale server's open), sudo and
// the machine's secrets answered on stdin (never in arguments), failures, Try again, cancel.
void SwitchboardTests::hostSetupReadsGoldens() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString d = tmp.path();
    Swbctl sw;
    sw.setOverride(fakeSwbctl(d));
    auto golden = [&](const QByteArray &body) {
        writeFile(d + "/golden", body);
        QFile::remove(d + "/argv");
        QFile::remove(d + "/stdin");
    };
    auto replay = [&](const char *name) { golden(readFile(QString(FIXTURES "/protocol/v1/") + name + ".ndjson")); };
    auto setupArgv = [&] {
        QStringList out;
        for (const QString &l : QString::fromUtf8(readFile(d + "/argv")).split('\n', Qt::SkipEmptyParts))
            if (l.startsWith("setup "))
                out << l;
        return out;
    };
    auto stdinLines = [&] {
        QList<QJsonObject> out;
        for (const QByteArray &l : readFile(d + "/stdin").split('\n'))
            if (!l.isEmpty())
                out << QJsonDocument::fromJson(l).object();
        return out;
    };
    auto stepOf = [](const HostSetup &hs, const QString &id) {
        for (const auto &s : hs.steps())
            if (s.toMap().value("id") == id)
                return s.toMap();
        return QVariantMap{};
    };
    m_opened.clear();
    HostSetup hs;
    hs.setSwbctl(&sw);
    QSignalSpy finished(&hs, &HostSetup::finished);

    // a server on Tailscale: its plan, the sign-in opened, the result
    replay("server-tailscale");
    hs.setupServer("me@box", "tailscale");
    QCOMPARE(hs.state(), QString("running"));
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("done"), 10000);
    QCOMPARE(setupArgv(), QStringList{"setup server me@box --network tailscale --yes --json --schema 1"});
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.first().first().toMap().value("url").toString(), QString("https://box.tail1234.ts.net"));
    QCOMPARE(finished.first().first().toMap().value("network").toString(), QString("tailscale"));
    QCOMPARE(m_opened, QList<QUrl>{QUrl("https://login.tailscale.com/a/1a2b3c4d5e6f")});
    QCOMPARE(hs.authUrl(), QString());
    QStringList ids;
    for (const auto &s : hs.steps()) {
        ids << s.toMap().value("id").toString();
        QVERIFY2(QStringList({"ok", "skip"}).contains(s.toMap().value("state").toString()), qPrintable(s.toMap().value("id").toString()));
    }
    QCOMPARE(ids.first(), QString("connect"));
    QCOMPARE(stepOf(hs, "tailscale").value("title").toString(), QString("Tailscale"));
    QCOMPARE(stepOf(hs, "agent").size(), 0);

    // Headscale: only its login server's links open; the arguments as swbctl takes them
    golden(R"({"type":"hello","schema":1,"swbctl":"0.2.0","command":"setup server"}
{"type":"plan","steps":[{"id":"connect","title":"Connecting over SSH"},{"id":"tailscale","title":"Headscale","network":"headscale"}]}
{"type":"auth","url":"https://evil.example/register/nodekey:ab12"}
{"type":"auth","url":"https://hs.example.com.evil.example/register/x"}
{"type":"auth","url":"https://hs.example.com/register/nodekey:ab12"}
{"type":"result","network":"headscale","url":"https://box.hs.example.com"}
{"type":"done"}
)");
    m_opened.clear();
    hs.setupServer("me@box", "headscale", "https://hs.example.com/");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("done"), 10000);
    QCOMPARE(setupArgv(), QStringList{"setup server me@box --network headscale --login-server https://hs.example.com --yes --json --schema 1"});
    QCOMPARE(m_opened, QList<QUrl>{QUrl("https://hs.example.com/register/nodekey:ab12")});
    QCOMPARE(stepOf(hs, "tailscale").value("title").toString(), QString("Headscale"));
    golden(readFile(d + "/golden"));
    hs.setupServer("me@box", "mesh", "wg0");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("done"), 10000);
    QCOMPARE(setupArgv(), QStringList{"setup server me@box --network mesh --iface wg0 --yes --json --schema 1"});

    // sudo: asked, answered on stdin, and it goes on
    replay("server-sudo");
    hs.setupServer("me@box", "local");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("sudo"), 10000);
    hs.giveSudoPassword("pa ss\"word");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("done"), 10000);
    QCOMPARE(stdinLines().size(), 1);
    QCOMPARE(stdinLines().first(), (QJsonObject{{"type", "sudo"}, {"password", "pa ss\"word"}}));
    QVERIFY(!readFile(d + "/argv").contains("pa ss"));
    // cancelled while it asks: back to the start, and what it says when it stops is ignored
    replay("server-sudo-missing");
    hs.setupServer("me@box", "local");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("sudo"), 10000);
    hs.cancel();
    QCOMPARE(hs.state(), QString("idle"));
    QTRY_VERIFY(hs.findChildren<SwbctlRun *>().isEmpty()); // (swbctl has ended: all it said is in)
    QCOMPARE(hs.state(), QString("idle"));
    QCOMPARE(hs.error(), QString());

    // a machine: its server and token are the first line on stdin
    replay("machine");
    finished.clear();
    hs.setupMachine("box", "https://sb.example.com", "sbm_secret", "tailscale", false);
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("done"), 10000);
    QCOMPARE(setupArgv(), QStringList{"setup machine box --network tailscale --yes --json --schema 1"});
    QVERIFY(!readFile(d + "/argv").contains("sbm_secret") && !readFile(d + "/argv").contains("sb.example.com"));
    QCOMPARE(stdinLines().first(), (QJsonObject{{"type", "secrets"}, {"machine_token", "sbm_secret"}, {"server_url", "https://sb.example.com"}, {"plain_ok", false}}));
    QCOMPARE(stepOf(hs, "agent").value("title").toString(), QString("Joining your server"));
    QCOMPARE(finished.size(), 1);

    // failures: where it stopped and why; Try again runs it again
    replay("server-fail");
    hs.setupServer("me@box", "tailscale");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("failed"), 10000);
    QVERIFY2(hs.error().contains("Docker's installer failed"), qPrintable(hs.error()));
    QCOMPARE(stepOf(hs, "docker").value("state").toString(), QString("fail"));
    hs.retry();
    QCOMPARE(hs.state(), QString("running"));
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("failed"), 10000);
    QCOMPARE(setupArgv().size(), 2);
    // a failed machine setup keeps its token for Try again only for a while
    HostSetup::setKeepTokenMs(50);
    auto keep = qScopeGuard([] { HostSetup::setKeepTokenMs(10 * 60000); });
    replay("server-fail");
    hs.setupMachine("box", "https://sb.example.com", "sbm_secret", "tailscale", false);
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("failed"), 10000);
    QTRY_VERIFY(!hs.holdsToken());
    hs.retry();
    QCOMPARE(hs.state(), QString("failed"));
    QVERIFY2(hs.error().contains("token was cleared"), qPrintable(hs.error()));
    replay("connect-fail");
    hs.setupServer("me@box", "tailscale");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("failed"), 10000);
    QVERIFY2(hs.error().contains("Couldn't connect to me@box"), qPrintable(hs.error()));
    replay("cancelled"); // (what it says after a SIGTERM from elsewhere)
    hs.setupServer("me@box", "tailscale");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("failed"), 10000);
    QVERIFY2(hs.error().contains("Stopped at Docker"), qPrintable(hs.error()));
    // the CPU's download shows on the copy step
    replay("server-download");
    hs.setupServer("me@box", "local");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("done"), 10000);
    QCOMPARE(stepOf(hs, "copy").value("detail").toString(), QString("Downloading swbctl for its CPU: 12.0 of 12.0 MB"));
    // another protocol, or an end without a word: failed, with why
    golden(R"({"type":"hello","schema":2,"swbctl":"9.0.0","command":"setup server"})"
           "\n");
    hs.setupServer("me@box", "tailscale");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("failed"), 10000);
    QVERIFY2(hs.error().contains("setup protocol 2"), qPrintable(hs.error()));
    golden(R"({"type":"hello","schema":1,"swbctl":"0.2.0","command":"setup server"})"
           "\n");
    hs.setupServer("me@box", "tailscale");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("failed"), 10000);
    QCOMPARE(hs.error(), QString("swbctl stopped without finishing (exit 0)"));
    // never run: a target that could be an option; a network it doesn't know
    QFile::remove(d + "/argv");
    for (const char *t : {"-oProxyCommand=id", "me@box;id", ""}) {
        hs.setupServer(t, "tailscale");
        QCOMPARE(hs.state(), QString("failed"));
    }
    hs.setupServer("me@box", "mesh", "wg0;id");
    QCOMPARE(hs.state(), QString("failed"));
    hs.setupMachine("box", "https://sb.example.com", "sbm_x", "mesh");
    QCOMPARE(hs.state(), QString("failed")); // (refused before anything runs: nothing to wait for)
    QVERIFY(setupArgv().isEmpty());
    // swbctl can't be had: the reason
    Swbctl none;
    none.setOverride(d + "/nope");
    hs.setSwbctl(&none);
    hs.setupServer("me@box", "tailscale");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("failed"), 5000);
    QVERIFY2(hs.error().contains("SB_SWBCTL"), qPrintable(hs.error()));
    QVERIFY(m_opened.size() == 1);
}

// Sign-in links open only on login.tailscale.com or the Headscale server given; the network
// arguments that reach swbctl are a closed set.
void SwitchboardTests::hostSetupNetworks() {
    const QString hs = "https://hs.example.com";
    QVERIFY(HostSetup::authAllowed("https://hs.example.com/register/nodekey:ab12", hs));
    QVERIFY(!HostSetup::authAllowed("https://hs.example.com/register/nodekey:ab12")); // no login server given
    for (const char *bad : {"https://hs.example.com.evil.com/x", "http://hs.example.com/x", "https://evil.example/a", "https://hs.example.com", "https://login.tailscale.com/",
                            "https://login.tailscale.com/a b", "javascript:alert(1)"})
        QVERIFY2(!HostSetup::authAllowed(bad, hs), bad);
    QVERIFY(HostSetup::authAllowed("https://login.tailscale.com/a/abc", hs));
    QVERIFY(HostSetup::authAllowed("https://login.tailscale.com/a/abc"));
    QCOMPARE(HostSetup::networkArgs("server", "tailscale", ""), QStringList{"tailscale"});
    QCOMPARE(HostSetup::networkArgs("server", "local", ""), QStringList{"local"});
    QCOMPARE(HostSetup::networkArgs("server", "headscale", " https://hs.example.com/ "), (QStringList{"headscale", "https://hs.example.com"}));
    QCOMPARE(HostSetup::networkArgs("server", "headscale", "https://hs.example.com:8443"), (QStringList{"headscale", "https://hs.example.com:8443"}));
    QCOMPARE(HostSetup::networkArgs("server", "mesh", "wg0"), (QStringList{"mesh", "wg0"}));
    QCOMPARE(HostSetup::networkArgs("machine", "none", ""), QStringList{"none"});
    for (const auto &[mode, net, arg] : std::initializer_list<std::tuple<const char *, const char *, const char *>>{
             {"server", "headscale", "http://hs.example.com"}, {"server", "headscale", "https://hs.example.com/x"}, {"server", "headscale", "https://a;id"},
             {"server", "headscale", "https://$(id)"}, {"server", "headscale", ""}, {"server", "mesh", "wg0;rm"}, {"server", "mesh", "-x"},
             {"server", "mesh", "a234567890123456"}, {"server", "mesh", "wg 0"}, {"server", "tailscale", "x"}, {"server", "wireguard", "wg0"},
             {"server", "none", ""}, {"machine", "mesh", "wg0"}, {"machine", "local", ""}, {"server", "mesh", "wg0\nid"}})
        QVERIFY2(HostSetup::networkArgs(mode, net, arg).isEmpty(), qPrintable(QString("%1 %2 %3").arg(mode, net, arg)));
    HostSetup bad;
    bad.setupServer("user@box", "mesh", "wg0;id");
    QCOMPARE(bad.state(), QString("failed")); // (nothing ran)
    for (const char *id : {"tools", "connect", "copy", "os", "git", "docker", "docker-access", "kvm", "linger", "agent", "install", "start", "check", "tailscale-autoupdate"})
        QVERIFY2(!HostSetup::stepTitle(id, "tailscale").isEmpty(), id);
    QCOMPARE(HostSetup::stepTitle("tailscale", "mesh"), QString("The mesh"));
    QCOMPARE(HostSetup::stepTitle("publish", "local"), QString("This computer only"));
    QCOMPARE(HostSetup::stepTitle("unknown", "local"), QString());
}

// Under Tailnet Lock the new computer waits to be signed (the machine-sign golden): the
// command a signing device runs; this computer, a signing device that sees it waiting,
// offers "Sign from this computer", naming the device as it knows it; the click goes to
// swbctl on stdin, which checks again (another device by then: refused, and said so).
// SB_SHOTS saves pictures of the card.
void SwitchboardTests::hostSetupWaitsForTailnetLock() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString d = tmp.path(), nk = "nodekey:" + QString("ab").repeated(32);
    Swbctl sw;
    sw.setOverride(fakeSwbctl(d));
    writeFile(d + "/golden", readFile(FIXTURES "/protocol/v1/machine-sign.ndjson"));
    HostSetup hs;
    hs.setSwbctl(&sw);
    Clipboard clipboard;
    QmlHarness h(720, 800);
    h.view.rootContext()->setContextProperty("hostSetup", &hs);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    h.view.rootContext()->setContextProperty("swbctl", &sw);
    QVERIFY2(h.load("import QtQuick\nSetupProgress { anchors.fill: parent; title: \"Add a machine\"; target: \"box\" }"), qPrintable(h.warnings.join('\n')));
    auto *card = qobject_cast<QQuickItem *>(h.find("setupSignCard"));
    auto *sign = qobject_cast<QQuickItem *>(h.find("setupSignHere"));
    QVERIFY(card && sign);
    QVERIFY(!card->isVisible());

    hs.setupMachine("box", "https://sb.example.com", "sbm_x", "tailscale");
    QTRY_COMPARE_WITH_TIMEOUT(hs.signPeer(), QString("box (100.64.0.7)"), 10000);
    QCOMPARE(hs.signCommand(), "tailscale lock sign " + nk);
    QVERIFY(hs.canSignHere());
    QTRY_VERIFY(card->isVisible());
    QVERIFY(h.texts(card).contains("box has no connection until one of your signing devices signs it"));
    QCOMPARE(h.find("setupSignCommand")->property("text").toString(), "tailscale lock sign " + nk);
    QTRY_VERIFY(sign->isVisible() && sign->isEnabled());
    QVERIFY(h.texts(card).contains("This computer sees it waiting as box (100.64.0.7). Sign it only if that's box."));
    QCOMPARE(hs.state(), QString("running"));
    h.shot("tailnet-lock-waiting");
    QVERIFY(!readFile(d + "/stdin").contains("\"sign\""));

    // signed from here: swbctl is told; it found another device by then, and gave up
    h.click(sign);
    QTRY_VERIFY_WITH_TIMEOUT(readFile(d + "/stdin").contains(R"({"type":"sign"})"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("failed"), 10000);
    QVERIFY2(hs.error().contains("wasn't signed within 30 minutes"), qPrintable(hs.error()));
    QCOMPARE(hs.signCommand(), QString());
    QVERIFY(!card->isVisible());
    h.shot("tailnet-lock-gave-up");
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join('\n')));
}

// The client address rules: a scheme added as typed, plain http only to this computer or
// a mesh address, never to a public one.
void SwitchboardTests::serverAddressRules() {
    using namespace ServerAddress;
    for (const auto &[in, out] : std::initializer_list<std::pair<const char *, const char *>>{
             {"box.tail1.ts.net", "https://box.tail1.ts.net"}, {"sb.example.org/", "https://sb.example.org"}, {"box.lan:7777", "https://box.lan:7777"},
             {"10.8.0.1:7777", "http://10.8.0.1:7777"}, {"[fd00:8::1]:7777", "http://[fd00:8::1]:7777"}, {"localhost:7777", "http://localhost:7777"},
             {"box", "http://box"}, {"box:7777", "http://box:7777"}, {" http://box.wg:7777// ", "http://box.wg:7777"}, {"https://x.example", "https://x.example"},
             {"ftp://x", ""}, {"https://x/path", ""}, {"https://u:p@x", ""}, {"https://x?q", ""}, {"", ""}})
        QCOMPARE(normalize(in), QString(out));
    auto plain = [](const char *u) { return check(QUrl(u)); };
    QVERIFY(plain("https://sb.example.org") == Plain::Fine);
    for (const char *u : {"http://127.0.0.1:7777", "http://localhost:7777", "http://[::1]:7777", "http://10.8.0.1:7777", "http://192.168.1.5", "http://172.20.0.1",
                          "http://100.101.102.103:7777", "http://[fd7a:115c:a1e0::1]:7777", "http://[fd00:8::1]", "http://[::ffff:10.8.0.1]"})
        QVERIFY2(plain(u) == Plain::Fine, u);
    for (const char *u : {"http://8.8.8.8", "http://[2001:db8::1]", "http://100.128.0.1", "http://169.254.1.1", "http://[fe80::1]", "http://[::ffff:8.8.8.8]"})
        QVERIFY2(plain(u) == Plain::Refused, u);
    for (const char *u : {"http://box.wg:7777", "http://box", "http://box.tail1.ts.net"})
        QVERIFY2(plain(u) == Plain::Resolve, u);
    QVERIFY(allMesh({QHostAddress("10.8.0.1"), QHostAddress("fd00::1")}));
    QVERIFY(!allMesh({QHostAddress("10.8.0.1"), QHostAddress("93.184.216.34")})); // one public address is enough to refuse
    QVERIFY(!allMesh({}));
}

// connectTo: http to a public address is refused before anything is sent; to a name that
// resolves to loopback, it asks once.
void SwitchboardTests::connectToPlainHttp() {
    QJSEngine js;
    Backend b("http://127.0.0.1:1");
    b.setEngine(&js);
    js.evaluate("var got = null; function cb(e, w) { got = [e || '', w || ''] }");
    auto connect = [&](const QString &url) {
        js.evaluate("got = null");
        b.connectTo(url, js.globalObject().property("cb"), false);
        for (int i = 0; i < 100 && js.globalObject().property("got").isNull(); ++i)
            QTest::qWait(50);
        if (js.globalObject().property("got").isNull())
            return QStringList{"(no answer)", ""};
        return QStringList{js.evaluate("got[0]").toString(), js.evaluate("got[1]").toString()};
    };
    auto r = connect("http://8.8.8.8:7777");
    QVERIFY2(r[0].contains("Use https"), qPrintable(r[0]));
    // a saved server: nothing is sent to an http name before it's checked, never to a public IP
    QVERIFY(Backend("http://127.0.0.1:1").m_baseChecked);
    QVERIFY(Backend("https://box.example.org").m_baseChecked);
    QVERIFY(!Backend("http://box.wg:7777").m_baseChecked);
    Backend pub("http://8.8.8.8:7777");
    QString perr;
    pub.call("GET", "/projects", {}, [&](const QString &e, const QVariant &) { perr = e; });
    QVERIFY2(perr.contains("Use https"), qPrintable(perr));
    r = connect("http://localhost.:1"); // a name (trailing dot) that resolves to loopback: asked once
    if (r[0].isEmpty()) // (unless the resolver doesn't know "localhost.")
        QVERIFY2(r[1].contains("plain http"), qPrintable(r[1]));
}

// The first-run network chooser works when used: each network's details reach
// setupServer, a typed address reaches connectTo, and the SSH tunnel's end fills it in.
void SwitchboardTests::welcomeNetworkChooser() {
    HostSetup hostSetup;
    Clipboard clipboard;
    QmlHarness h(1000, 900);
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    QVERIFY2(h.load("import QtQuick\nWelcome { choice: \"server\" }"), qPrintable(h.warnings.join("\n")));
    QObject *w = h.view.rootObject();
    { // Tailscale first; the other networks behind "Other network"
        QQuickItem *ts = itemsNamed(h.view.contentItem(), "welcomeTailscale").value(0);
        QVERIFY(ts && ts->isVisible());
        QVERIFY(!h.texts().contains("Other mesh"));
        QQuickItem *other = itemsNamed(h.view.contentItem(), "welcomeOtherNetwork").value(0);
        // (the chosen card's height animates and the page re-centres: click once both are done)
        QQuickItem *card = other;
        while (card && card->objectName() != "welcomeOption")
            card = card->parentItem();
        QVERIFY(card);
        QTRY_COMPARE(card->height(), card->property("settledHeight").toReal());
        QVERIFY(h.settled(other));
        h.click(other);
        QTRY_VERIFY(!ts->isVisible());
        QVERIFY(h.texts().contains("Other mesh"));
    }
    auto field = [&](const QString &placeholderStart) -> QQuickItem * {
        for (QQuickItem *i : itemsNamed(h.view.contentItem(), ""))
            if (i->property("placeholderText").toString().startsWith(placeholderStart))
                return i;
        return nullptr;
    };
    w->setProperty("network", QString("mesh"));
    QQuickItem *iface = field("Its interface");
    QVERIFY(iface);
    iface->setProperty("text", QString("wg0;id")); // refused before anything runs
    QMetaObject::invokeMethod(w, "setUp", Q_ARG(QVariant, QString("user@box")));
    QCOMPARE(hostSetup.state(), QString("failed"));
    hostSetup.cancel();
    w->setProperty("network", QString("headscale"));
    QQuickItem *login = field("Headscale server");
    QVERIFY(login);
    login->setProperty("text", QString("http://hs.example.com")); // not https: refused
    QMetaObject::invokeMethod(w, "setUp", Q_ARG(QVariant, QString("user@box")));
    QCOMPARE(hostSetup.state(), QString("failed"));
    QVERIFY2(hostSetup.error().contains("Headscale"), qPrintable(hostSetup.error()));
    hostSetup.cancel();
    // a typed address goes to connectTo: a public http one is refused with its reason
    w->setProperty("manual", true);
    QQuickItem *url = field("Server address");
    QVERIFY(url);
    url->setProperty("text", QString("http://8.8.8.8:7777"));
    QMetaObject::invokeMethod(w, "connect");
    QTRY_VERIFY(w->property("err").toString().contains("Use https"));
    // set up for an SSH tunnel: the command, and the tunnel's address filled in
    w->setProperty("manual", false);
    w->setProperty("sshTarget", QString("me@box"));
    emit hostSetup.finished(QVariantMap{{"url", "http://127.0.0.1:7777"}, {"network", "local"}});
    QTRY_COMPARE_WITH_TIMEOUT(w->property("tunnel").toString(), QString("ssh -N -L 7778:127.0.0.1:7777 me@box"), 4000);
    QCOMPARE(field("Server address")->property("text").toString(), QString("http://127.0.0.1:7778"));
    QCOMPARE(w->property("addrText").toString(), QString("http://127.0.0.1:7778"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Pictures (SB_SHOTS) of the first-run network chooser and Settings → Server's network.
void SwitchboardTests::networkShots() {
    if (qEnvironmentVariableIsEmpty("SB_SHOTS"))
        QSKIP("set SB_SHOTS");
    HostSetup hostSetup;
    Clipboard clipboard;
    {
        QmlHarness h(1000, 900);
        h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
        h.view.rootContext()->setContextProperty("clipboard", &clipboard);
        QVERIFY2(h.load("import QtQuick\nWelcome { objectName: \"w\"; choice: \"server\" }"), qPrintable(h.warnings.join("\n")));
        QObject *w = h.view.rootObject();
        for (const char *net : {"tailscale", "headscale", "mesh", "local"}) {
            w->setProperty("network", QString(net));
            h.shot(QString("welcome-network-%1").arg(net));
            QVERIFY(h.texts().contains("Network"));
        }
        w->setProperty("tunnel", QString("ssh -N -L 7778:127.0.0.1:7777 me@box"));
        w->setProperty("manual", true);
        w->setProperty("warn", QString("box.wg is reached over plain http. That's safe only on a mesh that encrypts it (WireGuard, Tailscale, NetBird, ZeroTier, Nebula), never on a LAN. Connect anyway?"));
        h.shot("welcome-tunnel-and-warning");
        QVERIFY(h.texts().contains("Connect anyway"));
        QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    }
    QmlHarness h(1000, 1000);
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    auto net = [](const QString &kind, const QVariantList &urls, const QVariantList &listeners) {
        return QVariantMap{{"version", "0.1.0.r1.gabc"}, {"network", QVariantMap{{"kind", kind}, {"urls", urls}, {"primary", urls.value(0)}, {"listeners", listeners}, {"machines", kind != "local"}}}};
    };
    const QVariantMap loop{{"kind", "loopback"}, {"addresses", QVariantList{"127.0.0.1:7777"}}, {"up", true}};
    h.backend.m_server = net("wireguard", {"http://10.8.0.1:7777"},
                             {loop, QVariantMap{{"kind", "interface"}, {"interface", "wg0"}, {"addresses", QVariantList{"10.8.0.1:7777", "[fd00:8::1]:7777"}},
                                                {"sources", QVariantList{"10.8.0.0/24", "fd00:8::/64"}}, {"up", true}}});
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls\nScrollView { contentWidth: availableWidth; ServerPane { width: parent.width - 48; x: 24; y: 24 } }"), qPrintable(h.warnings.join("\n")));
    h.shot("server-network-wireguard");
    QVERIFY(h.texts().contains("WireGuard"));
    QVERIFY(h.texts().contains("From 10.8.0.0/24, fd00:8::/64 only"));
    h.backend.m_server = net("headscale", {"http://100.64.0.3:7777"},
                             {loop, QVariantMap{{"kind", "interface"}, {"interface", "tailscale0"}, {"addresses", QVariantList{}}, {"sources", QVariantList{}}, {"up", false},
                                                {"error", "tailscale0 carries the default route: it's this computer's way to the internet"}}});
    emit h.backend.serverChanged();
    h.shot("server-network-down");
    QVERIFY(h.texts().contains("carries the default route"));
    h.backend.m_server = net("tailscale", {"https://box.tail1234.ts.net"}, {loop});
    emit h.backend.serverChanged();
    h.shot("server-network-tailscale");
    h.backend.m_server = net("local", {"http://127.0.0.1:7777"}, {loop});
    emit h.backend.serverChanged();
    h.shot("server-network-local");
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// "On this computer": the server already answering is used as it is; otherwise swbctl sets
// it up (`setup server --here`, the here golden), and what's still missing (Docker) comes
// back once as a warning before the choice is saved; asked again, it goes on.
void SwitchboardTests::runHereSetsUpThisComputer() {
    QTemporaryDir tmp, config;
    QVERIFY(tmp.isValid() && config.isValid());
    const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    const auto restore = qScopeGuard([&] { oldXdg.isNull() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldXdg); });
    const QString d = tmp.path();
    Swbctl sw;
    sw.setOverride(fakeSwbctl(d));
    writeFile(d + "/golden", readFile(FIXTURES "/protocol/v1/here.ndjson"));
    ReleaseHost local; // (this computer's server: answers once swbctl started it)
    local.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
        const bool up = readFile(d + "/argv").contains("setup server --here");
        if (r.path == "/api/v1/health")
            return {up ? 200 : 503, R"({"ok":true,"version":"0.2.0","api":2,"api_min":1})", {}, -1};
        return {200, "[]", {}, -1};
    };
    QJSEngine js;
    Backend b(local.url());
    b.m_localProbe = local.url();
    b.setSwbctl(&sw);
    b.setEngine(&js);
    js.evaluate("var got = null; function cb(e, w) { got = [e || '', w || ''] }");
    auto runHere = [&] {
        js.evaluate("got = null");
        b.runHere(js.globalObject().property("cb"));
        for (int i = 0; i < 400 && js.globalObject().property("got").isNull(); ++i)
            QTest::qWait(50);
        return js.globalObject().property("got").isNull() ? QStringList{"(no answer)", ""} : QStringList{js.evaluate("got[0]").toString(), js.evaluate("got[1]").toString()};
    };
    QVERIFY(!b.setupDone());
    auto r = runHere();
    QCOMPARE(r[0], QString());
    QVERIFY2(r[1].contains("Docker isn't installed"), qPrintable(r[1]));
    QVERIFY(readFile(d + "/argv").contains("setup server --here --yes --json --schema 1\n"));
    QVERIFY(!b.setupDone()); // (not chosen yet: the warning first)
    QVERIFY(local.to("/api/v1/health").first().headers.value("switchboard-client-api") == QByteArray::number(Backend::clientApi));
    r = runHere();
    QCOMPARE(r, (QStringList{"", ""}));
    QVERIFY(b.setupDone());
    QCOMPARE(QString::fromUtf8(readFile(d + "/argv")).count("setup server --here"), 1); // (running already: not again)
    // swbctl's failure, word for word
    QFile::remove(d + "/argv");
    writeFile(d + "/golden", readFile(FIXTURES "/protocol/v1/server-fail.ndjson"));
    Backend b2(local.url());
    b2.m_localProbe = local.url();
    b2.setSwbctl(&sw);
    b2.setEngine(&js);
    js.evaluate("got = null");
    b2.runHere(js.globalObject().property("cb"));
    QTRY_VERIFY_WITH_TIMEOUT(!js.globalObject().property("got").isNull(), 10000);
    QVERIFY2(js.evaluate("got[0]").toString().contains("Docker's installer failed"), qPrintable(js.evaluate("got[0]").toString()));
}

// What the app offers against the server's version and levels (versions.md, "Desktop ↔
// server"): an update only to the release it pins, from an older release; never a downgrade,
// never from or to a development build; a build from before the releases is updated by hand
// once; the levels say which side is too old.
void SwitchboardTests::serverUpdateOffers() {
    Swbctl sw;
    Swbctl::Lock lock;
    lock.version = "0.9.0";
    lock.repo = "o/r";
    lock.assets.insert("swbctl-linux-amd64", Swbctl::Asset{QByteArray(64, 'a'), 10});
    sw.setLock(lock);
    Backend b("http://127.0.0.1:1");
    b.setSwbctl(&sw);
    auto offer = [&](const QVariantMap &server) {
        b.m_server = server;
        return b.serverUpdate();
    };
    const QVariantMap fits{{"api", Backend::clientApi}, {"api_min", 1}, {"updatable", true}};
    auto with = [&](const QVariantMap &extra) {
        QVariantMap m = fits;
        for (auto it = extra.cbegin(); it != extra.cend(); ++it)
            m[it.key()] = it.value();
        return m;
    };
    QCOMPARE(offer({}), QString());
    QCOMPARE(offer(with({{"version", "0.8.0"}})), QString("update"));
    QCOMPARE(offer(with({{"version", "0.9.0-rc.1"}})), QString("update"));
    QCOMPARE(offer(with({{"version", "0.8.0"}, {"updatable", false}})), QString("package"));
    QCOMPARE(offer(with({{"version", "0.9.0"}})), QString());
    QCOMPARE(offer(with({{"version", "1.0.0"}})), QString());
    QCOMPARE(offer(with({{"version", "0.8.1-dev.3+gabcdef0"}})), QString()); // (a development server: nothing to offer)
    QCOMPARE(offer(with({{"version", "dev"}})), QString());
    QCOMPARE(offer({{"version", "0.1.0.r900.g1e276b0"}, {"updatable", true}}), QString("by-hand")); // (from before the levels and the releases)
    QCOMPARE(offer(with({{"version", "0.8.0"}, {"api", Backend::clientApi - 1}})), QString("update"));
    QCOMPARE(offer(with({{"version", "1.0.0"}, {"api", Backend::clientApi - 1}})), QString()); // (an older level above the pin)
    QCOMPARE(offer(with({{"version", "1.0.0"}, {"api", Backend::clientApi + 1}})), QString("app-older"));
    QCOMPARE(offer(with({{"version", "1.0.0"}, {"api", Backend::clientApi + 1}, {"api_min", Backend::clientApi + 1}})), QString("app-too-old"));
    QCOMPARE(offer(with({{"version", "0.8.0"}, {"api", Backend::clientApi + 1}, {"api_min", Backend::clientApi + 1}})), QString("app-too-old"));
    QCOMPARE(offer(with({{"version", "0.8.0"}, {"api", 0}, {"api_min", 0}})), QString("update")); // (no level is 0: no comparison)
    // a server too old for an app that needs level 2 (today's app takes 1 on, so none is)
    b.m_clientApiMin = 2;
    QCOMPARE(offer(with({{"version", "0.8.0"}, {"api", 1}, {"api_min", 1}})), QString("server-too-old"));
    // the blocking screen's Update server: only where an update to the pin would be offered
    QVERIFY(b.canUpdateServer());
    b.m_server = with({{"version", "0.8.0"}, {"api", 1}, {"api_min", 1}, {"updatable", false}});
    QVERIFY(!b.canUpdateServer()); // (a package's)
    b.m_server = with({{"version", "0.8.1-dev.3+gabcdef0"}, {"api", 1}, {"api_min", 1}});
    QCOMPARE(b.serverUpdate(), QString("server-too-old"));
    QVERIFY(!b.canUpdateServer()); // (a development server)
    b.m_server = QVariantMap{{"version", "0.1.0.r900.g1e276b0"}, {"api", 1}, {"api_min", 1}, {"updatable", true}};
    QCOMPARE(b.serverUpdate(), QString("server-too-old"));
    QVERIFY(!b.canUpdateServer()); // (a build from before the releases)
    b.m_server = with({{"version", "1.0.0"}, {"api", 1}, {"api_min", 1}});
    QVERIFY(!b.canUpdateServer()); // (above the pin)
    b.m_clientApiMin = Backend::clientApiMin;
    b.m_server = with({{"version", "0.8.0"}});
    QVERIFY(b.canUpdateServer());
    b.m_server = with({{"version", "0.8.0"}, {"api", Backend::clientApi + 1}, {"api_min", Backend::clientApi + 1}});
    QVERIFY(!b.canUpdateServer()); // (this app too old for it)
    // a pin without hashes (this build's placeholder lock): nothing to offer
    sw.setLock(Swbctl::parseLock(R"({"version":"0.9.0","repo":"o/r","assets":{}})"));
    QCOMPARE(offer(with({{"version", "0.8.0"}})), QString());
    QCOMPARE(offer(with({{"version", "0.8.0"}, {"api", Backend::clientApi + 1}, {"api_min", Backend::clientApi + 1}})), QString("app-too-old"));
}

// Update server: swbctl fetches the pinned release for the server's CPU (checked against its
// signed manifest); the binary and its signature are uploaded, then installed; the app waits
// for that version to answer. The server's refusals come back in the app's words. Every
// request says the app's API level.
void SwitchboardTests::updateServerUploadsRelease() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString d = tmp.path();
    Swbctl sw;
    sw.setOverride(fakeSwbctl(d));
    Swbctl::Lock lock;
    lock.version = "0.9.0";
    lock.repo = "o/r";
    lock.assets.insert("swbctl-linux-amd64", Swbctl::Asset{QByteArray(64, 'a'), 10});
    sw.setLock(lock);
    writeFile(d + "/bin", "the 0.9.0 binary for arm64");
    writeFile(d + "/bin.sig", R"({"manifest":"…","signature":"…"})");
    auto fetch = [&](const QString &version) {
        writeFile(d + "/fetch", QString(R"({"type":"hello","schema":1,"swbctl":"0.9.0","command":"release fetch"}
{"type":"progress","id":"download","done":1048576,"total":2097152}
{"type":"result","version":"%1","arch":"arm64","binary":"%2/bin","update_sig":"%2/bin.sig","sha256":"x","size":27}
{"type":"done"}
)").arg(version, d).toUtf8());
    };
    fetch("0.9.0");
    ReleaseHost server;
    QString running = "0.8.0", refuse, refuseCode;
    bool takes = true; // (false: it answers, and still runs the old version)
    server.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
        if (r.path == "/api/v1/server/update" && r.method == "POST") {
            if (!refuse.isEmpty()) {
                QJsonObject o{{"error", refuse}};
                if (!refuseCode.isEmpty())
                    o["code"] = refuseCode;
                return {400, QJsonDocument(o).toJson(), {}, -1};
            }
            if (takes)
                running = QJsonDocument::fromJson(r.body).object().value("version").toString();
            return {200, "{}", {}, -1};
        }
        if (r.path.startsWith("/api/v1/server/update/"))
            return {200, "{}", {}, -1};
        if (r.path == "/api/v1/health" || r.path == "/api/v1/whoami") {
            const int level = running == "0.0.9" ? 1 : 2; // (0.0.9: too old for an app that needs 2)
            return {200, QJsonDocument(QJsonObject{{"version", running}, {"api", level}, {"api_min", 1}, {"arch", "arm64"}, {"updatable", true}}).toJson(), {}, -1};
        }
        if (r.path == "/api/v1/last_event")
            return {200, R"({"id":1})", {}, -1};
        if (r.path.startsWith("/api/v1/stream"))
            return {200, ": hi\n\n", {{"Content-Type", "text/event-stream"}}, -1, true};
        return {200, "[]", {}, -1};
    };
    QJSEngine js;
    Backend b(server.url());
    b.m_waitMs = 50; // (it asks whether the server is back every 50 ms, not every second)
    b.setSwbctl(&sw);
    b.setEngine(&js);
    js.evaluate("var got = undefined; function cb(e) { got = e }");
    auto update = [&] {
        js.evaluate("got = undefined");
        b.updateServer(js.globalObject().property("cb"));
        for (int i = 0; i < 300 && js.globalObject().property("got").isUndefined(); ++i)
            QTest::qWait(50);
        const QJSValue g = js.globalObject().property("got");
        return g.isUndefined() ? QString("(no answer)") : g.isNull() ? QString() : g.toString();
    };
    b.m_server = QVariantMap{{"version", "0.8.0"}, {"api", 2}, {"api_min", 1}, {"arch", "arm64"}, {"updatable", true}};
    QCOMPARE(b.serverUpdate(), QString("update"));
    QStringList said; // what Settings showed meanwhile
    connect(&b, &Backend::updatingChanged, &b, [&] { said << b.updating(); });
    QCOMPARE(update(), QString());
    QCOMPARE(running, QString("0.9.0"));
    QVERIFY(readFile(d + "/argv").contains("release fetch --arch arm64 --version 0.9.0 --json\n"));
    const auto bin = server.to("/api/v1/server/update/swbctl"), sig = server.to("/api/v1/server/update/swbctl.sig"), post = server.to("/api/v1/server/update");
    QCOMPARE(bin.size(), 1);
    QCOMPARE(bin.first().method, QString("PUT"));
    QCOMPARE(bin.first().body, readFile(d + "/bin"));
    QCOMPARE(sig.size(), 1);
    QCOMPARE(sig.first().body, readFile(d + "/bin.sig"));
    QCOMPARE(post.size(), 1);
    // the install names the bytes uploaded: the update's one confirmation covers them
    const auto hex = [](const QByteArray &b) { return QString::fromLatin1(QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex()); };
    QCOMPARE(QJsonDocument::fromJson(post.first().body).object(),
             (QJsonObject{{"version", "0.9.0"}, {"binary_sha256", hex(bin.first().body)}, {"sig_sha256", hex(sig.first().body)}}));
    int iBin = -1, iSig = -1, iPost = -1;
    for (int i = 0; i < server.log.size(); ++i) {
        const auto &r = server.log[i];
        QVERIFY2(r.headers.value("switchboard-client-api") == QByteArray::number(Backend::clientApi), qPrintable(r.path));
        if (r.path == "/api/v1/server/update/swbctl") iBin = i;
        if (r.path == "/api/v1/server/update/swbctl.sig") iSig = i;
        if (r.path == "/api/v1/server/update") iPost = i;
    }
    QVERIFY(iBin < iSig && iSig < iPost);
    QTRY_COMPARE(b.server().value("version").toString(), QString("0.9.0"));
    QCOMPARE(b.updating(), QString());
    QVERIFY2(said.contains("Downloading Switchboard 0.9.0 for the server: 1.0 of 2.0 MB") && said.contains("Uploading the new version…") &&
                 said.contains("Restarting the server…"), qPrintable(said.join(" | ")));

    // the server's refusals, in the app's words
    b.m_server = QVariantMap{{"version", "0.8.0"}, {"api", 2}, {"api_min", 1}, {"arch", "arm64"}, {"updatable", true}};
    refuse = "the last update hasn't proven itself yet: 0.8.5 hasn't answered since it was installed";
    QString err = update();
    QVERIFY2(err.contains("hasn't proven itself yet") && err.contains("Wait a minute"), qPrintable(err));
    b.m_server = QVariantMap{{"version", "1.0.0"}, {"api", 2}, {"api_min", 1}, {"arch", "arm64"}, {"updatable", true}};
    refuse = "release 0.9.0 is older than this server (1.0.0): a server never goes back to an older release";
    err = update();
    QVERIFY2(err.contains("newer release (1.0.0)") && err.contains("Update this app"), qPrintable(err));
    refuse = "installs only a signed release";
    QCOMPARE(update(), refuse); // (a server from before the codes, and words the app doesn't know: as they are)
    // by code: the app's words, whatever the text says; a code it doesn't know: a general sentence
    refuse = "whatever the server says";
    for (const auto &[code, words] : std::initializer_list<std::pair<const char *, const char *>>{
             {"trial_open", "hasn't proven itself yet"}, {"older_than_server", "Update this app instead"},
             {"unordered_version", "from before Switchboard's releases"}, {"untrusted_key", "doesn't trust the key Switchboard 0.9.0 is signed with"},
             {"unsigned", "checked Switchboard 0.9.0 against its signature and refused it"},
             {"manifest_mismatch", "checked Switchboard 0.9.0 against its signature and refused it"},
             {"doesnt_run", "doesn't run on the server"}, {"package", "update the package on the server"},
             {"not_restartable", "can't restart itself into an update"}, {"a_code_from_later", "The server refused the update. Try again"}}) {
        refuseCode = code;
        err = update();
        QVERIFY2(err.contains(words) && !err.contains(refuse), qPrintable(QString(code) + ": " + err));
    }
    refuse.clear();
    refuseCode.clear();
    // it answers again, still as the old version: the update didn't take
    b.m_waitTries = 3;
    takes = false;
    running = "0.8.0";
    b.m_server = QVariantMap{{"version", "0.8.0"}, {"api", 2}, {"api_min", 1}, {"arch", "arm64"}, {"updatable", true}};
    err = update();
    QCOMPARE(err, QString("The server still runs 0.8.0: the update didn't take. On it: journalctl --user -u switchboard"));
    takes = true;
    b.m_waitTries = 90;
    // swbctl fetched another version than the pin: nothing uploaded
    fetch("0.9.1");
    server.log.clear();
    err = update();
    QVERIFY2(err.contains("0.9.1, not 0.9.0"), qPrintable(err));
    QVERIFY(server.to("/api/v1/server/update/swbctl").isEmpty());
    // a CPU without a release
    b.m_server = QVariantMap{{"version", "0.8.0"}, {"arch", "riscv64"}, {"updatable", true}};
    err = update();
    QVERIFY2(err.contains("riscv64"), qPrintable(err));
    // a server too old for this app: the window is blocked and nothing but /whoami goes, yet
    // Update server (VersionBlock's) still uploads; the server it brings up lifts the block,
    // and everything loads again, then the stream
    fetch("0.9.0");
    running = "0.0.9";
    b.m_clientApiMin = 2; // (an app that works with servers from level 2: 0.0.9 speaks 1)
    server.log.clear();
    b.refresh();
    QTRY_COMPARE(b.serverUpdate(), QString("server-too-old"));
    QVERIFY(b.m_whoamiPoll.isActive());
    QVERIFY(server.to("/api/v1/projects").isEmpty());
    QVERIFY(b.canUpdateServer());
    QCOMPARE(update(), QString());
    QCOMPARE(running, QString("0.9.0"));
    QCOMPARE(server.to("/api/v1/server/update/swbctl").size(), 1);
    QTRY_VERIFY(!server.to("/api/v1/projects").isEmpty());
    QTRY_VERIFY([&] { for (const auto &r : server.log) if (r.path.startsWith("/api/v1/stream")) return true; return false; }());
    QVERIFY(!b.m_whoamiPoll.isActive());
    QCOMPARE(b.serverUpdate(), QString());
}

// A server that no longer serves this app's level answers 426: its words, and /whoami asked
// again, whose levels say which side to update (the blocking screen, VersionBlock.qml).
void SwitchboardTests::tooOldClientAsksWhoami() {
    ReleaseHost server;
    server.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
        if (r.path == "/api/v1/whoami")
            return {200, R"({"version":"1.4.0","api":99,"api_min":99,"arch":"amd64","updatable":true})", {}, -1};
        return {426, R"({"error":"this app is older than the server: update the app"})", {}, -1};
    };
    Backend b(server.url());
    QString err;
    bool done = false;
    b.call("GET", "/projects", {}, [&](const QString &e, const QVariant &) { err = e; done = true; });
    QTRY_VERIFY(done);
    QCOMPARE(err, QString("this app is older than the server: update the app"));
    QTRY_COMPARE(b.serverUpdate(), QString("app-too-old"));
    QCOMPARE(server.to("/api/v1/whoami").size(), 1);
    bool again = false;
    b.call("GET", "/projects", {}, [&](const QString &, const QVariant &) { again = true; });
    QTRY_VERIFY(again); // (a second /whoami would have been asked before this answer came)
    bool after = false;
    b.call("GET", "/inbox", {}, [&](const QString &, const QVariant &) { after = true; });
    QTRY_VERIFY(after);
    QCOMPARE(server.to("/api/v1/whoami").size(), 1); // (once)
}

// Settings → Server's update card, the blocking screen and the tools step (pictures with
// SB_SHOTS): an older server is offered the release this app pins; a package's, a build from
// before the releases and a newer server say what to do instead; levels that don't fit
// cover the window.
void SwitchboardTests::updateBanner() {
    QTemporaryDir config; // (which server the app chose: another computer)
    QVERIFY(config.isValid());
    const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    auto restore = qScopeGuard([&] { oldXdg.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldXdg); });
    Swbctl sw;
    Swbctl::Lock lock;
    lock.version = "0.9.0";
    lock.repo = "o/r";
    lock.assets.insert("swbctl-" + QString("linux-") + (Swbctl::ownArch().isEmpty() ? "amd64" : Swbctl::ownArch()), Swbctl::Asset{QByteArray(64, 'a'), 10});
    sw.setLock(lock);
    sw.setOverride({});
    QmlHarness h(900, 560);
    Clipboard clipboard;
    h.backend.setSwbctl(&sw);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    h.view.rootContext()->setContextProperty("swbctl", &sw);
    QCOMPARE(Backend::appVersion(), QString("1.0.0"));
    QDir().mkpath(config.path() + "/switchboard");
    writeFile(config.path() + "/switchboard/server", "https://box.tail1234.ts.net\n");
    h.backend.m_server = QVariantMap{{"version", "0.8.0"}, {"api", 2}, {"api_min", 1}, {"arch", "amd64"}, {"updatable", true}};
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls\nScrollView { contentWidth: availableWidth; ServerPane { width: parent.width - 48; x: 24; y: 24 } }"), qPrintable(h.warnings.join("\n")));
    QCOMPARE(h.backend.serverUpdate(), QString("update"));
    QVERIFY(h.texts().contains("The server runs an older version. Update it to Switchboard 0.9.0: chats keep running, and machines follow on their own."));
    QVERIFY(h.texts().contains("Update server"));
    QVERIFY(h.texts().contains("Switchboard 0.9.0"));
    h.shot("server-update-offer");
    h.backend.setUpdating(QStringLiteral("Downloading Switchboard 0.9.0 for the server: 12.0 of 38.0 MB"));
    QTRY_VERIFY(h.texts().contains("Downloading Switchboard 0.9.0 for the server: 12.0 of 38.0 MB"));
    h.shot("server-update-downloading");
    h.backend.setUpdating(QString());
    auto as = [&](const QVariantMap &m, const QString &want, const QString &text) {
        h.backend.m_server = m;
        emit h.backend.serverChanged();
        QCOMPARE(h.backend.serverUpdate(), want);
        QTRY_VERIFY2(h.texts().contains(text), qPrintable(want + ": " + h.texts()));
        h.shot("server-update-" + want);
    };
    as({{"version", "0.8.0"}, {"api", 2}, {"api_min", 1}, {"updatable", false}}, "package", "installed there by a package");
    as({{"version", "0.1.0.r900.g1e276b0"}, {"updatable", true}}, "by-hand", "from before Switchboard's releases");
    as({{"version", "1.2.0"}, {"api", Backend::clientApi + 1}, {"api_min", 1}}, "app-older", "The server is newer than this app: everything works");
    QVERIFY(!h.texts().contains("Update server"));
    as({{"version", "1.2.0"}, {"api", Backend::clientApi + 1}, {"api_min", Backend::clientApi + 1}}, "app-too-old", "This app is too old for this server: update the app.");
    h.backend.m_server = QVariantMap{{"version", "0.9.0"}, {"api", 2}, {"api_min", 1}};
    emit h.backend.serverChanged();
    QTRY_VERIFY(!h.texts().contains("Update server") && !h.texts().contains("newer than this app"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));

    // the blocking screen
    QmlHarness v(900, 600);
    v.backend.setSwbctl(&sw);
    v.view.rootContext()->setContextProperty("swbctl", &sw);
    v.backend.m_server = QVariantMap{{"version", "1.2.0"}, {"api", Backend::clientApi + 1}, {"api_min", Backend::clientApi + 1}};
    QVERIFY2(v.load("import QtQuick\nItem { VersionBlock { objectName: \"block\"; anchors.fill: parent } }"), qPrintable(v.warnings.join("\n")));
    auto *block = qobject_cast<QQuickItem *>(v.find("block"));
    QVERIFY(block && block->isVisible());
    QVERIFY(v.texts().contains("This app is too old for this server"));
    QVERIFY(!v.texts().contains("Update server"));
    v.shot("version-block-app-too-old");
    v.backend.m_clientApiMin = 2; // (an app that needs level 2: today's takes 1 on)
    v.backend.m_server = QVariantMap{{"version", "0.0.9"}, {"api", 1}, {"api_min", 1}, {"updatable", true}};
    emit v.backend.serverChanged();
    QTRY_VERIFY(v.texts().contains("This server is too old for this app"));
    QVERIFY(v.texts().contains("Update server"));
    v.shot("version-block-server-too-old");
    v.backend.m_server = QVariantMap{{"version", "0.9.0"}, {"api", 2}, {"api_min", 1}};
    emit v.backend.serverChanged();
    QTRY_VERIFY(!block->isVisible());
    QVERIFY2(v.warnings.isEmpty(), qPrintable(v.warnings.join("\n")));
}

// "Getting Switchboard's tools": while it downloads, how far; when it can't, why, with Try
// again and a file to choose.
void SwitchboardTests::toolsStepShowsDownload() {
    if (Swbctl::ownArch().isEmpty())
        QSKIP("not an amd64 or arm64 computer");
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QByteArray good(3 * 1048576, 'x');
    Swbctl sw;
    Swbctl::Lock lock;
    lock.version = "0.9.0";
    lock.repo = "o/r";
    lock.assets.insert("swbctl-linux-" + Swbctl::ownArch(), Swbctl::Asset{QCryptographicHash::hash(good, QCryptographicHash::Sha256).toHex(), good.size()});
    sw.setLock(lock);
    sw.setOverride({});
    sw.setDir(tmp.path());
    sw.setSeeds({});
    ReleaseHost host;
    host.handle = [](const ReleaseHost::Req &) { return ReleaseHost::Resp{404, "{}", {}, -1}; };
    sw.setSource(Swbctl::Source{host.url(), false});
    QmlHarness h(640, 260);
    h.view.rootContext()->setContextProperty("swbctl", &sw);
    QVERIFY2(h.load("import QtQuick\nItem { ToolsStep { objectName: \"tools\"; x: 24; y: 24; width: parent.width - 48 } }"), qPrintable(h.warnings.join("\n")));
    auto *tools = qobject_cast<QQuickItem *>(h.find("tools"));
    QVERIFY(tools && !tools->isVisible());
    QVERIFY(!ensureNow(sw).isEmpty());
    QTRY_VERIFY(tools->isVisible());
    QVERIFY(h.texts().contains("Getting Switchboard's tools"));
    QVERIFY2(h.texts().contains("has no files on GitHub"), qPrintable(h.texts()));
    QVERIFY(h.texts().contains("Try again") && h.texts().contains("Choose a file…"));
    h.shot("tools-failed");
    // downloading: how far (the server holds the answer back a moment)
    host.handle = [&](const ReleaseHost::Req &r) {
        if (r.path.endsWith("/manifest.json"))
            return ReleaseHost::Resp{200, testManifest("0.9.0", "swbctl-linux-" + Swbctl::ownArch(), good), {}, -1};
        if (r.path.endsWith("/manifest.json.sig"))
            return ReleaseHost::Resp{200, testSigLine(), {}, -1};
        return ReleaseHost::Resp{200, good, {}, -1};
    };
    sw.retry();
    QTRY_COMPARE(sw.state(), QString("downloading"));
    QTRY_VERIFY(h.texts().contains("swbctl 0.9.0, once"));
    h.shot("tools-downloading");
    QTRY_VERIFY_WITH_TIMEOUT(sw.state() != "downloading", 10000);
    // Cancel, while it downloads: stopped at once, with Try again
    QFile::remove(tmp.path() + "/swbctl-0.9.0");
    QFile::remove(tmp.path() + "/swbctl-0.9.0.sig");
    host.handle = [&](const ReleaseHost::Req &r) {
        if (r.path.endsWith("/manifest.json"))
            return ReleaseHost::Resp{200, testManifest("0.9.0", "swbctl-linux-" + Swbctl::ownArch(), good), {}, -1};
        if (r.path.endsWith("/manifest.json.sig"))
            return ReleaseHost::Resp{200, testSigLine(), {}, -1};
        return ReleaseHost::Resp{200, good, {}, 1048576, true}; // (1 MB, then nothing)
    };
    sw.retry();
    QTRY_COMPARE(sw.state(), QString("downloading"));
    auto *cancel = qobject_cast<QQuickItem *>(h.find("toolsCancel"));
    QVERIFY(cancel);
    QTRY_VERIFY(cancel->isVisible());
    QTRY_VERIFY(sw.received() > 0);
    h.shot("tools-cancel");
    h.click(cancel);
    QTRY_COMPARE(sw.state(), QString("failed"));
    QVERIFY2(h.texts().contains("Stopped: Switchboard's tools weren't fetched."), qPrintable(h.texts()));
    QVERIFY(h.texts().contains("Try again"));
    QVERIFY(QDir(tmp.path()).entryList({"*.part"}, QDir::Files).isEmpty());
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The download, hardened: the managed folder is the user's alone; two app instances fetch
// at once without clashing; a refusal is answered from its headers (its body never read); a
// stall, the total deadline and Cancel each end it, leaving nothing; a test source's redirects
// stay on this computer; errors name a host, never a URL. A signature swbctl itself doesn't
// verify isn't kept.
void SwitchboardTests::swbctlDownloadHardened() {
    const QString arch = Swbctl::ownArch();
    if (arch.isEmpty())
        QSKIP("not an amd64 or arm64 computer");
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString dir = tmp.path() + "/bin", asset = "swbctl-linux-" + arch, target = dir + "/swbctl-0.9.0";
    const QByteArray good = "#!/bin/sh\necho '{\"version\":\"0.9.0\",\"api\":2,\"api_min\":1,\"setup_schema\":1}'\n";
    Swbctl::Lock lock;
    lock.version = "0.9.0";
    lock.repo = "o/r";
    lock.assets.insert(asset, Swbctl::Asset{QCryptographicHash::hash(good, QCryptographicHash::Sha256).toHex(), good.size()});
    ReleaseHost host, elsewhere; // (elsewhere: another port of the same host)
    const QString pubDir = "/o/r/releases/download/v0.9.0/", pub = pubDir + asset;
    const QByteArray manifest = testManifest("0.9.0", asset, good);
    auto fresh = [&](bool test = true) {
        auto sw = std::make_unique<Swbctl>();
        sw->setOverride({});
        sw->setLock(lock);
        sw->setDir(dir);
        sw->setSeeds({});
        sw->setSource(Swbctl::Source{host.url(), test});
        return sw;
    };
    // binary: how the binary is answered (manifest and signature as they are)
    auto serve = [&](std::function<ReleaseHost::Resp()> binary) {
        host.handle = [=](const ReleaseHost::Req &r) {
            if (r.path == pubDir + "manifest.json")
                return ReleaseHost::Resp{200, manifest, {}, -1};
            if (r.path == pubDir + "manifest.json.sig")
                return ReleaseHost::Resp{200, testSigLine(), {}, -1};
            if (r.path == pub)
                return binary();
            return ReleaseHost::Resp{404, "{}", {}, -1};
        };
    };
    auto leftovers = [&] { return QDir(dir).entryList({"*.part"}, QDir::Files | QDir::Hidden); };
    auto clear = [&] {
        QFile::remove(target);
        QFile::remove(target + ".sig");
    };
    const auto others = QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther;
    serve([&] { return ReleaseHost::Resp{200, good, {}, -1}; });

    // the managed folder: made the user's alone; refused while others can write to it
    QVERIFY(QDir().mkpath(dir));
    QVERIFY(QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ExeGroup));
    QCOMPARE(ensureNow(*fresh()), QString());
    QCOMPARE(QFileInfo(dir).permissions() & others, QFileDevice::Permissions());
    QVERIFY(QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::WriteOther | QFile::ExeOther));
    QString err = ensureNow(*fresh());
    QVERIFY2(err.contains("Others can write to " + dir), qPrintable(err));
    QVERIFY(QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

    // two instances at once: each downloads into a file of its own, both end with the pin
    clear();
    host.log.clear();
    {
        auto a = fresh(), b = fresh();
        QString ea = "(no answer)", eb = "(no answer)";
        a->ensure([&](const QString &e) { ea = e; });
        b->ensure([&](const QString &e) { eb = e; });
        QTRY_VERIFY_WITH_TIMEOUT(ea != "(no answer)" && eb != "(no answer)", 20000);
        QCOMPARE(ea, QString());
        QCOMPARE(eb, QString());
        QCOMPARE(host.to(pub).size(), 2);
        QCOMPARE(readFile(target), good);
        QCOMPARE(readFile(target + ".sig"), Swbctl::updateSig(manifest, testSigLine()));
        QVERIFY(leftovers().isEmpty());
    }

    // a refusal is answered from its headers: a 500 whose body never ends doesn't hold it
    clear();
    host.handle = [&](const ReleaseHost::Req &) { return ReleaseHost::Resp{500, QByteArray(100000, 'x'), {}, 10, true}; };
    QElapsedTimer t;
    t.start();
    err = ensureNow(*fresh());
    QVERIFY2(err.contains("HTTP 500 from 127.0.0.1"), qPrintable(err));
    QVERIFY2(t.elapsed() < 5000, qPrintable(QString::number(t.elapsed())));
    // a redirect's body neither
    host.handle = [&](const ReleaseHost::Req &r) {
        if (r.path == pubDir + "manifest.json")
            return ReleaseHost::Resp{302, QByteArray(100000, 'x'), {{"Location", (host.url() + "/moved/manifest.json").toUtf8()}}, 10, true};
        return ReleaseHost::Resp{404, "{}", {}, -1};
    };
    t.restart();
    err = ensureNow(*fresh());
    QCOMPARE(host.to("/moved/manifest.json").size(), 1);
    QVERIFY2(t.elapsed() < 5000, qPrintable(QString::number(t.elapsed())));

    // a stall: nothing for the stall time ends it, leaving nothing
    serve([&] { return ReleaseHost::Resp{200, good, {}, 5, true}; });
    {
        auto sw = fresh();
        sw->setTimeouts(800, 60000, 60000, 60000);
        t.restart();
        err = ensureNow(*sw);
        QVERIFY2(err.contains("the download from 127.0.0.1 broke off"), qPrintable(err));
        QVERIFY2(t.elapsed() < 8000, qPrintable(QString::number(t.elapsed())));
        QVERIFY(leftovers().isEmpty());
        QVERIFY(!QFileInfo::exists(target));
    }
    // the total deadline: a download that goes on past it ends
    {
        auto sw = fresh();
        sw->setTimeouts(60000, 1000, 60000, 60000);
        t.restart();
        err = ensureNow(*sw);
        QVERIFY2(err.contains("127.0.0.1 took too long"), qPrintable(err));
        QVERIFY2(t.elapsed() < 8000, qPrintable(QString::number(t.elapsed())));
        QVERIFY(leftovers().isEmpty());
    }
    // Cancel: at once, nothing left, and Try again works
    {
        auto sw = fresh();
        host.log.clear();
        QString got = "(no answer)";
        sw->ensure([&](const QString &e) { got = e; });
        QTRY_VERIFY(!host.to(pub).isEmpty());
        QCOMPARE(sw->state(), QString("downloading"));
        sw->cancel();
        QVERIFY2(got.contains("Stopped"), qPrintable(got));
        QCOMPARE(sw->state(), QString("failed"));
        QVERIFY(leftovers().isEmpty());
        serve([&] { return ReleaseHost::Resp{200, good, {}, -1}; });
        QCOMPARE(ensureNow(*sw), QString());
        QCOMPARE(readFile(target), good);
    }

    // a test source's redirects stay on this computer
    clear();
    host.handle = [&](const ReleaseHost::Req &) { return ReleaseHost::Resp{302, {}, {{"Location", "http://example.invalid/manifest.json"}}, -1}; };
    err = ensureNow(*fresh());
    QVERIFY2(err.contains("redirected to example.invalid, off this computer"), qPrintable(err));
    // errors name the host, never a URL (a signed storage URL carries its secret in the query)
    host.handle = [&](const ReleaseHost::Req &) {
        return ReleaseHost::Resp{302, {}, {{"Location", (elsewhere.url() + "/store/manifest.json?X-Amz-Signature=s3cret").toUtf8()}}, -1};
    };
    elsewhere.handle = [&](const ReleaseHost::Req &) { return ReleaseHost::Resp{503, "{}", {}, -1}; };
    err = ensureNow(*fresh());
    QVERIFY2(err.contains("HTTP 503 from 127.0.0.1") && !err.contains("s3cret") && !err.contains("/store/"), qPrintable(err));

    // a signature this very swbctl doesn't verify (`release verify --update-sig` fails) isn't kept
    const QByteArray picky = "#!/bin/sh\n[ \"$1\" = release ] && exit 1\necho '{\"version\":\"0.9.0\",\"api\":2,\"api_min\":1,\"setup_schema\":1}'\n";
    clear();
    lock.assets.insert(asset, Swbctl::Asset{QCryptographicHash::hash(picky, QCryptographicHash::Sha256).toHex(), picky.size()});
    const QByteArray pickyManifest = testManifest("0.9.0", asset, picky);
    host.handle = [&](const ReleaseHost::Req &r) {
        if (r.path == pubDir + "manifest.json")
            return ReleaseHost::Resp{200, pickyManifest, {}, -1};
        if (r.path == pubDir + "manifest.json.sig")
            return ReleaseHost::Resp{200, testSigLine(), {}, -1};
        if (r.path == pub)
            return ReleaseHost::Resp{200, picky, {}, -1};
        return ReleaseHost::Resp{404, "{}", {}, -1};
    };
    QCOMPARE(ensureNow(*fresh()), QString());
    QCOMPARE(readFile(target), picky);
    QVERIFY(!QFileInfo::exists(target + ".sig"));
}

// SwbctlRun, how every caller reads swbctl's setup protocol: hello first with this app's
// schema; lines that aren't events skipped; nothing after the end; a line over 1 MiB, silence,
// the deadline, an exit without an end each end it with why; stderr drained as it comes; a
// child that ignores SIGTERM killed after the grace; one going away gets its moment to clean up.
void SwitchboardTests::swbctlRunReadsProtocol() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    int n = 0;
    struct Got {
        QStringList types;
        QString error = "(no answer)";
        int code = 0;
        qint64 ms = 0;
        QString tail;
    };
    auto run = [&](const QByteArray &body, int totalMs = 0, int idleMs = 0, std::function<void(SwbctlRun *)> meanwhile = {}) {
        const QString path = tmp.path() + "/s" + QString::number(++n);
        writeFile(path, "#!/bin/sh\n" + body, true);
        auto *r = new SwbctlRun(path, {}, totalMs, idleMs, nullptr);
        Got g;
        QObject::connect(r, &SwbctlRun::event, r, [&g](const QJsonObject &e) { g.types << e.value("type").toString(); });
        QObject::connect(r, &SwbctlRun::over, r, [&g, r](int code, const QString &error) {
            g.code = code;
            g.error = error;
            g.tail = r->stderrTail();
        });
        QElapsedTimer t;
        t.start();
        r->start();
        r->closeInput();
        if (meanwhile)
            meanwhile(r);
        if (!QTest::qWaitFor([&] { return g.error != "(no answer)"; }, 20000))
            g.error = "(timed out)";
        g.ms = t.elapsed();
        return g;
    };
    const QByteArray hello = "echo '{\"type\":\"hello\",\"schema\":1,\"swbctl\":\"0.9.0\",\"command\":\"t\"}'\n";

    Got g = run(hello + "echo 'not json'\necho '[1]'\necho '{\"type\":\"plan\",\"steps\":[]}'\necho '{\"type\":\"done\"}'\necho '{\"type\":\"error\",\"message\":\"late\"}'\n");
    QCOMPARE(g.error, QString());
    QCOMPARE(g.types, (QStringList{"hello", "plan", "done"}));
    // a last line without its newline still counts
    g = run(hello + "printf '{\"type\":\"done\"}'\n");
    QCOMPARE(g.error, QString());
    QCOMPARE(g.types, (QStringList{"hello", "done"}));
    g = run("echo '{\"type\":\"plan\",\"steps\":[]}'\n" + hello + "echo '{\"type\":\"done\"}'\n");
    QVERIFY2(g.error.contains("didn't start with the setup protocol's hello"), qPrintable(g.error));
    QVERIFY(g.types.isEmpty());
    g = run("echo '{\"type\":\"hello\",\"schema\":2}'\necho '{\"type\":\"done\"}'\n");
    QVERIFY2(g.error.contains("setup protocol 2; this app needs 1"), qPrintable(g.error));
    QVERIFY(g.types.isEmpty());
    // a line over 1 MiB: with no newline (it would grow forever), and with one; stopped at once
    g = run(hello + "head -c 1100000 /dev/zero | tr '\\0' a\nexec sleep 30\n");
    QVERIFY2(g.error.contains("longer than 1 MiB"), qPrintable(g.error));
    QVERIFY2(g.ms < 8000, qPrintable(QString::number(g.ms)));
    g = run(hello + "head -c 1100000 /dev/zero | tr '\\0' a; echo\necho '{\"type\":\"done\"}'\n");
    QVERIFY2(g.error.contains("longer than 1 MiB"), qPrintable(g.error));
    QCOMPARE(g.types, QStringList{"hello"});
    // silence, and the deadline
    g = run(hello + "exec sleep 30\n", 0, 600);
    QVERIFY2(g.error.contains("said nothing for 1 s"), qPrintable(g.error));
    QVERIFY2(g.ms < 8000, qPrintable(QString::number(g.ms)));
    g = run(hello + "while :; do echo '{\"type\":\"progress\",\"id\":\"x\",\"done\":1,\"total\":2}'; sleep 0.1; done\n", 1000, 600);
    QVERIFY2(g.error.contains("didn't finish in 1 min"), qPrintable(g.error));
    QVERIFY2(g.ms < 8000, qPrintable(QString::number(g.ms)));
    // an end without a word: why, with stderr's tail
    g = run(hello + "echo boom >&2\nexit 3\n");
    QCOMPARE(g.error, QString("swbctl stopped without finishing (exit 3): boom"));
    // stderr drained as it comes (2 MB of it doesn't block swbctl), its tail kept
    g = run("head -c 2000000 /dev/zero | tr '\\0' e >&2\necho tail-end >&2\n" + hello + "echo '{\"type\":\"done\"}'\n", 20000);
    QCOMPARE(g.error, QString());
    QVERIFY(g.tail.endsWith("tail-end") && g.tail.size() <= 8192);
    // a child that ignores SIGTERM: killed once the grace is over, and it says why it stopped
    SwbctlRun::setStopGraceMs(500);
    const auto grace = qScopeGuard([] { SwbctlRun::setStopGraceMs(10000); });
    QElapsedTimer stopped;
    g = run("trap '' TERM\n" + hello + "while :; do sleep 0.1; done\n", 0, 0, [&](SwbctlRun *r) {
        QTest::qWait(100);
        stopped.start();
        r->stop("asked to");
    });
    QCOMPARE(g.error, QString("asked to"));
    QVERIFY2(stopped.elapsed() >= 400 && stopped.elapsed() < 8000, qPrintable(QString::number(stopped.elapsed())));
    // one whose owner goes away: SIGTERM, and a moment for swbctl's clean-up before it's gone
    const QString cleaned = tmp.path() + "/cleaned";
    writeFile(tmp.path() + "/cleanup", "#!/bin/sh\ntrap 'echo done > " + cleaned.toUtf8() + "; exit 0' TERM\n" + hello + "while :; do sleep 0.1; done\n", true);
    {
        auto *owner = new QObject;
        auto *r = new SwbctlRun(tmp.path() + "/cleanup", {}, 0, 0, owner);
        bool said = false;
        QObject::connect(r, &SwbctlRun::event, r, [&said] { said = true; });
        r->start();
        QTRY_VERIFY(said);
        delete owner; // (returns at once: the app isn't held while swbctl cleans up)
        QTRY_COMPARE(readFile(cleaned), QByteArray("done\n"));
    }
    // a hash whose owner is gone by its end: the file is freed, nobody is answered
    {
        writeFile(tmp.path() + "/big", QByteArray(8 << 20, 'x'), false);
        auto *f = new QFile(tmp.path() + "/big");
        QVERIFY(f->open(QIODevice::ReadOnly));
        QPointer<QFile> fileAlive(f);
        auto *ctx = new QObject;
        bool answered = false;
        sha256OffThread(f, ctx, [&answered](const QByteArray &) { answered = true; });
        delete ctx;
        QThreadPool::globalInstance()->waitForDone();
        QTRY_VERIFY(!fileAlive);
        QVERIFY(!answered);
        QByteArray sum;
        auto *g = new QFile(tmp.path() + "/big");
        QVERIFY(g->open(QIODevice::ReadOnly));
        QObject alive;
        sha256OffThread(g, &alive, [&sum](const QByteArray &s) { sum = s; });
        QTRY_VERIFY(!sum.isEmpty());
        QCOMPARE(sum, QCryptographicHash::hash(QByteArray(8 << 20, 'x'), QCryptographicHash::Sha256).toHex());
        QCOMPARE(g->pos(), 0);
        delete g;
    }
    // one left cleaning up when the app quits: the quit waits for it too
    const QString cleaned2 = tmp.path() + "/cleaned2";
    writeFile(tmp.path() + "/cleanup2", "#!/bin/sh\ntrap 'sleep 0.5; echo done > " + cleaned2.toUtf8() + "; exit 0' TERM\n" + hello + "while :; do sleep 0.1; done\n", true);
    {
        auto *owner = new QObject;
        auto *r = new SwbctlRun(tmp.path() + "/cleanup2", {}, 0, 0, owner);
        bool said = false;
        QObject::connect(r, &SwbctlRun::event, r, [&said] { said = true; });
        r->start();
        QTRY_VERIFY(said);
        delete owner;
        QVERIFY(!QFileInfo::exists(cleaned2));
        SwbctlRun::quitting();
        QCOMPARE(readFile(cleaned2), QByteArray("done\n"));
    }
}

// Update server checks what it uploads against the pin: the file swbctl fetched for the
// server's CPU must be the lock's (size and SHA-256, read from the very handle it uploads),
// its signature must name that file, and a CPU the lock has no entry for is refused. Nothing
// is uploaded otherwise.
void SwitchboardTests::updateServerChecksThePin() {
    const QString own = Swbctl::ownArch();
    if (own.isEmpty())
        QSKIP("not an amd64 or arm64 computer");
    const QString serverArch = own == "amd64" ? "arm64" : "amd64", serverAsset = "swbctl-linux-" + serverArch;
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString d = tmp.path(), dir = d + "/managed";
    QVERIFY(QDir().mkpath(dir));
    // the managed copy: `release fetch` prints d/fetch; it verifies anything
    const QByteArray script = QString("#!/bin/sh\nd='%1'\nprintf '%s\\n' \"$*\" >> \"$d/argv\"\ncase \"$1 $2\" in\n"
                                      "  'release fetch') cat \"$d/fetch\"; exit 0 ;;\n  'release verify') exit 0 ;;\nesac\n"
                                      "echo '{\"version\":\"0.9.0\",\"api\":2,\"api_min\":1,\"protocol\":3,\"setup_schema\":1}'\n").arg(d).toUtf8();
    const QByteArray bin = "the 0.9.0 binary for " + serverArch.toUtf8();
    Swbctl::Lock lock;
    lock.version = "0.9.0";
    lock.repo = "o/r";
    lock.assets.insert("swbctl-linux-" + own, Swbctl::Asset{QCryptographicHash::hash(script, QCryptographicHash::Sha256).toHex(), script.size()});
    lock.assets.insert(serverAsset, Swbctl::Asset{QCryptographicHash::hash(bin, QCryptographicHash::Sha256).toHex(), bin.size()});
    writeFile(dir + "/swbctl-0.9.0", script, true);
    writeFile(dir + "/swbctl-0.9.0.sig", Swbctl::updateSig(testManifest("0.9.0", "swbctl-linux-" + own, script), testSigLine()));
    ReleaseHost server;
    Swbctl sw;
    sw.setOverride({});
    sw.setLock(lock);
    sw.setDir(dir);
    sw.setSeeds({});
    sw.setSource(Swbctl::Source{server.url(), true});
    QCOMPARE(ensureNow(sw), QString());
    QVERIFY(sw.pinned());
    writeFile(d + "/fetch", QString(R"({"type":"hello","schema":1,"swbctl":"0.9.0","command":"release fetch"}
{"type":"result","version":"0.9.0","arch":"%1","binary":"%2/bin","update_sig":"%2/bin.sig"}
{"type":"done"}
)").arg(serverArch, d).toUtf8());
    auto files = [&](const QByteArray &b, const QByteArray &named) {
        writeFile(d + "/bin", b);
        writeFile(d + "/bin.sig", Swbctl::updateSig(testManifest("0.9.0", serverAsset, named), testSigLine()));
    };
    QString running = "0.8.0";
    server.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
        if (r.path == "/api/v1/server/update" && r.method == "POST") {
            running = "0.9.0";
            return {202, R"({"version":"0.9.0"})", {}, -1};
        }
        if (r.path.startsWith("/api/v1/server/update/"))
            return {200, R"({"ok":true})", {}, -1};
        if (r.path == "/api/v1/health" || r.path == "/api/v1/whoami")
            return {200, QJsonDocument(QJsonObject{{"version", running}, {"api", 2}, {"api_min", 1}, {"arch", serverArch}, {"updatable", true}}).toJson(), {}, -1};
        return {200, "[]", {}, -1};
    };
    QJSEngine js;
    Backend b(server.url());
    b.m_waitMs = 50; // (it asks whether the server is back every 50 ms, not every second)
    b.setSwbctl(&sw);
    b.setEngine(&js);
    js.evaluate("var got = undefined; function cb(e) { got = e }");
    auto update = [&] {
        running = "0.8.0";
        b.m_server = QVariantMap{{"version", "0.8.0"}, {"api", 2}, {"api_min", 1}, {"arch", serverArch}, {"updatable", true}};
        server.log.clear();
        js.evaluate("got = undefined");
        b.updateServer(js.globalObject().property("cb"));
        if (!QTest::qWaitFor([&] { return !js.globalObject().property("got").isUndefined(); }, 20000))
            return QString("(no answer)");
        const QJSValue g = js.globalObject().property("got");
        return g.isUndefined() ? QString("(no answer)") : g.isNull() ? QString() : g.toString();
    };
    auto uploads = [&] { return server.to("/api/v1/server/update/swbctl").size() + server.to("/api/v1/server/update/swbctl.sig").size(); };

    // the pinned file, signed for it: uploaded as it was checked
    files(bin, bin);
    QCOMPARE(update(), QString());
    QCOMPARE(server.to("/api/v1/server/update/swbctl").value(0).body, bin);
    QCOMPARE(server.to("/api/v1/server/update/swbctl.sig").value(0).body, readFile(d + "/bin.sig"));
    QCOMPARE(QJsonDocument::fromJson(server.to("/api/v1/server/update").value(0).body).object().value("binary_sha256").toString(),
             QString::fromLatin1(QCryptographicHash::hash(bin, QCryptographicHash::Sha256).toHex()));
    // another file than the pin (same size): nothing uploaded
    QByteArray other = bin;
    other[0] = 'T';
    files(other, other);
    QString err = update();
    QVERIFY2(err.contains("isn't the file this app pins") && err.contains("nothing was uploaded"), qPrintable(err));
    QCOMPARE(uploads(), 0);
    // the pinned file, with a signature that names another: nothing uploaded
    files(bin, other);
    err = update();
    QVERIFY2(err.contains("doesn't name the file this app pins"), qPrintable(err));
    QCOMPARE(uploads(), 0);
    // no signature at all
    files(bin, bin);
    QFile::remove(d + "/bin.sig");
    err = update();
    QVERIFY2(err.contains("doesn't name the file this app pins"), qPrintable(err));
    QCOMPARE(uploads(), 0);
    // a CPU the lock has no entry for
    lock.assets.remove(serverAsset);
    sw.setLock(lock);
    files(bin, bin);
    err = update();
    QVERIFY2(err.contains("pins no Switchboard 0.9.0 for the server's CPU (" + serverArch + ")"), qPrintable(err));
    QCOMPARE(uploads(), 0);
}

// The app and the server can't work together (Android's rule, Switchboard.kt): nothing but
// /whoami is sent (no loads, no stream), /whoami is asked every 30 s and when the window comes
// back, and its changing lifts the block and reloads everything.
void SwitchboardTests::streamWaitsWhileTooOld() {
    ReleaseHost server;
    bool tooOld = true;
    server.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
        if (r.path == "/api/v1/whoami" || r.path == "/api/v1/health")
            return {200, tooOld ? R"({"version":"1.4.0","api":99,"api_min":99,"arch":"amd64","updatable":true})" : R"({"version":"99.0.0","api":2,"api_min":1,"arch":"amd64","updatable":true})", {}, -1};
        if (tooOld)
            return {426, R"({"error":"this app is older than the server: update the app"})", {}, -1};
        if (r.path.startsWith("/api/v1/stream"))
            return {200, ": hi\n\n", {{"Content-Type", "text/event-stream"}}, -1, true};
        if (r.path == "/api/v1/last_event")
            return {200, R"({"id":1})", {}, -1};
        return {200, "[]", {}, -1};
    };
    Backend b(server.url());
    b.m_whoamiPoll.setInterval(400);
    auto count = [&](const QString &prefix) {
        int n = 0;
        for (const auto &r : server.log)
            n += r.path.startsWith(prefix);
        return n;
    };
    auto others = [&] { return int(server.log.size()) - count("/api/v1/whoami") - count("/api/v1/health"); };
    b.refresh();
    // a load asked as the window opens, before /whoami answered: it waits for it, then isn't sent
    QString early;
    b.call("GET", "/machines", {}, [&](const QString &e, const QVariant &) { early = e; });
    QTRY_COMPARE(b.serverUpdate(), QString("app-too-old"));
    QTRY_VERIFY(early.contains("can't work together"));
    QVERIFY(b.connected()); // (it answered: the block says the rest)
    QCOMPARE(b.error(), QString());
    QTRY_VERIFY(b.m_whoamiPoll.isActive());
    const int before = others(), whoamis = count("/api/v1/whoami");
    QCOMPARE(before, 0); // (/whoami first: not even the start's loads went)
    // several reconnect ticks (1.5 s each) and polls: only /whoami
    QTRY_VERIFY_WITH_TIMEOUT(count("/api/v1/whoami") >= whoamis + 6, 15000);
    QCOMPARE(others(), before);
    QCOMPARE(count("/api/v1/stream"), 0);
    bool refused = false;
    b.call("GET", "/projects", {}, [&](const QString &e, const QVariant &) { refused = e.contains("can't work together"); });
    QVERIFY(!refused); // (answered later, as a request would be: never inside the call)
    QTRY_VERIFY(refused); // (not sent at all)
    QCOMPARE(others(), before);
    // nor the requests that don't go through call(): text, a download (an export too), a
    // blob, an attachment; QML's blob requests have no origin to go to
    QCOMPARE(b.gate("/export"), Backend::Gate::Refused);
    QCOMPARE(b.gate("/server/update"), Backend::Gate::Go);
    QVERIFY(b.origin().isEmpty());
    QJSEngine js;
    b.setEngine(&js);
    js.evaluate("var got = {}; function cb(name) { return function (e) { got[name] = e } }");
    QTemporaryDir out;
    b.requestText("/memory/RULES.md", js.evaluate("cb('text')"));
    b.download("/export", out.path() + "/export.tar", QJSValue(), js.evaluate("cb('download')"));
    b.uploadAttachment("/threads/th_1", QUrl::fromLocalFile(out.path() + "/x").toString(), "x", QJSValue(), js.evaluate("cb('attachment')"));
    QSignalSpy toast(&b, &Backend::toast);
    b.cacheBlob(QString(64, 'a'), "a.png", [](const QString &) {});
    for (const char *k : {"text", "download", "attachment"})
        QTRY_VERIFY2(js.evaluate(QString("got['%1']").arg(k)).toString().contains("can't work together"), k);
    QTRY_VERIFY(!toast.isEmpty() && toast.first().first().toString().contains("can't work together"));
    QCOMPARE(others(), before);
    b.setEngine(nullptr);
    // the window comes back: /whoami at once
    b.m_whoamiPoll.setInterval(60000);
    b.m_whoamiPoll.start();
    const int focused = count("/api/v1/whoami");
    emit qobject_cast<QGuiApplication *>(QCoreApplication::instance())->applicationStateChanged(Qt::ApplicationActive);
    QTRY_COMPARE(count("/api/v1/whoami"), focused + 1);
    // the server serves this app again: everything reloads, and the stream opens
    tooOld = false;
    emit qobject_cast<QGuiApplication *>(QCoreApplication::instance())->applicationStateChanged(Qt::ApplicationActive);
    QTRY_COMPARE_WITH_TIMEOUT(b.serverUpdate(), QString(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(count("/api/v1/projects") >= 1 && count("/api/v1/stream") >= 1, 5000);
    QVERIFY(!b.m_whoamiPoll.isActive());
    QVERIFY(!b.m_tooOldAsked);
}

// A cold start, as main() makes it (refresh(), then the window): every load reaches the server
// once. The start and the window's panes ask for the same things; one request answers both.
void SwitchboardTests::coldStartLoadsEachOnce() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    mw.custom = [](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path == "/whoami" || r.path == "/health") {
            body = R"({"version":"0.9.0","api":2,"api_min":1,"arch":"amd64","updatable":true})";
            return true;
        }
        if (r.path == "/last_event") {
            body = R"({"id":1})";
            return true;
        }
        if (r.path == "/backup") {
            body = "{}";
            return true;
        }
        if (r.path == "/threads") { // (one chat: its list landing is no change for the dashboard's usage)
            body = R"([{"id":"c1","project_id":"p1","kind":"orchestrator","title":"Main","status":"idle","created":1000,"updated":2000}])";
            return true;
        }
        return false;
    };
    mw.backend.refresh(); // (main(): before the window loads)
    std::unique_ptr<QQmlApplicationEngine> engine;
    QVERIFY(mw.open(engine, true)); // (the Dashboard, as the app opens)
    QTest::qWait(3000); // (the start's loads, the panes', and anything late)
    QMap<QString, int> n;
    QStringList order;
    for (const auto &r : mw.host.log) {
        n[r.method + " " + r.path]++;
        order << r.method + " " + r.path;
    }
    QCOMPARE(order.value(0), QString("GET /whoami")); // (first, before anything else)
    for (auto it = n.cbegin(); it != n.cend(); ++it) {
        if (it.key().endsWith("/stream"))
            continue; // (the event stream: reconnecting to a mock that closes it isn't a load)
        QVERIFY2(it.value() == 1, qPrintable(QString("%1 asked %2 times; all: %3").arg(it.key()).arg(it.value()).arg(order.join(", "))));
    }
}

// A load shared: asked twice at once, one request; asked after it finished, it goes (the server
// may have changed without an event); a change from here or an event while one is on its way
// sends it again after (its answer may predate the change), once.
void SwitchboardTests::loadsAreShared() {
    ReleaseHost server;
    QByteArray machines = "[]";
    server.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
        if (r.path == "/api/v1/machines")
            return {200, machines, {}, -1};
        return {200, "{}", {}, -1};
    };
    Backend b(server.url());
    auto gets = [&] { return int(server.to("/api/v1/machines").size()); };
    b.loadMachines();
    b.loadMachines(); // (at once: shares the first)
    QTRY_COMPARE(gets(), 1);
    QTRY_VERIFY(!b.m_loads.value("/machines").busy);
    QTest::qWait(200);
    QCOMPARE(gets(), 1);
    machines = R"([{"id":"m1","name":"box"}])"; // (changed on the server, no event)
    b.loadMachines(); // (after it finished: goes)
    QTRY_COMPARE(gets(), 2);
    QTRY_COMPARE(b.machines().size(), 1);
    // a change from here while one is on its way: it goes again after, once
    QTRY_VERIFY(!b.m_loads.value("/machines").busy);
    b.loadMachines();
    bool done = false;
    b.call("PATCH", "/machines/m1", QVariantMap{{"name", "box"}}, [&](const QString &, const QVariant &) { done = true; });
    b.loadMachines();
    b.loadMachines();
    QTRY_VERIFY(done);
    QTRY_COMPARE(gets(), 4);
    // an event while one is on its way: the same
    QTRY_VERIFY(!b.m_loads.value("/machines").busy);
    b.loadMachines();
    b.handleEvent(QVariantMap{{"type", "noop"}});
    b.loadMachines();
    QTRY_COMPARE(gets(), 6);
    QTest::qWait(300);
    QCOMPARE(gets(), 6);
    QVERIFY(!b.m_loads.value("/machines").busy);
}

// A server that's down: /whoami fails, and the calls that waited for it go (and fail) instead
// of waiting for ever
void SwitchboardTests::callsWaitingForWhoamiGoWhenItFails() {
    QTcpServer probe;
    QVERIFY(probe.listen(QHostAddress::LocalHost));
    const quint16 port = probe.serverPort();
    probe.close(); // (nothing listens there now)
    Backend b(QString("http://127.0.0.1:%1").arg(port));
    b.refresh();
    QVERIFY(b.m_whoamiAsking > 0);
    bool answered = false;
    b.call("GET", "/projects", {}, [&](const QString &e, const QVariant &) { answered = !e.isEmpty(); });
    QTRY_VERIFY_WITH_TIMEOUT(answered, 10000);
    QCOMPARE(b.m_whoamiAsking, 0);
}

// A stream refused with 426 though /whoami says the two fit (a proxy to another server, say):
// one try, /whoami asked once about it, then it waits for /whoami to change instead of
// reconnecting every 1.5 s.
void SwitchboardTests::streamHeldWhileWhoamiFits() {
    // refused: the stream itself, the /last_event it starts from, the chat list it loads
    // first, or every request but /whoami and /health (from a cold start)
    for (const QString refused : {"/api/v1/stream", "/api/v1/last_event", "/api/v1/threads", "*"}) {
        ReleaseHost server;
        QString version = "99.0.0"; // (above any pin: no update offer hides what is tested)
        bool refuse = true;
        server.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
            if (r.path == "/api/v1/whoami" || r.path == "/api/v1/health")
                return {200, QString(R"({"version":"%1","api":2,"api_min":1,"arch":"amd64","updatable":true})").arg(version).toUtf8(), {}, -1};
            if (refuse && (refused == "*" || r.path.startsWith(refused)))
                return {426, R"({"error":"this app is older than the server: update the app"})", {}, -1};
            if (r.path.startsWith("/api/v1/stream"))
                return {200, ": hi\n\n", {{"Content-Type", "text/event-stream"}}, -1, true};
            if (r.path == "/api/v1/last_event")
                return {200, R"({"id":1})", {}, -1};
            return {200, "[]", {}, -1};
        };
        Backend b(server.url());
        b.m_whoamiPoll.setInterval(60); // (a short poll: the test waits for six of them)
        auto count = [&](const QString &p) {
            int n = 0;
            for (const auto &r : server.log)
                n += r.path.startsWith(p);
            return n;
        };
        const QString first = refused == "*" ? "/api/v1/last_event" : refused; // (the one the stream's start meets)
        b.refresh();
        QTRY_VERIFY2(count(first) == 1 && b.m_streamHeld, qPrintable(refused));
        // (held now: the reconnect tick, 1.5 s in the app, made short; set only here, as a short
        // tick before the hold could load everything again and ask `first` twice)
        b.m_reconnect.setInterval(150);
        const int whoamis = count("/api/v1/whoami");
        QTRY_VERIFY_WITH_TIMEOUT(count("/api/v1/whoami") >= whoamis + 6, 15000); // (polled: reconnect ticks pass meanwhile)
        QVERIFY2(count(first) == 1, qPrintable(refused + ": " + QString::number(count(first)))); // (not retried every reconnect tick)
        QCOMPARE(count("/api/v1/stream"), refused == "/api/v1/stream" ? 1 : 0);
        QCOMPARE(b.serverUpdate(), QString()); // (no block: /whoami says the two fit)
        // /whoami changes (the server behind it was updated): the stream tries again
        refuse = false;
        version = "99.0.1";
        QTRY_VERIFY2_WITH_TIMEOUT(count("/api/v1/stream") >= 1 && !b.m_streamHeld, qPrintable(refused), 5000);
        QTRY_VERIFY(!b.m_whoamiPoll.isActive());
    }
}

void SwitchboardTests::blockedLoopbackThenDown() { blockedThenDown({}, false); }

void SwitchboardTests::blockedPlainName() { blockedThenDown("http://box.wg:7777", true); }

void SwitchboardTests::blockedMeshIp() { blockedThenDown("http://100.101.102.103:7777", true); }

void SwitchboardTests::heldPlainName() {
    ReleaseHost server;
    const quint16 port = server.server.serverPort();
    server.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
        if (r.path == "/api/v1/whoami" || r.path == "/api/v1/health")
            return {200, R"({"version":"0.2.0","api":2,"api_min":1,"arch":"amd64","updatable":true})", {}, -1};
        if (r.path.startsWith("/api/v1/stream"))
            return {426, R"({"error":"too old"})", {}, -1};
        if (r.path == "/api/v1/last_event")
            return {200, R"({"id":1})", {}, -1};
        return {200, "[]", {}, -1};
    };
    Backend b("http://box.wg:7777");
    int checks = 0;
    b.m_checkPlainHook = [&](const QString &, std::function<void(const QString &, bool, const QString &)> done) {
        ++checks;
        QTimer::singleShot(0, &b, [done, port] { done({}, true, QString("http://127.0.0.1:%1").arg(port)); });
    };
    b.m_whoamiPoll.setInterval(300);
    b.refresh();
    QTRY_VERIFY(b.m_streamHeld);
    QTRY_VERIFY(server.to("/api/v1/whoami").size() >= 3);
    server.server.close();
    QTRY_VERIFY_WITH_TIMEOUT(!b.connected(), 5000);
    QTest::qWait(1000);
    QVERIFY(server.server.listen(QHostAddress::LocalHost, port));
    const int before = server.to("/api/v1/whoami").size();
    QTRY_VERIFY_WITH_TIMEOUT(server.to("/api/v1/whoami").size() >= before + 2, 6000); // (asked again: not stuck)
    QTRY_VERIFY(b.connected());
    QVERIFY(b.m_baseChecked);
    QVERIFY(checks >= 2);
    QVERIFY(b.m_streamHeld); // (still refused: still held, quietly)
}

// A change answered after a load of the same list went: that load's answer may predate the
// change, so the reload the change asks for goes (not shared with it).
void SwitchboardTests::sharedLoadSeesAChange() {
    ReleaseHost server;
    bool connected = false; // (the server's state: set when the POST is answered)
    server.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
        if (r.path == "/api/v1/whoami")
            return {200, R"({"version":"0.2.0","api":2,"api_min":1,"arch":"amd64","updatable":true})", {}, -1};
        if (r.path == "/api/v1/connections/new") {
            QTimer::singleShot(290, &server.server, [&] { connected = true; });
            return {200, "{}", {}, -1, false, 300};
        }
        if (r.path == "/api/v1/connections")
            return {200, connected ? R"([{"id":"c1"}])" : "[]", {}, -1, false, 400};
        return {200, "[]", {}, -1};
    };
    Backend b(server.url());
    b.m_streamHeld = true; // (no stream, no events: only what this test asks)
    b.loadServer();
    QTRY_VERIFY(!b.m_server.isEmpty());
    bool posted = false;
    b.call("POST", "/connections/new", QVariantMap{}, [&](const QString &, const QVariant &) {
        posted = true;
        b.loadConnections(); // (what the form does once it's done)
    });
    QTest::qWait(50);
    b.loadConnections(); // (the window came back to the front, say: served before the POST commits)
    QTRY_VERIFY(posted);
    QTRY_COMPARE_WITH_TIMEOUT(b.m_connections.size(), 1, 3000);
    QCOMPARE(server.to("/api/v1/connections").size(), 2);
}

// The app quits while a run is going, and a run starts as the first ends (its handler runs
// inside the wait): both are stopped and waited for.
void SwitchboardTests::quittingWaitsForLateRuns() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    writeFile(tmp.path() + "/hang", "#!/bin/sh\nexec sleep 30\n", true);
    SwbctlRun::setStopGraceMs(500);
    QPointer<SwbctlRun> late;
    auto *first = new SwbctlRun(tmp.path() + "/hang", {}, 0, 0, nullptr);
    connect(first, &SwbctlRun::over, first, [&](int, const QString &) {
        late = new SwbctlRun(tmp.path() + "/hang", {}, 0, 0, nullptr);
        late->start();
    });
    first->start();
    QTRY_VERIFY(first->running());
    QElapsedTimer t;
    t.start();
    SwbctlRun::quitting();
    QVERIFY2(t.elapsed() < 4000, qPrintable(QString::number(t.elapsed())));
    QVERIFY(late);
    QVERIFY(!late->running());
    QPointer<SwbctlRun> after = new SwbctlRun(tmp.path() + "/hang", {}, 0, 0, nullptr); // (after quitting(): runs as usual; it deletes itself once over)
    after->start();
    QTest::qWait(200);
    QVERIFY(after->running());
    after->stop({});
    QTRY_VERIFY_WITH_TIMEOUT(!after || !after->running(), 3000);
    SwbctlRun::setStopGraceMs(10000);
}

// Stop: getting the release for the server, and starting the server here, can be stopped
// until the upload begins; one update at a time.
void SwitchboardTests::serverWorkStops() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString d = tmp.path();
    Swbctl sw;
    sw.setOverride(fakeSwbctl(d));
    Swbctl::Lock lock;
    lock.version = "0.9.0";
    lock.repo = "o/r";
    sw.setLock(lock);
    writeFile(d + "/fetch", R"({"type":"hello","schema":1,"swbctl":"0.9.0","command":"release fetch"}
{"type":"progress","id":"download","done":1048576,"total":8388608}
)");
    writeFile(d + "/hang", "");
    ReleaseHost server;
    server.handle = [&](const ReleaseHost::Req &r) -> ReleaseHost::Resp {
        if (r.path == "/api/v1/health" || r.path == "/api/v1/whoami")
            return {200, R"({"version":"0.8.0","api":2,"api_min":1,"arch":"arm64","updatable":true})", {}, -1};
        return {200, "[]", {}, -1};
    };
    QJSEngine js;
    Backend b(server.url());
    b.setSwbctl(&sw);
    b.setEngine(&js);
    b.m_localProbe = "http://127.0.0.1:1";
    js.evaluate("var got = undefined, again = undefined; function cb(e) { got = e } function cb2(e) { again = e }");
    b.m_server = QVariantMap{{"version", "0.8.0"}, {"api", 2}, {"api_min", 1}, {"arch", "arm64"}, {"updatable", true}};
    b.updateServer(js.globalObject().property("cb"));
    QTRY_VERIFY(b.updating().contains("Downloading Switchboard 0.9.0 for the server: 1.0 of 8.0 MB"));
    QVERIFY(b.canStopWork());
    b.updateServer(js.globalObject().property("cb2")); // (one at a time)
    QCOMPARE(js.evaluate("again").toString(), QString("An update of the server is under way already."));
    b.stopWork();
    QTRY_COMPARE(js.evaluate("got").toString(), QString("Stopped."));
    QVERIFY(!b.canStopWork());
    QCOMPARE(b.updating(), QString());
    QVERIFY(server.to("/api/v1/server/update/swbctl").isEmpty());

    // starting the server here
    writeFile(d + "/golden", R"({"type":"hello","schema":1,"swbctl":"0.9.0","command":"setup server"}
)");
    js.evaluate("var here = undefined; function cb3(e, w) { here = e }");
    b.runHere(js.globalObject().property("cb3"));
    QTRY_VERIFY(readFile(d + "/argv").contains("setup server --here --yes --json --schema 1"));
    QVERIFY(b.canStopWork());
    b.stopWork();
    QTRY_COMPARE(js.evaluate("here").toString(), QString("Stopped."));
    QVERIFY(!b.canStopWork());
}

// The sudo password leaves the field as soon as it is handed over.
void SwitchboardTests::sudoFieldClears() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString d = tmp.path();
    Swbctl sw;
    sw.setOverride(fakeSwbctl(d));
    writeFile(d + "/golden", readFile(FIXTURES "/protocol/v1/server-sudo.ndjson"));
    HostSetup hs;
    hs.setSwbctl(&sw);
    Clipboard clipboard;
    QmlHarness h(720, 800);
    h.view.rootContext()->setContextProperty("hostSetup", &hs);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    h.view.rootContext()->setContextProperty("swbctl", &sw);
    QVERIFY2(h.load("import QtQuick\nSetupProgress { anchors.fill: parent; title: \"Set up a server\"; target: \"me@box\" }"), qPrintable(h.warnings.join('\n')));
    hs.setupServer("me@box", "local");
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("sudo"), 10000);
    QObject *field = h.find("sudoField");
    auto *go = qobject_cast<QQuickItem *>(h.find("sudoContinue"));
    QVERIFY(field && go);
    field->setProperty("text", "hunter2");
    QTRY_VERIFY(go->isEnabled() && go->isVisible());
    h.click(go);
    QCOMPARE(field->property("text").toString(), QString());
    QTRY_COMPARE_WITH_TIMEOUT(hs.state(), QString("done"), 10000);
    QVERIFY(readFile(d + "/stdin").contains("hunter2"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join('\n')));
}

// A looping animation on a hidden item still ticks the render loop: the idle window redrew
// at ~60 fps for SetupProgress's dots and the spinners of panes that weren't showing.
void SwitchboardTests::hiddenAnimationsStop() {
    HostSetup hs;
    Clipboard clipboard;
    QmlHarness h(720, 800);
    h.view.rootContext()->setContextProperty("hostSetup", &hs);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    QVERIFY2(h.load("import QtQuick\nItem { anchors.fill: parent\n"
                    "  SetupProgress { anchors.fill: parent; title: \"Add a machine\"; target: \"box\" }\n"
                    "  AgentState { wordOnly: true; agentState: \"needs\" }\n"
                    "  Item { visible: false; PulseDots {} AgentState { agentState: \"needs\" } }\n"
                    "  Item { objectName: \"spinnerHost\"; visible: false; Spinner {} }\n"
                    "  Item { objectName: \"needsHost\"; visible: false; AgentState { agentState: \"needs\" } } }"),
             qPrintable(h.warnings.join('\n')));
    std::function<int(QQuickItem *)> runningIn = [&runningIn](QQuickItem *item) {
        int n = 0;
        for (QObject *o : item->children())
            if (o->inherits("QQuickAbstractAnimation") && o->property("running").toBool())
                ++n;
        for (QQuickItem *child : item->childItems())
            n += runningIn(child);
        return n;
    };
    auto running = [&] { return runningIn(h.view.rootObject()); };
    QCOMPARE(running(), 0);
    h.find("spinnerHost")->setProperty("visible", true);
    QTRY_COMPARE(running(), 1);
    h.find("spinnerHost")->setProperty("visible", false);
    QTRY_COMPARE(running(), 0);
    h.find("needsHost")->setProperty("visible", true);
    QTRY_COMPARE(running(), 1);
    h.find("needsHost")->setProperty("visible", false);
    QTRY_COMPARE(running(), 0);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join('\n')));
}

// Settings → Server says so while a development setting bypasses the pinned release, naming
// its path; nothing when none is set.
void SwitchboardTests::serverPaneDevNotice() {
    Swbctl sw;
    sw.setOverride({});
    sw.setLockPath({});
    sw.setSource(Swbctl::Source{"https://github.com", false});
    QmlHarness h(1000, 900);
    h.view.rootContext()->setContextProperty("swbctl", &sw);
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls\nScrollView { contentWidth: availableWidth; ServerPane { width: parent.width - 48; x: 24; y: 24 } }"), qPrintable(h.warnings.join("\n")));
    QVERIFY(!h.texts().contains("Development settings are in use"));
    sw.setOverride("/home/me/src/core/swbctl");
    sw.setLockPath("/home/me/test.lock");
    QTRY_VERIFY(h.texts().contains("Development settings are in use"));
    QVERIFY2(h.texts().contains("SB_SWBCTL=/home/me/src/core/swbctl: this app runs that swbctl as it is"), qPrintable(h.texts()));
    QVERIFY(h.texts().contains("SB_SWBCTL_LOCK=/home/me/test.lock"));
    QVERIFY(!h.texts().contains("SB_RELEASE_TEST_URL"));
    sw.setSource(Swbctl::Source{"http://127.0.0.1:9", true});
    sw.setOverride({});
    QTRY_VERIFY(h.texts().contains("SB_RELEASE_TEST_URL=http://127.0.0.1:9"));
    QVERIFY(!h.texts().contains("SB_SWBCTL="));
    h.shot("server-dev-notice");
    sw.setSource(Swbctl::Source{"https://github.com", false});
    sw.setLockPath({});
    QTRY_VERIFY(!h.texts().contains("Development settings are in use"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The first screen: when Switchboard's tools can't be had, their error shows once (in the
// tools step, not again under Start it here), and it goes once they came after all.
void SwitchboardTests::welcomeToolsErrorOnce() {
    if (Swbctl::ownArch().isEmpty())
        QSKIP("not an amd64 or arm64 computer");
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QByteArray good = "#!/bin/sh\necho '{\"version\":\"0.9.0\",\"api\":2,\"api_min\":1,\"setup_schema\":1}'\n";
    Swbctl sw;
    Swbctl::Lock lock;
    lock.version = "0.9.0";
    lock.repo = "o/r";
    lock.assets.insert("swbctl-linux-" + Swbctl::ownArch(), Swbctl::Asset{QCryptographicHash::hash(good, QCryptographicHash::Sha256).toHex(), good.size()});
    sw.setLock(lock);
    sw.setOverride({});
    sw.setDir(tmp.path());
    sw.setSeeds({});
    ReleaseHost host;
    host.handle = [](const ReleaseHost::Req &) { return ReleaseHost::Resp{404, "{}", {}, -1}; };
    sw.setSource(Swbctl::Source{host.url(), false});
    HostSetup hostSetup;
    Clipboard clipboard;
    QmlHarness h(1000, 900);
    h.view.rootContext()->setContextProperty("swbctl", &sw);
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    QVERIFY2(h.load("import QtQuick\nWelcome { choice: \"here\" }"), qPrintable(h.warnings.join("\n")));
    QObject *w = h.view.rootObject();
    QVERIFY(!ensureNow(sw).isEmpty());
    QCOMPARE(sw.state(), QString("failed"));
    w->setProperty("err", sw.error()); // (as runHere's answer says it)
    QTRY_VERIFY(h.texts().contains("Choose a file…"));
    QCOMPARE(h.texts().count(sw.error()), 1);
    host.handle = [&](const ReleaseHost::Req &r) {
        if (r.path.endsWith("/manifest.json"))
            return ReleaseHost::Resp{200, testManifest("0.9.0", "swbctl-linux-" + Swbctl::ownArch(), good), {}, -1};
        if (r.path.endsWith("/manifest.json.sig"))
            return ReleaseHost::Resp{200, testSigLine(), {}, -1};
        return ReleaseHost::Resp{200, good, {}, -1};
    };
    sw.retry();
    QTRY_VERIFY_WITH_TIMEOUT(sw.state() == "ready", 10000);
    QCOMPARE(w->property("err").toString(), QString());
    // any other error stays
    w->setProperty("err", QString("Docker isn't running."));
    QVERIFY(h.texts().contains("Docker isn't running."));
    sw.retry(); // (ready again: nothing to clear)
    QTRY_COMPARE(sw.state(), QString("ready"));
    QCOMPARE(w->property("err").toString(), QString("Docker isn't running."));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Plain http to a mesh address goes only out of a mesh interface: here the route to
// 10.255.255.1 is the LAN (or nothing), so nothing is sent, by any path.
void SwitchboardTests::plainHttpNeedsMeshRoute() {
    QVERIFY(MeshRoute::viaMesh(QHostAddress("127.0.0.1")).isEmpty());
    QVERIFY(MeshRoute::viaMesh(QHostAddress("::1")).isEmpty());
    if (const QString probe = qEnvironmentVariable("SB_MESH_PROBE"); !probe.isEmpty()) // (a real mesh address here)
        qInfo() << "viaMesh" << probe << "->" << (MeshRoute::viaMesh(QHostAddress(probe)).isEmpty() ? QString("through a mesh interface") : MeshRoute::viaMesh(QHostAddress(probe)));
    const QString lan = MeshRoute::viaMesh(QHostAddress("10.255.255.1"));
    QVERIFY2(!lan.isEmpty(), "the LAN passed as a mesh");
    QVERIFY(MeshRoute::meshRoute(QHostAddress("10.8.0.0"), 24) && MeshRoute::meshRoute(QHostAddress("100.64.0.0"), 10) && MeshRoute::meshRoute(QHostAddress("fd7a:115c:a1e0::"), 48));
    QVERIFY(!MeshRoute::meshRoute(QHostAddress("0.0.0.0"), 0) && !MeshRoute::meshRoute(QHostAddress("0.0.0.0"), 1) && !MeshRoute::meshRoute(QHostAddress("10.0.0.0"), 7) && !MeshRoute::meshRoute(QHostAddress("2000::"), 3));
    QVERIFY(MeshRoute::needsMesh(QUrl("http://10.8.0.1:7777")) && !MeshRoute::needsMesh(QUrl("http://127.0.0.1:7777")) && !MeshRoute::needsMesh(QUrl("https://10.8.0.1")));
    // a saved server on that address: refresh() refuses, and so does every request
    Backend b("http://10.255.255.1:7777");
    QVERIFY(!b.m_baseChecked);
    b.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(b.error().contains("Not sending anything to 10.255.255.1"), 3000);
    QString got = "(none)";
    b.call("GET", "/projects", {}, [&](const QString &e, const QVariant &) { got = e; });
    QTRY_VERIFY(got.contains("Not sending anything"));
    // never through a proxy (an http_proxy would see plain http in the clear)
    QCOMPARE(b.m_net.proxy().type(), QNetworkProxy::NoProxy);
    // the route lost while connected: open replies are aborted, kept-alive connections
    // dropped, QML's managers told (a silent local server stands in for the open stream)
    {
        QTcpServer silent;
        QVERIFY(silent.listen(QHostAddress::LocalHost));
        Backend c("http://10.255.255.1:7777");
        c.m_baseChecked = true;
        c.m_connected = true;
        QSignalSpy lost(&c, &Backend::meshLost);
        QNetworkReply *open = c.m_net.get(QNetworkRequest(QUrl(QString("http://127.0.0.1:%1/api/v1/stream").arg(silent.serverPort()))));
        QSignalSpy done(open, &QNetworkReply::finished);
        QString err;
        QVERIFY(!c.serverOk(&err));
        QVERIFY(err.contains("Not sending anything"));
        QTRY_COMPARE(done.count(), 1);
        QCOMPARE(open->error(), QNetworkReply::OperationCanceledError);
        QCOMPARE(lost.count(), 1);
        QVERIFY(!c.m_baseChecked && !c.m_connected);
    }
    // disconnected, a reply still open: the 1 s check (uncached) still drops it
    {
        QTcpServer silent;
        QVERIFY(silent.listen(QHostAddress::LocalHost));
        Backend c("http://10.255.255.1:7777");
        QVERIFY(c.m_meshTimer.isActive());
        c.m_baseChecked = true;
        QSignalSpy lost(&c, &Backend::meshLost);
        QNetworkReply *open = c.m_net.get(QNetworkRequest(QUrl(QString("http://127.0.0.1:%1/api/v1/stream").arg(silent.serverPort()))));
        QSignalSpy done(open, &QNetworkReply::finished);
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 3000);
        QCOMPARE(open->error(), QNetworkReply::OperationCanceledError);
        QVERIFY(lost.count() >= 1);
    }
    // QML's managers (made by the factory) drop theirs when told
    {
        QTcpServer silent;
        QVERIFY(silent.listen(QHostAddress::LocalHost));
        GuardedNetworkFactory f([] { return QUrl("http://127.0.0.1:1"); });
        QObject owner;
        QNetworkAccessManager *m = f.create(&owner);
        QNetworkReply *open = static_cast<GuardedNetworkAccessManager *>(m)->QNetworkAccessManager::get(QNetworkRequest(QUrl(QString("http://127.0.0.1:%1/x").arg(silent.serverPort()))));
        QSignalSpy done(open, &QNetworkReply::finished);
        f.dropAll();
        QTRY_COMPARE(done.count(), 1);
    }
    // the QML guard too
    GuardedNetworkAccessManager g(QUrl("http://10.255.255.1:7777"));
    QCOMPARE(g.proxy().type(), QNetworkProxy::NoProxy);
    QVERIFY(!g.allowed(QUrl("http://10.255.255.1:7777/api/v1/blobs/" + QString(64, 'a'))));
    // and connecting to it
    QJSEngine js;
    Backend c("http://127.0.0.1:1");
    c.setEngine(&js);
    js.evaluate("var got = null; function cb(e, w) { got = [e || '', w || ''] }");
    c.connectTo("http://10.255.255.1:7777", js.globalObject().property("cb"), true);
    QTRY_VERIFY(!js.globalObject().property("got").isNull());
    QVERIFY2(js.evaluate("got[0]").toString().contains("Not sending anything"), qPrintable(js.evaluate("got[0]").toString()));
}
